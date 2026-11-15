/**************************************************************************/
/*  vfx_editor_plugin.cpp                                                 */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "vfx_editor_plugin.h"

#include "../vfx_compiler.h"
#include "vfx_graph.h"
#include "vfx_parameter_panel.h"
#include "vfx_preview.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/editor_data.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/scene/editor_scene_tabs.h"
#include "editor/script/syntax_highlighters.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/separator.h"
#include "scene/gui/split_container.h"
#include "scene/main/timer.h"

namespace {

// A recompile restarts the preview once the edits have settled, not on every frame of a drag.
constexpr double RESTART_DELAY = 0.3;
// The pause before the dock's own preview plays a finished effect again.
constexpr double LOOP_DELAY = 0.6;

} // namespace

// VFXEditor

VFXInstance3D *VFXEditor::_get_instance() const {
	return Object::cast_to<VFXInstance3D>(ObjectDB::get_instance(instance_id));
}

VFXInstance3D *VFXEditor::get_instance() const {
	return _get_instance();
}

Ref<VFXSystem> VFXEditor::get_system() const {
	return system;
}

VFXGraph *VFXEditor::get_graph() const {
	return graph;
}

VFXParameterPanel *VFXEditor::get_parameter_panel() const {
	return parameter_panel;
}

VFXPreview *VFXEditor::get_preview() const {
	return preview;
}

bool VFXEditor::is_part_of_system(const Object *p_object) const {
	if (!p_object || system.is_null()) {
		return false;
	}
	if (p_object == system.ptr()) {
		return true;
	}
	for (int i = 0; i < system->get_emitter_count(); i++) {
		const Ref<VFXEmitter> emitter = system->get_emitter(i);
		if (p_object == emitter.ptr() || p_object == emitter->get_output().ptr()) {
			return true;
		}
		for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
			for (const Ref<VFXBlock> &block : emitter->get_blocks(stage)) {
				if (p_object == block.ptr()) {
					return true;
				}
			}
		}
		if (Object::cast_to<VFXOperator>(p_object)) {
			for (const int id : emitter->get_operator_ids()) {
				if (p_object == emitter->get_operator(id).ptr()) {
					return true;
				}
			}
		}
	}
	return false;
}

void VFXEditor::edit(const Ref<VFXSystem> &p_system, VFXInstance3D *p_instance) {
	VFXInstance3D *previous = _get_instance();
	if (previous != p_instance) {
		// Another object is edited: the previous instance stops. A newly selected instance plays
		// live (see _update_preview_system()).
		if (previous) {
			_stop_instance(previous);
		}
		preview_wanted = false;
		restart_timer->stop();
		instance_autoplay_pending = p_instance != nullptr;
	}
	_follow_instance(p_instance);
	_set_system(p_system);
}

void VFXEditor::_follow_instance(VFXInstance3D *p_instance) {
	// Follows the instance's `system` (set in the Inspector, undone, by a script), every change of
	// it, and notices the instance leaving the scene (deleted, freed).
	const Callable on_system_changed = callable_mp(this, &VFXEditor::_instance_system_changed);
	const Callable on_exited = callable_mp(this, &VFXEditor::_instance_exited);
	VFXInstance3D *previous = _get_instance();
	if (previous && previous != p_instance) {
		if (previous->is_connected(SNAME("system_changed"), on_system_changed)) {
			previous->disconnect(SNAME("system_changed"), on_system_changed);
		}
		if (previous->is_connected(SceneStringName(tree_exited), on_exited)) {
			previous->disconnect(SceneStringName(tree_exited), on_exited);
		}
	}
	instance_id = p_instance ? p_instance->get_instance_id() : ObjectID();
	if (p_instance) {
		if (!p_instance->is_connected(SNAME("system_changed"), on_system_changed)) {
			p_instance->connect(SNAME("system_changed"), on_system_changed);
		}
		if (!p_instance->is_connected(SceneStringName(tree_exited), on_exited)) {
			p_instance->connect(SceneStringName(tree_exited), on_exited);
		}
	}
}

void VFXEditor::_instance_system_changed() {
	VFXInstance3D *instance = _get_instance();
	if (instance) {
		_set_system(instance->get_system());
	}
}

void VFXEditor::_instance_exited() {
	// Deferred: a node that is only moved in the tree comes back at once.
	callable_mp(this, &VFXEditor::_check_instance).call_deferred();
}

void VFXEditor::_check_instance() {
	if (instance_id.is_null()) {
		return;
	}
	const VFXInstance3D *instance = _get_instance();
	if (!instance || !instance->is_inside_tree()) {
		edit(Ref<VFXSystem>(), nullptr);
	}
}

void VFXEditor::_set_system(const Ref<VFXSystem> &p_system) {
	if (system != p_system) {
		if (_get_instance() && preview_wanted) {
			// The live instance has another system, or one again after none (clearing it ended the
			// effect): it plays on, unless the user stopped it.
			instance_autoplay_pending = true;
		}
		const Callable on_changed = callable_mp(this, &VFXEditor::_system_changed);
		const Callable on_shaders_changed = callable_mp(this, &VFXEditor::_shaders_changed);
		if (system.is_valid()) {
			system->disconnect_changed(on_changed);
			system->disconnect(SNAME("shaders_changed"), on_shaders_changed);
		}
		system = p_system;
		if (system.is_valid()) {
			system->connect_changed(on_changed);
			system->connect(SNAME("shaders_changed"), on_shaders_changed);
		}
		inspected_part = ObjectID();
		graph->set_system(system);
		parameter_panel->set_system(system);
		emit_signal(SNAME("edited_system_changed"));
	}
	_update_preview_system();
	_update_visibility();
	_update_toolbar();
}

void VFXEditor::_update_preview_system() {
	// The dock's own preview is for a system open as a resource; an instance plays in the scene.
	const bool own = system.is_valid() && !_get_instance();
	preview->set_visible(own);
	VFXInstance3D *preview_instance = preview->get_instance();
	const Ref<VFXSystem> preview_system = own ? system : Ref<VFXSystem>();
	if (preview_instance->get_system() != preview_system) {
		preview_instance->set_system(preview_system);
		// A playing instance plays a new system from its start: one the user stopped stays stopped.
		if (own && stopped_previews.has(system->get_instance_id())) {
			preview_wanted = false;
			restart_timer->stop();
			_stop_instance(preview_instance);
		}
	}
	// It plays while the dock is visible, unless the user stopped it for this system.
	if (own && is_visible_in_tree() && !preview_instance->is_playing() && !stopped_previews.has(system->get_instance_id())) {
		preview_wanted = true;
		preview_instance->play();
	}
	// The selected instance plays live in the scene, once per selection or showing of the dock,
	// so a Stop is not undone by later edits.
	VFXInstance3D *instance = _get_instance();
	if (instance && instance_autoplay_pending && system.is_valid() && is_visible_in_tree()) {
		instance_autoplay_pending = false;
		if (!instance->is_playing()) {
			preview_wanted = true;
			instance->play();
		}
	}
}

void VFXEditor::_update_visibility() {
	const bool has_system = system.is_valid();
	if (!has_system) {
		empty_label->set_text(_get_instance() ? TTR("Assign a VFXSystem to the \"system\" property of the VFXInstance3D to edit its effect.") : TTR("Select a VFXSystem resource or a VFXInstance3D node to edit its effect."));
	}
	empty_label->set_visible(!has_system);
	toolbar->set_visible(has_system);
	content->set_visible(has_system);
}

void VFXEditor::_update_toolbar() {
	const bool has_selection = system.is_valid() && graph->get_selected_emitter() != -1;
	remove_emitter_button->set_disabled(!has_selection);
	duplicate_emitter_button->set_disabled(!has_selection);
	shader_button->set_disabled(!has_selection);
	const bool has_target = _get_preview_target() != nullptr;
	play_button->set_disabled(!has_target);
	stop_button->set_disabled(!has_target);
	restart_button->set_disabled(!has_target);
	const String target = _get_instance() ? TTR("the selected VFXInstance3D in the scene") : TTR("the preview");
	play_button->set_tooltip_text(vformat(TTR("Play %s."), target));
	stop_button->set_tooltip_text(vformat(TTR("Stop %s and clear its particles."), target));
	restart_button->set_tooltip_text(vformat(TTR("Restart %s from the beginning."), target));
}

void VFXEditor::_update_icons() {
	add_emitter_button->set_button_icon(get_editor_theme_icon(SNAME("Add")));
	remove_emitter_button->set_button_icon(get_editor_theme_icon(SNAME("Remove")));
	duplicate_emitter_button->set_button_icon(get_editor_theme_icon(SNAME("Duplicate")));
	play_button->set_button_icon(get_editor_theme_icon(SNAME("Play")));
	stop_button->set_button_icon(get_editor_theme_icon(SNAME("Stop")));
	restart_button->set_button_icon(get_editor_theme_icon(SNAME("Reload")));
	shader_button->set_button_icon(get_editor_theme_icon(SNAME("Shader")));
}

void VFXEditor::_add_emitter_pressed() {
	graph->add_emitter();
}

void VFXEditor::_remove_emitter_pressed() {
	const int index = graph->get_selected_emitter();
	if (index != -1) {
		graph->remove_emitter(index);
	}
}

void VFXEditor::_duplicate_emitter_pressed() {
	const int index = graph->get_selected_emitter();
	if (index != -1) {
		graph->duplicate_emitter(index);
	}
}

void VFXEditor::_shader_pressed() {
	show_generated_shader(-1);
}

void VFXEditor::_inspect_part(Object *p_part) {
	inspected_part = p_part->get_instance_id();
	EditorInterface::get_singleton()->inspect_object(p_part, String(), true);
}

void VFXEditor::_system_changed() {
	if (inspected_check_queued || inspected_part.is_null()) {
		return;
	}
	inspected_check_queued = true;
	// Deferred: `changed` is emitted while an undo/redo action is applied.
	callable_mp(this, &VFXEditor::_check_inspected_part).call_deferred();
}

void VFXEditor::_check_inspected_part() {
	inspected_check_queued = false;
	Object *part = ObjectDB::get_instance(inspected_part);
	if (!part || system.is_null()) {
		inspected_part = ObjectID();
		return;
	}
	if (EditorInterface::get_singleton()->get_inspector()->get_edited_object() != part) {
		inspected_part = ObjectID(); // The Inspector moved on by itself.
		return;
	}
	if (is_part_of_system(part)) {
		return;
	}
	inspected_part = ObjectID();
	VFXInstance3D *instance = _get_instance();
	EditorInterface::get_singleton()->inspect_object(instance ? (Object *)instance : (Object *)system.ptr(), String(), true);
}

void VFXEditor::_block_selected(const Ref<VFXBlock> &p_block) {
	if (p_block.is_valid()) {
		_inspect_part(p_block.ptr());
	}
}

void VFXEditor::_operator_selected(const Ref<VFXOperator> &p_operator) {
	if (p_operator.is_valid()) {
		_inspect_part(p_operator.ptr());
	}
}

void VFXEditor::_emitter_selected(int p_index) {
	if (system.is_valid() && p_index >= 0 && p_index < system->get_emitter_count()) {
		_inspect_part(system->get_emitter(p_index).ptr());
	}
}

void VFXEditor::_output_selected(int p_index) {
	if (system.is_null() || p_index < 0 || p_index >= system->get_emitter_count()) {
		return;
	}
	const Ref<VFXEmitter> emitter = system->get_emitter(p_index);
	// Without an output, the emitter (where one can be assigned) is shown.
	_inspect_part(emitter->get_output().is_valid() ? (Object *)emitter->get_output().ptr() : (Object *)emitter.ptr());
}

// Preview.

VFXInstance3D *VFXEditor::_get_preview_target() const {
	if (system.is_null()) {
		return nullptr;
	}
	VFXInstance3D *instance = _get_instance();
	return instance ? instance : preview->get_instance();
}

VFXInstance3D *VFXEditor::get_preview_target() const {
	return _get_preview_target();
}

void VFXEditor::_stop_instance(VFXInstance3D *p_instance) {
	// Clears the particles: nothing of the preview is left in the scene.
	p_instance->stop(true);
}

void VFXEditor::_remember_preview_stop(bool p_stopped) {
	// Only the dock's own preview: a scene's instance plays again when it is selected again.
	if (system.is_null() || _get_instance()) {
		return;
	}
	if (p_stopped) {
		stopped_previews.insert(system->get_instance_id());
	} else {
		stopped_previews.erase(system->get_instance_id());
	}
}

void VFXEditor::preview_play() {
	VFXInstance3D *target = _get_preview_target();
	ERR_FAIL_NULL(target);
	_remember_preview_stop(false);
	preview_wanted = true;
	target->play();
}

void VFXEditor::preview_stop() {
	VFXInstance3D *target = _get_preview_target();
	ERR_FAIL_NULL(target);
	_remember_preview_stop(true);
	preview_wanted = false;
	restart_timer->stop();
	_stop_instance(target);
}

void VFXEditor::preview_restart() {
	VFXInstance3D *target = _get_preview_target();
	ERR_FAIL_NULL(target);
	_remember_preview_stop(false);
	preview_wanted = true;
	restart_timer->stop();
	target->restart();
}

bool VFXEditor::is_preview_playing() const {
	const VFXInstance3D *target = _get_preview_target();
	return target && target->is_playing();
}

void VFXEditor::stop_scene_preview() {
	VFXInstance3D *instance = _get_instance();
	if (!instance) {
		return;
	}
	preview_wanted = false;
	restart_timer->stop();
	_stop_instance(instance);
}

void VFXEditor::_shaders_changed() {
	if (preview_wanted && _get_preview_target()) {
		restart_timer->start(RESTART_DELAY);
	}
}

void VFXEditor::_preview_finished() {
	// The dock's own preview plays the effect over and over; the scene's instance plays it once.
	if (preview_wanted && !_get_instance() && is_visible_in_tree()) {
		restart_timer->start(LOOP_DELAY);
	}
}

void VFXEditor::_restart_timeout() {
	VFXInstance3D *target = _get_preview_target();
	if (preview_wanted && target) {
		target->restart();
	}
}

// Binding.

void VFXEditor::bind_block_property(const Ref<VFXBlock> &p_block, const StringName &p_property, const StringName &p_parameter) {
	ERR_FAIL_COND(p_block.is_null());
	ERR_FAIL_COND(p_property == StringName() || p_parameter == StringName());
	const bool linked = p_block->is_linked(p_property);
	if (p_block->get_binding(p_property) == p_parameter && !linked) {
		return;
	}
	// A block of the edited system shares its history; any other block has its own.
	Object *context = is_part_of_system(p_block.ptr()) ? (Object *)system.ptr() : (Object *)p_block.ptr();
	EditorUndoRedoManager *undo_redo = vfx_begin_action(vformat(TTR("Bind %s to VFX Parameter %s"), p_property, p_parameter), context);
	undo_redo->add_do_method(p_block.ptr(), "bind_property", p_property, p_parameter);
	// The whole set: the bindings keep their order.
	undo_redo->add_undo_method(p_block.ptr(), "set_bindings", p_block->get_bindings());
	// A property is never both linked and bound: the binding replaces the link.
	if (linked) {
		undo_redo->add_do_method(p_block.ptr(), "unlink_property", p_property);
		undo_redo->add_undo_method(p_block.ptr(), "set_links", p_block->get_links());
	}
	undo_redo->commit_action();
}

void VFXEditor::unlink_block_property(const Ref<VFXBlock> &p_block, const StringName &p_property) {
	ERR_FAIL_COND(p_block.is_null());
	ERR_FAIL_COND(system.is_null());
	// The block's place in the system, for the graph's action.
	for (int i = 0; i < system->get_emitter_count(); i++) {
		const Ref<VFXEmitter> emitter = system->get_emitter(i);
		for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
			const int index = emitter->get_blocks(stage).find(p_block);
			if (index != -1) {
				graph->unlink_block_property(i, stage, index, p_property);
				return;
			}
		}
	}
	ERR_FAIL_MSG("The block is not part of the edited system.");
}

void VFXEditor::unbind_block_property(const Ref<VFXBlock> &p_block, const StringName &p_property) {
	ERR_FAIL_COND(p_block.is_null());
	if (p_block->get_binding(p_property) == StringName()) {
		return;
	}
	Object *context = is_part_of_system(p_block.ptr()) ? (Object *)system.ptr() : (Object *)p_block.ptr();
	EditorUndoRedoManager *undo_redo = vfx_begin_action(vformat(TTR("Unbind %s"), p_property), context);
	undo_redo->add_do_method(p_block.ptr(), "unbind_property", p_property);
	undo_redo->add_undo_method(p_block.ptr(), "set_bindings", p_block->get_bindings());
	undo_redo->commit_action();
}

// Generated shader.

void VFXEditor::show_generated_shader(int p_emitter) {
	ERR_FAIL_COND(system.is_null());
	const int index = p_emitter == -1 ? graph->get_selected_emitter() : p_emitter;
	ERR_FAIL_INDEX_MSG(index, system->get_emitter_count(), "Select an emitter to see its shader.");
	// Compiled now, so the source is shown even when it has errors (the system keeps only the
	// last good one).
	const VFXCompileResult result = VFXCompiler::compile(system, index);
	shader_code->set_text(result.code);
	shader_code->clear_undo_history();
	shader_errors->set_text(String("\n").join(result.errors));
	shader_errors->set_visible(!result.errors.is_empty());
	const String emitter_name = system->get_emitter(index)->get_emitter_name();
	shader_dialog->set_title(vformat(TTR("Generated Shader: %s"), emitter_name.is_empty() ? vformat(TTR("Emitter %d"), index + 1) : emitter_name));
	shader_dialog->popup_centered_clamped(Size2(900, 700) * EDSCALE, 0.8);
}

String VFXEditor::get_generated_shader_text() const {
	return shader_code->get_text();
}

String VFXEditor::get_generated_shader_errors() const {
	return shader_errors->is_visible() ? shader_errors->get_text() : String();
}

bool VFXEditor::is_generated_shader_visible() const {
	return shader_dialog->is_visible();
}

void VFXEditor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			_update_icons();
			shader_errors->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("error_color"), EditorStringName(Editor)));
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (is_visible_in_tree()) {
				instance_autoplay_pending = true;
				_update_preview_system();
				_update_toolbar();
				return;
			}
			// Hidden: nothing plays, in the scene or in the dock.
			preview_wanted = false;
			restart_timer->stop();
			VFXInstance3D *instance = _get_instance();
			if (instance) {
				_stop_instance(instance);
			}
			_stop_instance(preview->get_instance());
		} break;
	}
}

void VFXEditor::_bind_methods() {
	ClassDB::bind_method(D_METHOD("edit", "system", "instance"), &VFXEditor::edit);
	ClassDB::bind_method(D_METHOD("get_system"), &VFXEditor::get_system);
	ClassDB::bind_method(D_METHOD("get_instance"), &VFXEditor::get_instance);
	ClassDB::bind_method(D_METHOD("get_graph"), &VFXEditor::get_graph);
	ClassDB::bind_method(D_METHOD("get_parameter_panel"), &VFXEditor::get_parameter_panel);
	ClassDB::bind_method(D_METHOD("preview_play"), &VFXEditor::preview_play);
	ClassDB::bind_method(D_METHOD("preview_stop"), &VFXEditor::preview_stop);
	ClassDB::bind_method(D_METHOD("preview_restart"), &VFXEditor::preview_restart);
	ClassDB::bind_method(D_METHOD("is_preview_playing"), &VFXEditor::is_preview_playing);
	ClassDB::bind_method(D_METHOD("get_preview_target"), &VFXEditor::get_preview_target);
	ClassDB::bind_method(D_METHOD("get_preview"), &VFXEditor::get_preview);
	ClassDB::bind_method(D_METHOD("stop_scene_preview"), &VFXEditor::stop_scene_preview);
	ClassDB::bind_method(D_METHOD("bind_block_property", "block", "property", "parameter"), &VFXEditor::bind_block_property);
	ClassDB::bind_method(D_METHOD("unbind_block_property", "block", "property"), &VFXEditor::unbind_block_property);
	ClassDB::bind_method(D_METHOD("unlink_block_property", "block", "property"), &VFXEditor::unlink_block_property);
	ClassDB::bind_method(D_METHOD("show_generated_shader", "emitter"), &VFXEditor::show_generated_shader, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("get_generated_shader_text"), &VFXEditor::get_generated_shader_text);
	ClassDB::bind_method(D_METHOD("get_generated_shader_errors"), &VFXEditor::get_generated_shader_errors);
	ClassDB::bind_method(D_METHOD("is_generated_shader_visible"), &VFXEditor::is_generated_shader_visible);

	// The edited system changed (another object is edited, or the edited instance got another
	// system).
	ADD_SIGNAL(MethodInfo("edited_system_changed"));
}

VFXEditor::VFXEditor() {
	set_name(TTRC("VFX"));
	set_title(TTRC("VFX"));
	set_icon_name("VFXSystem");
	set_dock_shortcut(ED_SHORTCUT_AND_COMMAND("bottom_panels/toggle_vfx_bottom_panel", TTRC("Toggle VFX Dock")));
	set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
	set_available_layouts(EditorDock::DOCK_LAYOUT_HORIZONTAL | EditorDock::DOCK_LAYOUT_FLOATING);
	set_global(false);
	set_transient(true);
	// Room for a column of context nodes and a few parameters.
	set_custom_minimum_size(Size2(0, 320 * EDSCALE));

	main_vbox = memnew(VBoxContainer);
	add_child(main_vbox);

	empty_label = memnew(Label);
	empty_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	empty_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	empty_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	empty_label->set_v_size_flags(SIZE_EXPAND_FILL);
	main_vbox->add_child(empty_label);

	toolbar = memnew(HBoxContainer);
	main_vbox->add_child(toolbar);

	const auto add_tool_button = [this](const String &p_text, const String &p_tooltip, void (VFXEditor::*p_method)()) {
		Button *button = memnew(Button);
		button->set_theme_type_variation(SNAME("FlatButton"));
		button->set_text(p_text);
		button->set_tooltip_text(p_tooltip);
		button->connect(SceneStringName(pressed), callable_mp(this, p_method));
		toolbar->add_child(button);
		return button;
	};
	add_emitter_button = add_tool_button(TTRC("Add Emitter"), TTRC("Add an emitter right of the others."), &VFXEditor::_add_emitter_pressed);
	remove_emitter_button = add_tool_button(TTRC("Remove Emitter"), TTRC("Remove the selected emitter."), &VFXEditor::_remove_emitter_pressed);
	duplicate_emitter_button = add_tool_button(TTRC("Duplicate Emitter"), TTRC("Duplicate the selected emitter, with copies of its blocks and output and without its event link."), &VFXEditor::_duplicate_emitter_pressed);
	toolbar->add_child(memnew(VSeparator));
	play_button = add_tool_button(String(), String(), &VFXEditor::preview_play);
	play_button->set_accessibility_name(TTRC("Play"));
	stop_button = add_tool_button(String(), String(), &VFXEditor::preview_stop);
	stop_button->set_accessibility_name(TTRC("Stop"));
	restart_button = add_tool_button(String(), String(), &VFXEditor::preview_restart);
	restart_button->set_accessibility_name(TTRC("Restart"));
	toolbar->add_child(memnew(VSeparator));
	shader_button = add_tool_button(TTRC("Show Generated Shader"), TTRC("Show the particle shader generated for the selected emitter, with its errors."), &VFXEditor::_shader_pressed);

	content = memnew(HSplitContainer);
	content->set_v_size_flags(SIZE_EXPAND_FILL);
	main_vbox->add_child(content);

	parameter_panel = memnew(VFXParameterPanel);
	content->add_child(parameter_panel);

	graph_split = memnew(HSplitContainer);
	graph_split->set_h_size_flags(SIZE_EXPAND_FILL);
	content->add_child(graph_split);

	graph = memnew(VFXGraph);
	graph->set_stretch_ratio(3.0);
	graph->connect(SNAME("block_selected"), callable_mp(this, &VFXEditor::_block_selected));
	graph->connect(SNAME("operator_selected"), callable_mp(this, &VFXEditor::_operator_selected));
	graph->connect(SNAME("emitter_selected"), callable_mp(this, &VFXEditor::_emitter_selected));
	graph->connect(SNAME("output_selected"), callable_mp(this, &VFXEditor::_output_selected));
	graph->connect(SNAME("selection_changed"), callable_mp(this, &VFXEditor::_update_toolbar));
	graph_split->add_child(graph);

	// Two fifths of the room beside the parameters; the split between graph and preview resizes it.
	preview = memnew(VFXPreview);
	preview->set_h_size_flags(SIZE_EXPAND_FILL);
	preview->set_stretch_ratio(2.0);
	preview->get_instance()->connect(SNAME("finished"), callable_mp(this, &VFXEditor::_preview_finished));
	graph_split->add_child(preview);

	restart_timer = memnew(Timer);
	restart_timer->set_one_shot(true);
	restart_timer->connect("timeout", callable_mp(this, &VFXEditor::_restart_timeout));
	add_child(restart_timer);

	shader_dialog = memnew(AcceptDialog);
	shader_dialog->set_ok_button_text(TTRC("Close"));
	VBoxContainer *shader_vbox = memnew(VBoxContainer);
	shader_dialog->add_child(shader_vbox);
	shader_errors = memnew(Label);
	shader_errors->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	shader_errors->set_custom_minimum_size(Size2(200 * EDSCALE, 0));
	shader_errors->hide();
	shader_vbox->add_child(shader_errors);
	shader_code = memnew(CodeEdit);
	shader_code->set_editable(false);
	shader_code->set_draw_line_numbers(true);
	shader_code->set_v_size_flags(SIZE_EXPAND_FILL);
	shader_code->set_custom_minimum_size(Size2(400, 300) * EDSCALE);
	Ref<GDShaderSyntaxHighlighter> highlighter;
	highlighter.instantiate();
	shader_code->set_syntax_highlighter(highlighter);
	shader_vbox->add_child(shader_code);
	add_child(shader_dialog);

	_update_visibility();
	_update_toolbar();
}

// VFXEditorPlugin

void VFXEditorPlugin::_overrides_pruned(VFXInstance3D *p_instance) {
	// Deferred: called while the system is being edited (an undo or redo included), maybe off the
	// main thread.
	callable_mp_static(&VFXEditorPlugin::_mark_scene_unsaved).call_deferred(p_instance->get_instance_id());
}

void VFXEditorPlugin::_mark_scene_unsaved(ObjectID p_instance) {
	const Node *node = ObjectDB::get_instance<Node>(p_instance);
	if (!node || !EditorNode::get_singleton()) {
		return;
	}
	// The open scene the instance belongs to: the root its chain of owners ends at (an instance
	// inside an instanced scene belongs to the scene that holds that one). Its saved overrides
	// changed, but not through an undoable edit (rulings R14/R18): only the unsaved mark is set.
	EditorData &data = EditorNode::get_editor_data();
	for (const Node *owner = node; owner; owner = owner->get_owner()) {
		for (int i = 0; i < data.get_edited_scene_count(); i++) {
			if (data.get_edited_scene_root(i) == owner) {
				EditorUndoRedoManager::get_singleton()->set_history_as_unsaved(data.get_scene_history_id(i));
				// The tabs refresh by themselves only when a history's version changes.
				if (EditorSceneTabs::get_singleton()) {
					EditorSceneTabs::get_singleton()->update_scene_tabs();
				}
				return;
			}
		}
	}
}

void VFXEditorPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			VFXInstance3D::overrides_pruned_callback = &VFXEditorPlugin::_overrides_pruned;
			vfx_editor = memnew(VFXEditor);
			EditorDockManager::get_singleton()->add_dock(vfx_editor);
			vfx_editor->close();
			inspector_plugin.instantiate();
			inspector_plugin->set_vfx_editor(vfx_editor);
			add_inspector_plugin(inspector_plugin);
		} break;
		case NOTIFICATION_EXIT_TREE: {
			VFXInstance3D::overrides_pruned_callback = nullptr;
			remove_inspector_plugin(inspector_plugin);
			inspector_plugin.unref();
			EditorDockManager::get_singleton()->remove_dock(vfx_editor);
			memdelete(vfx_editor);
			vfx_editor = nullptr;
		} break;
	}
}

void VFXEditorPlugin::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_vfx_editor"), &VFXEditorPlugin::get_vfx_editor);
}

void VFXEditorPlugin::edit(Object *p_object) {
	ERR_FAIL_NULL(vfx_editor);
	VFXInstance3D *instance = Object::cast_to<VFXInstance3D>(p_object);
	if (instance) {
		vfx_editor->edit(instance->get_system(), instance);
		return;
	}
	vfx_editor->edit(Ref<VFXSystem>(Object::cast_to<VFXSystem>(p_object)), nullptr);
}

bool VFXEditorPlugin::handles(Object *p_object) const {
	return Object::cast_to<VFXSystem>(p_object) != nullptr || Object::cast_to<VFXInstance3D>(p_object) != nullptr;
}

void VFXEditorPlugin::make_visible(bool p_visible) {
	ERR_FAIL_NULL(vfx_editor);
	if (p_visible) {
		vfx_editor->make_visible();
	} else {
		vfx_editor->close();
	}
}

bool VFXEditorPlugin::can_auto_hide() const {
	// The editor hides the dock as soon as the Inspector shows an object it does not handle,
	// which the dock itself causes when it inspects an emitter, block or output, and which the
	// Inspector's history (its back and forward arrows) does too. Stay while the Inspector shows
	// (or is about to show) a part of the edited system, whether the system is open as a resource
	// or through a VFXInstance3D; anything else hides the dock.
	if (!vfx_editor || vfx_editor->get_system().is_null()) {
		return true;
	}
	EditorInspector *inspector = EditorInterface::get_singleton()->get_inspector();
	Object *object = inspector->get_next_edited_object();
	if (!object) {
		object = inspector->get_edited_object();
	}
	return !vfx_editor->is_part_of_system(object);
}

void VFXEditorPlugin::apply_changes() {
	if (vfx_editor) {
		vfx_editor->stop_scene_preview();
	}
}

VFXEditor *VFXEditorPlugin::get_vfx_editor() const {
	return vfx_editor;
}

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

#include "core/core_string_names.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/editor_interface.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/script/syntax_highlighters.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/gui/button.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"
#include "scene/gui/split_container.h"
#include "scene/main/timer.h"
#include "scene/main/viewport.h"
#include "scene/resources/3d/world_3d.h"
#include "scene/resources/environment.h"

namespace {

const char *DEFAULT_PREFIX = "default/";
constexpr int DEFAULT_PREFIX_LENGTH = 8;

// A recompile restarts the preview once the edits have settled, not on every frame of a drag.
constexpr double RESTART_DELAY = 0.3;
// The pause before the dock's own preview plays a finished effect again.
constexpr double LOOP_DELAY = 0.6;

constexpr int BIND_ID_UNBIND = 1 << 20;

} // namespace

// VFXParameterDefaults

String VFXParameterDefaults::get_property_name(const StringName &p_parameter) {
	return DEFAULT_PREFIX + String(p_parameter);
}

void VFXParameterDefaults::set_system(const Ref<VFXSystem> &p_system) {
	system = p_system;
}

bool VFXParameterDefaults::_get(const StringName &p_name, Variant &r_ret) const {
	const String name = p_name;
	if (system.is_null() || !name.begins_with(DEFAULT_PREFIX)) {
		return false;
	}
	const int index = system->find_parameter(name.substr(DEFAULT_PREFIX_LENGTH));
	if (index == -1) {
		return false;
	}
	r_ret = system->get_parameter_default(index);
	return true;
}

// VFXParameterPanel

String VFXParameterPanel::get_type_name(int p_type) {
	switch (p_type) {
		case VFXSystem::PARAM_FLOAT:
			return TTR("Float");
		case VFXSystem::PARAM_INT:
			return TTR("Int");
		case VFXSystem::PARAM_BOOL:
			return TTR("Bool");
		case VFXSystem::PARAM_VECTOR2:
			return TTR("Vector2");
		case VFXSystem::PARAM_VECTOR3:
			return TTR("Vector3");
		case VFXSystem::PARAM_COLOR:
			return TTR("Color");
		case VFXSystem::PARAM_TEXTURE:
			return TTR("Texture2D");
		case VFXSystem::PARAM_CURVE:
			return TTR("Curve");
		case VFXSystem::PARAM_GRADIENT:
			return TTR("Gradient");
	}
	return String();
}

Variant::Type VFXParameterPanel::get_variant_type(VFXSystem::ParameterType p_type) {
	switch (p_type) {
		case VFXSystem::PARAM_FLOAT:
			return Variant::FLOAT;
		case VFXSystem::PARAM_INT:
			return Variant::INT;
		case VFXSystem::PARAM_BOOL:
			return Variant::BOOL;
		case VFXSystem::PARAM_VECTOR2:
			return Variant::VECTOR2;
		case VFXSystem::PARAM_VECTOR3:
			return Variant::VECTOR3;
		case VFXSystem::PARAM_COLOR:
			return Variant::COLOR;
		default:
			return Variant::OBJECT;
	}
}

String VFXParameterPanel::get_resource_class(VFXSystem::ParameterType p_type) {
	switch (p_type) {
		case VFXSystem::PARAM_TEXTURE:
			return "Texture2D";
		case VFXSystem::PARAM_CURVE:
			return "Curve";
		case VFXSystem::PARAM_GRADIENT:
			return "Gradient";
		default:
			return String();
	}
}

void VFXParameterPanel::set_system(const Ref<VFXSystem> &p_system) {
	if (system == p_system) {
		return;
	}
	const Callable on_changed = callable_mp(this, &VFXParameterPanel::_system_changed);
	if (system.is_valid()) {
		system->disconnect_changed(on_changed);
	}
	system = p_system;
	defaults->set_system(system);
	if (system.is_valid()) {
		system->connect_changed(on_changed);
	}
	_rebuild_rows();
}

Ref<VFXSystem> VFXParameterPanel::get_system() const {
	return system;
}

void VFXParameterPanel::_system_changed() {
	if (update_queued) {
		return;
	}
	update_queued = true;
	// Deferred: one action can emit `changed` several times, and from a control of a row.
	callable_mp(this, &VFXParameterPanel::_update).call_deferred();
}

void VFXParameterPanel::_update() {
	update_queued = false;
	const int count = system.is_valid() ? system->get_parameter_count() : 0;
	bool same = int(rows.size()) == count;
	for (int i = 0; same && i < count; i++) {
		same = rows[i].name == system->get_parameter_name(i) && rows[i].type == system->get_parameter_type(i);
	}
	if (!same) {
		_rebuild_rows();
		return;
	}
	// Only the values: the editor of a default that is being dragged stays.
	for (Row &row : rows) {
		if (row.default_editor) {
			row.default_editor->update_property();
		}
	}
}

void VFXParameterPanel::_rebuild_rows() {
	updating = true;
	// Hidden first, so a focused name field lets go now (and its commit is ignored); freed at the
	// end of the frame, as a row's own signal may have led here.
	for (Row &row : rows) {
		row.root->hide();
		row.root->queue_free();
	}
	rows.clear();

	const int count = system.is_valid() ? system->get_parameter_count() : 0;
	add_button->set_disabled(system.is_null());
	empty_label->set_visible(count == 0);

	for (int i = 0; i < count; i++) {
		Row row;
		row.name = system->get_parameter_name(i);
		row.type = system->get_parameter_type(i);

		VBoxContainer *root = memnew(VBoxContainer);
		list->add_child(root);
		row.root = root;

		HBoxContainer *hbox = memnew(HBoxContainer);
		root->add_child(hbox);

		row.name_edit = memnew(LineEdit);
		row.name_edit->set_text(row.name);
		row.name_edit->set_h_size_flags(SIZE_EXPAND_FILL);
		row.name_edit->set_custom_minimum_size(Size2(60 * EDSCALE, 0));
		row.name_edit->set_select_all_on_focus(true);
		row.name_edit->set_accessibility_name(TTR("Parameter Name"));
		row.name_edit->set_tooltip_text(TTR("The parameter's name. Block properties bound to it follow a rename."));
		row.name_edit->connect(SceneStringName(text_changed), callable_mp(this, &VFXParameterPanel::_name_changed).bind(i));
		row.name_edit->connect(SceneStringName(text_submitted), callable_mp(this, &VFXParameterPanel::_name_submitted).bind(i));
		row.name_edit->connect(SceneStringName(focus_exited), callable_mp(this, &VFXParameterPanel::_name_focus_exited).bind(i));
		hbox->add_child(row.name_edit);

		row.type_button = memnew(OptionButton);
		for (int t = 0; t <= VFXSystem::PARAM_GRADIENT; t++) {
			row.type_button->add_item(get_type_name(t), t);
		}
		row.type_button->select(row.type_button->get_item_index(row.type));
		row.type_button->set_fit_to_longest_item(false);
		row.type_button->set_accessibility_name(TTR("Parameter Type"));
		row.type_button->set_tooltip_text(TTR("The parameter's type. Changing it resets the default."));
		row.type_button->connect(SceneStringName(item_selected), callable_mp(this, &VFXParameterPanel::_type_selected).bind(i));
		hbox->add_child(row.type_button);

		const auto add_button_to_row = [&](const StringName &p_icon, const String &p_tooltip, const Callable &p_callable, bool p_disabled) {
			Button *button = memnew(Button);
			button->set_flat(true);
			button->set_button_icon(get_editor_theme_icon(p_icon));
			button->set_tooltip_text(p_tooltip);
			button->set_accessibility_name(p_tooltip);
			button->set_disabled(p_disabled);
			button->connect(SceneStringName(pressed), p_callable);
			hbox->add_child(button);
			return button;
		};
		row.up_button = add_button_to_row(SNAME("MoveUp"), TTR("Move Up"), callable_mp(this, &VFXParameterPanel::_move_pressed).bind(i, -1), i == 0);
		row.down_button = add_button_to_row(SNAME("MoveDown"), TTR("Move Down"), callable_mp(this, &VFXParameterPanel::_move_pressed).bind(i, 1), i == count - 1);
		row.remove_button = add_button_to_row(SNAME("Remove"), TTR("Remove Parameter"), callable_mp(this, &VFXParameterPanel::_remove_pressed).bind(i), false);

		// The editor's own editor for the type, on the defaults proxy.
		const String resource_class = get_resource_class(row.type);
		const String path = VFXParameterDefaults::get_property_name(row.name);
		row.default_editor = EditorInspector::instantiate_property_editor(defaults, get_variant_type(row.type), path, resource_class.is_empty() ? PROPERTY_HINT_NONE : PROPERTY_HINT_RESOURCE_TYPE, resource_class, PROPERTY_USAGE_EDITOR);
		if (row.default_editor) {
			row.default_editor->set_object_and_property(defaults, path);
			row.default_editor->set_label(TTR("Default"));
			row.default_editor->set_selectable(false);
			row.default_editor->set_tooltip_text(TTR("The value instances use unless they override it."));
			root->add_child(row.default_editor);
			row.default_editor->update_property();
			row.default_editor->connect(SNAME("property_changed"), callable_mp(this, &VFXParameterPanel::_default_changed).bind(i));
		}
		root->add_child(memnew(HSeparator));

		rows.push_back(row);
	}
	updating = false;

	const StringName focus = focus_after_rebuild;
	focus_after_rebuild = StringName();
	for (Row &row : rows) {
		if (row.name == focus && row.name_edit->is_visible_in_tree()) {
			row.name_edit->grab_focus();
			row.name_edit->select_all();
		}
	}
}

void VFXParameterPanel::_update_icons() {
	add_button->set_button_icon(get_editor_theme_icon(SNAME("Add")));
}

String VFXParameterPanel::_make_unique_name(const String &p_base) const {
	if (system.is_null() || system->find_parameter(p_base) == -1) {
		return p_base;
	}
	for (int n = 2;; n++) {
		const String candidate = vformat("%s_%d", p_base, n);
		if (system->find_parameter(candidate) == -1) {
			return candidate;
		}
	}
}

bool VFXParameterPanel::_check_name(const String &p_name, const StringName &p_current, String *r_reason) const {
	if (p_name == String(p_current)) {
		return true;
	}
	if (!p_name.is_valid_ascii_identifier()) {
		if (r_reason) {
			*r_reason = TTR("A name uses letters, digits and underscores, and does not start with a digit.");
		}
		return false;
	}
	if (system.is_valid() && system->find_parameter(p_name) != -1) {
		if (r_reason) {
			*r_reason = TTR("Another parameter has this name.");
		}
		return false;
	}
	return true;
}

void VFXParameterPanel::_add_id_pressed(int p_id) {
	(void)add_parameter(p_id);
}

void VFXParameterPanel::_name_changed(const String &p_text, int p_row) {
	if (updating || p_row >= int(rows.size())) {
		return;
	}
	LineEdit *name_edit = rows[p_row].name_edit;
	String reason;
	if (_check_name(p_text.strip_edges(), rows[p_row].name, &reason)) {
		name_edit->remove_theme_color_override(SceneStringName(font_color));
		name_edit->set_tooltip_text(TTR("The parameter's name. Block properties bound to it follow a rename."));
	} else {
		name_edit->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("error_color"), EditorStringName(Editor)));
		name_edit->set_tooltip_text(reason);
	}
}

void VFXParameterPanel::_name_submitted(const String &p_text, int p_row) {
	_commit_name(p_row);
}

void VFXParameterPanel::_name_focus_exited(int p_row) {
	_commit_name(p_row);
}

void VFXParameterPanel::_commit_name(int p_row) {
	if (updating || system.is_null() || p_row >= int(rows.size())) {
		return;
	}
	Row &row = rows[p_row];
	if (system->find_parameter(row.name) != p_row) {
		return; // The rows are out of date; a rebuild is on its way.
	}
	const String text = row.name_edit->get_text().strip_edges();
	if (text != String(row.name) && rename_parameter(row.name, text)) {
		return;
	}
	// Unchanged or refused: show the name as it is.
	row.name_edit->set_text(row.name);
	_name_changed(row.name, p_row);
}

void VFXParameterPanel::_type_selected(int p_index, int p_row) {
	if (updating || p_row >= int(rows.size())) {
		return;
	}
	set_parameter_type(rows[p_row].name, rows[p_row].type_button->get_item_id(p_index));
}

void VFXParameterPanel::_default_changed(const StringName &p_property, const Variant &p_value, const StringName &p_field, bool p_changing, int p_row) {
	const String property = p_property;
	if (updating || !property.begins_with(DEFAULT_PREFIX)) {
		return;
	}
	set_parameter_default(property.substr(DEFAULT_PREFIX_LENGTH), p_value);
}

void VFXParameterPanel::_move_pressed(int p_row, int p_offset) {
	move_parameter(p_row, p_row + p_offset);
}

void VFXParameterPanel::_remove_pressed(int p_row) {
	if (p_row < int(rows.size())) {
		remove_parameter(rows[p_row].name);
	}
}

StringName VFXParameterPanel::add_parameter(int p_type) {
	ERR_FAIL_COND_V(system.is_null(), StringName());
	ERR_FAIL_INDEX_V(p_type, VFXSystem::PARAM_GRADIENT + 1, StringName());
	const StringName name = _make_unique_name("param");
	const int count = system->get_parameter_count();
	EditorUndoRedoManager *undo_redo = vfx_begin_action(TTR("Add VFX Parameter"), system.ptr());
	undo_redo->add_do_method(system.ptr(), "add_parameter", name, p_type, VFXSystem::get_type_default(VFXSystem::ParameterType(p_type)), count);
	undo_redo->add_undo_method(system.ptr(), "remove_parameter", name);
	undo_redo->commit_action();
	// Ready to be named.
	focus_after_rebuild = name;
	return name;
}

bool VFXParameterPanel::rename_parameter(const StringName &p_from, const StringName &p_to) {
	ERR_FAIL_COND_V(system.is_null(), false);
	ERR_FAIL_COND_V_MSG(system->find_parameter(p_from) == -1, false, vformat("The parameter \"%s\" does not exist.", p_from));
	if (!_check_name(p_to, p_from)) {
		return false;
	}
	if (p_from == p_to) {
		return true;
	}
	// Bound block properties follow (rename_parameter() rewrites them), and back on undo.
	EditorUndoRedoManager *undo_redo = vfx_begin_action(TTR("Rename VFX Parameter"), system.ptr());
	undo_redo->add_do_method(system.ptr(), "rename_parameter", p_from, p_to);
	undo_redo->add_undo_method(system.ptr(), "rename_parameter", p_to, p_from);
	// A binding can already name `p_to` (left dangling by a removed parameter of that name): the
	// reverse rename would move it to `p_from` too. Blocks with such a binding get back exactly
	// the bindings they had, after the reverse rename.
	for (int i = 0; i < system->get_emitter_count(); i++) {
		const Ref<VFXEmitter> emitter = system->get_emitter(i);
		for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
			for (const Ref<VFXBlock> &block : emitter->get_blocks(stage)) {
				const Dictionary bindings = block->get_bindings();
				bool names_target = false;
				for (const KeyValue<Variant, Variant> &binding : bindings) {
					names_target = names_target || StringName(binding.value) == p_to;
				}
				if (names_target) {
					undo_redo->add_undo_method(block.ptr(), "set_bindings", bindings);
				}
			}
		}
	}
	undo_redo->commit_action();
	return true;
}

void VFXParameterPanel::set_parameter_type(const StringName &p_name, int p_type) {
	ERR_FAIL_COND(system.is_null());
	const int index = system->find_parameter(p_name);
	ERR_FAIL_COND_MSG(index == -1, vformat("The parameter \"%s\" does not exist.", p_name));
	ERR_FAIL_INDEX(p_type, VFXSystem::PARAM_GRADIENT + 1);
	const VFXSystem::ParameterType old_type = system->get_parameter_type(index);
	if (old_type == p_type) {
		return;
	}
	// The new type resets the default: undo puts both back.
	EditorUndoRedoManager *undo_redo = vfx_begin_action(TTR("Change VFX Parameter Type"), system.ptr());
	undo_redo->add_do_method(system.ptr(), "set_parameter_type", p_name, p_type);
	undo_redo->add_undo_method(system.ptr(), "set_parameter_type", p_name, old_type);
	undo_redo->add_undo_method(system.ptr(), "set_parameter_default", p_name, system->get_parameter_default(index));
	undo_redo->commit_action();
}

void VFXParameterPanel::set_parameter_default(const StringName &p_name, const Variant &p_value) {
	ERR_FAIL_COND(system.is_null());
	const int index = system->find_parameter(p_name);
	ERR_FAIL_COND_MSG(index == -1, vformat("The parameter \"%s\" does not exist.", p_name));
	const Variant old_value = system->get_parameter_default(index);
	if (old_value.get_type() == p_value.get_type() && old_value == p_value) {
		return;
	}
	// A dragged value merges into one action per parameter.
	EditorUndoRedoManager *undo_redo = vfx_begin_action(vformat(TTR("Set VFX Parameter Default: %s"), p_name), system.ptr(), UndoRedo::MERGE_ENDS);
	undo_redo->add_do_method(system.ptr(), "set_parameter_default", p_name, p_value);
	undo_redo->add_undo_method(system.ptr(), "set_parameter_default", p_name, old_value);
	undo_redo->commit_action();
}

void VFXParameterPanel::remove_parameter(const StringName &p_name) {
	ERR_FAIL_COND(system.is_null());
	const int index = system->find_parameter(p_name);
	ERR_FAIL_COND_MSG(index == -1, vformat("The parameter \"%s\" does not exist.", p_name));
	// Bound block properties keep their binding: validation reports it until the parameter is back.
	EditorUndoRedoManager *undo_redo = vfx_begin_action(TTR("Remove VFX Parameter"), system.ptr());
	undo_redo->add_do_method(system.ptr(), "remove_parameter", p_name);
	undo_redo->add_undo_method(system.ptr(), "add_parameter", p_name, system->get_parameter_type(index), system->get_parameter_default(index), index);
	undo_redo->commit_action();
}

void VFXParameterPanel::move_parameter(int p_from, int p_to) {
	ERR_FAIL_COND(system.is_null());
	ERR_FAIL_INDEX(p_from, system->get_parameter_count());
	ERR_FAIL_INDEX(p_to, system->get_parameter_count());
	if (p_from == p_to) {
		return;
	}
	EditorUndoRedoManager *undo_redo = vfx_begin_action(TTR("Move VFX Parameter"), system.ptr());
	undo_redo->add_do_method(system.ptr(), "move_parameter", p_from, p_to);
	undo_redo->add_undo_method(system.ptr(), "move_parameter", p_to, p_from);
	undo_redo->commit_action();
}

int VFXParameterPanel::get_row_count() const {
	return rows.size();
}

LineEdit *VFXParameterPanel::get_name_edit(int p_row) const {
	ERR_FAIL_INDEX_V(p_row, int(rows.size()), nullptr);
	return rows[p_row].name_edit;
}

OptionButton *VFXParameterPanel::get_type_button(int p_row) const {
	ERR_FAIL_INDEX_V(p_row, int(rows.size()), nullptr);
	return rows[p_row].type_button;
}

EditorProperty *VFXParameterPanel::get_default_editor(int p_row) const {
	ERR_FAIL_INDEX_V(p_row, int(rows.size()), nullptr);
	return rows[p_row].default_editor;
}

Button *VFXParameterPanel::get_row_button(int p_row, int p_which) const {
	ERR_FAIL_INDEX_V(p_row, int(rows.size()), nullptr);
	switch (p_which) {
		case 0:
			return rows[p_row].up_button;
		case 1:
			return rows[p_row].down_button;
		case 2:
			return rows[p_row].remove_button;
	}
	return nullptr;
}

MenuButton *VFXParameterPanel::get_add_button() const {
	return add_button;
}

void VFXParameterPanel::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			_update_icons();
			// The row buttons have icons too.
			if (!rows.is_empty()) {
				_rebuild_rows();
			}
		} break;
	}
}

void VFXParameterPanel::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_system", "system"), &VFXParameterPanel::set_system);
	ClassDB::bind_method(D_METHOD("get_system"), &VFXParameterPanel::get_system);
	ClassDB::bind_method(D_METHOD("add_parameter", "type"), &VFXParameterPanel::add_parameter);
	ClassDB::bind_method(D_METHOD("rename_parameter", "from", "to"), &VFXParameterPanel::rename_parameter);
	ClassDB::bind_method(D_METHOD("set_parameter_type", "name", "type"), &VFXParameterPanel::set_parameter_type);
	ClassDB::bind_method(D_METHOD("set_parameter_default", "name", "value"), &VFXParameterPanel::set_parameter_default);
	ClassDB::bind_method(D_METHOD("remove_parameter", "name"), &VFXParameterPanel::remove_parameter);
	ClassDB::bind_method(D_METHOD("move_parameter", "from", "to"), &VFXParameterPanel::move_parameter);
	ClassDB::bind_method(D_METHOD("get_row_count"), &VFXParameterPanel::get_row_count);
	ClassDB::bind_method(D_METHOD("get_name_edit", "row"), &VFXParameterPanel::get_name_edit);
	ClassDB::bind_method(D_METHOD("get_type_button", "row"), &VFXParameterPanel::get_type_button);
	ClassDB::bind_method(D_METHOD("get_default_editor", "row"), &VFXParameterPanel::get_default_editor);
	ClassDB::bind_method(D_METHOD("get_row_button", "row", "which"), &VFXParameterPanel::get_row_button);
	ClassDB::bind_method(D_METHOD("get_add_button"), &VFXParameterPanel::get_add_button);
}

VFXParameterPanel::VFXParameterPanel() {
	defaults = memnew(VFXParameterDefaults);
	set_custom_minimum_size(Size2(250 * EDSCALE, 0));

	HBoxContainer *header = memnew(HBoxContainer);
	add_child(header);
	Label *title = memnew(Label);
	title->set_text(TTRC("Parameters"));
	title->set_theme_type_variation(SNAME("HeaderSmall"));
	title->set_h_size_flags(SIZE_EXPAND_FILL);
	header->add_child(title);

	add_button = memnew(MenuButton);
	add_button->set_text(TTRC("Add"));
	add_button->set_flat(false);
	add_button->set_tooltip_text(TTRC("Add a parameter: a value every instance can override (\"parameters/\" in the Inspector) and block properties can be bound to."));
	add_button->set_accessibility_name(TTRC("Add Parameter"));
	PopupMenu *popup = add_button->get_popup();
	for (int t = 0; t <= VFXSystem::PARAM_GRADIENT; t++) {
		popup->add_item(get_type_name(t), t);
	}
	popup->connect(SceneStringName(id_pressed), callable_mp(this, &VFXParameterPanel::_add_id_pressed));
	header->add_child(add_button);

	ScrollContainer *scroll = memnew(ScrollContainer);
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	scroll->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(scroll);

	list = memnew(VBoxContainer);
	list->set_h_size_flags(SIZE_EXPAND_FILL);
	scroll->add_child(list);

	empty_label = memnew(Label);
	empty_label->set_text(TTRC("No parameters. Add one, then bind block properties to it with the bind button beside them in the Inspector."));
	empty_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	empty_label->set_custom_minimum_size(Size2(100 * EDSCALE, 0));
	empty_label->set_theme_type_variation(SNAME("HeaderSmall"));
	empty_label->add_theme_color_override(SceneStringName(font_color), Color(1, 1, 1, 0.5));
	list->add_child(empty_label);

	add_button->set_disabled(true);
}

VFXParameterPanel::~VFXParameterPanel() {
	memdelete(defaults);
}

// VFXBindingProperty

bool VFXBindingProperty::is_bindable(Variant::Type p_type, PropertyHint p_hint, const String &p_hint_string, const String &p_path) {
	if (p_path == "enabled") {
		return false;
	}
	switch (p_type) {
		case Variant::FLOAT:
		case Variant::VECTOR2:
		case Variant::VECTOR3:
		case Variant::COLOR:
			return true;
		case Variant::INT:
			return p_hint != PROPERTY_HINT_ENUM && p_hint != PROPERTY_HINT_FLAGS && p_hint != PROPERTY_HINT_ENUM_SUGGESTION;
		case Variant::OBJECT:
			return p_hint == PROPERTY_HINT_RESOURCE_TYPE && (p_hint_string == "Texture2D" || p_hint_string == "Curve" || p_hint_string == "Gradient");
		default:
			return false;
	}
}

bool VFXBindingProperty::accepts(Variant::Type p_type, const String &p_hint_string, VFXSystem::ParameterType p_parameter_type) {
	if (p_type == Variant::OBJECT) {
		return VFXParameterPanel::get_resource_class(p_parameter_type) == p_hint_string;
	}
	return VFXParameterPanel::get_variant_type(p_parameter_type) == p_type;
}

void VFXBindingProperty::setup(Object *p_block, EditorProperty *p_editor, Variant::Type p_type, const String &p_hint_string, ObjectID p_vfx_editor) {
	block = p_block->get_instance_id();
	editor = p_editor;
	property_type = p_type;
	hint_string = p_hint_string;
	vfx_editor = p_vfx_editor;

	editor->set_h_size_flags(SIZE_EXPAND_FILL);
	editor->set_draw_label(false);
	editor->set_name_split_ratio(0.0);
	editor->set_selectable(false);
	hbox->add_child(editor);
	hbox->move_child(editor, 0);
	editor->connect(SNAME("property_changed"), callable_mp((EditorProperty *)this, &EditorProperty::emit_changed));
	editor->connect(SNAME("resource_selected"), callable_mp(this, &VFXBindingProperty::_resource_selected));
	editor->connect(SNAME("object_id_selected"), callable_mp(this, &VFXBindingProperty::_object_id_selected));
}

Ref<VFXSystem> VFXBindingProperty::_get_system() const {
	const VFXEditor *dock = ObjectDB::get_instance<VFXEditor>(vfx_editor);
	const Object *block_object = ObjectDB::get_instance(block);
	if (!dock || !block_object || !dock->is_part_of_system(block_object)) {
		return Ref<VFXSystem>();
	}
	return dock->get_system();
}

void VFXBindingProperty::update_property() {
	editor->update_property();
	_update_binding();
}

void VFXBindingProperty::_block_changed() {
	_update_binding();
}

void VFXBindingProperty::_update_binding() {
	const VFXBlock *vfx_block = ObjectDB::get_instance<VFXBlock>(block);
	if (!vfx_block || !editor) {
		return;
	}
	const StringName binding = vfx_block->get_binding(editor->get_edited_property());
	const bool bound = binding != StringName();
	String text;
	bool valid = true;
	if (bound) {
		text = binding;
		const Ref<VFXSystem> system = _get_system();
		const int index = system.is_valid() ? system->find_parameter(binding) : -1;
		if (system.is_valid() && index == -1) {
			text += " " + TTR("(missing)");
			valid = false;
		} else if (index != -1 && !accepts(property_type, hint_string, system->get_parameter_type(index))) {
			text += " " + TTR("(wrong type)");
			valid = false;
		}
	}
	if (shown && binding == shown_binding && bound_edit->get_text() == text) {
		return; // Nothing new: most edits of a block are not about its bindings.
	}
	shown = true;
	shown_binding = binding;

	editor->set_visible(!bound);
	bound_edit->set_visible(bound);
	bound_edit->set_text(text);
	if (valid) {
		bound_edit->remove_theme_color_override(SNAME("font_uneditable_color"));
	} else {
		bound_edit->add_theme_color_override(SNAME("font_uneditable_color"), get_theme_color(SNAME("error_color"), EditorStringName(Editor)));
	}
	bound_edit->set_tooltip_text(bound ? vformat(TTR("Bound to the system parameter \"%s\": its value comes from the parameter (the instance's override, or its default)."), binding) : String());
	bind_button->set_tooltip_text(bound ? TTR("Bind to another parameter, or unbind.") : TTR("Bind to a system parameter."));
}

void VFXBindingProperty::_bind_menu_about_to_popup() {
	PopupMenu *popup = bind_button->get_popup();
	popup->clear();
	const VFXBlock *vfx_block = ObjectDB::get_instance<VFXBlock>(block);
	const StringName binding = vfx_block && editor ? vfx_block->get_binding(editor->get_edited_property()) : StringName();
	const Ref<VFXSystem> system = _get_system();
	int fitting = 0;
	if (system.is_valid()) {
		for (int i = 0; i < system->get_parameter_count(); i++) {
			if (!accepts(property_type, hint_string, system->get_parameter_type(i))) {
				continue;
			}
			const StringName name = system->get_parameter_name(i);
			popup->add_radio_check_item(name, i);
			popup->set_item_metadata(-1, name);
			popup->set_item_checked(-1, name == binding);
			fitting++;
		}
	}
	if (fitting == 0) {
		popup->add_item(system.is_valid() ? TTR("No parameter of this type (add one in the VFX dock)") : TTR("Open the effect in the VFX dock to bind"));
		popup->set_item_disabled(-1, true);
	}
	popup->add_separator();
	popup->add_item(TTR("Unbind"), BIND_ID_UNBIND);
	popup->set_item_disabled(-1, binding == StringName());
}

void VFXBindingProperty::_bind_id_pressed(int p_id) {
	VFXEditor *dock = ObjectDB::get_instance<VFXEditor>(vfx_editor);
	const Ref<VFXBlock> vfx_block = ObjectDB::get_instance<VFXBlock>(block);
	if (!dock || vfx_block.is_null() || !editor) {
		return;
	}
	const StringName bound_property = editor->get_edited_property();
	if (p_id == BIND_ID_UNBIND) {
		dock->unbind_block_property(vfx_block, bound_property);
		return;
	}
	PopupMenu *popup = bind_button->get_popup();
	const int index = popup->get_item_index(p_id);
	ERR_FAIL_COND(index == -1);
	dock->bind_block_property(vfx_block, bound_property, popup->get_item_metadata(index));
}

void VFXBindingProperty::_resource_selected(const String &p_path, const Ref<Resource> &p_resource) {
	emit_signal(SNAME("resource_selected"), p_path, p_resource);
}

void VFXBindingProperty::_object_id_selected(const StringName &p_property, int64_t p_id) {
	emit_signal(SNAME("object_id_selected"), p_property, p_id);
}

void VFXBindingProperty::_set_read_only(bool p_read_only) {
	if (editor) {
		editor->set_read_only(p_read_only);
	}
	bind_button->set_disabled(p_read_only);
}

PopupMenu *VFXBindingProperty::get_bind_popup() {
	_bind_menu_about_to_popup();
	return bind_button->get_popup();
}

bool VFXBindingProperty::is_bound_shown() const {
	return bound_edit->is_visible();
}

String VFXBindingProperty::get_bound_text() const {
	return bound_edit->get_text();
}

void VFXBindingProperty::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			// The block's own `changed` covers bind and unbind; the system's covers a parameter
			// that is renamed, removed or retyped.
			Ref<VFXBlock> vfx_block = ObjectDB::get_instance<VFXBlock>(block);
			const Callable on_changed = callable_mp(this, &VFXBindingProperty::_block_changed);
			if (vfx_block.is_valid() && !vfx_block->is_connected(CoreStringName(changed), on_changed)) {
				vfx_block->connect_changed(on_changed);
			}
			const Ref<VFXSystem> system = _get_system();
			if (system.is_valid() && !system->is_connected(CoreStringName(changed), on_changed)) {
				system->connect_changed(on_changed);
			}
			_update_binding();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			const Callable on_changed = callable_mp(this, &VFXBindingProperty::_block_changed);
			Ref<VFXBlock> vfx_block = ObjectDB::get_instance<VFXBlock>(block);
			if (vfx_block.is_valid() && vfx_block->is_connected(CoreStringName(changed), on_changed)) {
				vfx_block->disconnect_changed(on_changed);
			}
			const Ref<VFXSystem> system = _get_system();
			if (system.is_valid() && system->is_connected(CoreStringName(changed), on_changed)) {
				system->disconnect_changed(on_changed);
			}
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			bind_button->set_button_icon(get_editor_theme_icon(SNAME("Slot")));
		} break;
	}
}

void VFXBindingProperty::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_bind_popup"), &VFXBindingProperty::get_bind_popup);
	ClassDB::bind_method(D_METHOD("is_bound_shown"), &VFXBindingProperty::is_bound_shown);
	ClassDB::bind_method(D_METHOD("get_bound_text"), &VFXBindingProperty::get_bound_text);
}

VFXBindingProperty::VFXBindingProperty() {
	hbox = memnew(HBoxContainer);
	add_child(hbox);

	bound_edit = memnew(LineEdit);
	bound_edit->set_editable(false);
	bound_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	bound_edit->set_accessibility_name(TTRC("Bound Parameter"));
	bound_edit->hide();
	hbox->add_child(bound_edit);

	bind_button = memnew(MenuButton);
	bind_button->set_flat(true);
	bind_button->set_accessibility_name(TTRC("Bind to Parameter"));
	bind_button->set_tooltip_text(TTRC("Bind to a system parameter."));
	bind_button->connect(SNAME("about_to_popup"), callable_mp(this, &VFXBindingProperty::_bind_menu_about_to_popup));
	bind_button->get_popup()->connect(SceneStringName(id_pressed), callable_mp(this, &VFXBindingProperty::_bind_id_pressed));
	hbox->add_child(bind_button);
}

// VFXBlockInspectorPlugin

void VFXBlockInspectorPlugin::set_vfx_editor(Object *p_vfx_editor) {
	vfx_editor = p_vfx_editor ? p_vfx_editor->get_instance_id() : ObjectID();
}

bool VFXBlockInspectorPlugin::can_handle(Object *p_object) {
	// Not while the usual editor of one of its properties is made (that would come back here).
	return Object::cast_to<VFXBlock>(p_object) != nullptr && p_object != creating_for;
}

bool VFXBlockInspectorPlugin::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (!VFXBindingProperty::is_bindable(p_type, p_hint, p_hint_text, p_path)) {
		return false;
	}
	creating_for = p_object;
	EditorProperty *editor = EditorInspector::instantiate_property_editor(p_object, p_type, p_path, p_hint, p_hint_text, p_usage, p_wide);
	creating_for = nullptr;
	if (!editor) {
		return false;
	}
	editor->set_object_and_property(p_object, p_path);
	VFXBindingProperty *property = memnew(VFXBindingProperty);
	property->setup(p_object, editor, p_type, p_hint_text, vfx_editor);
	add_property_editor(p_path, property);
	return true;
}

// VFXPreview

void VFXPreview::_update_camera() {
	// A turntable: the camera sits on a sphere around the effect (the origin) and looks at it with
	// the world's up as its up, so its horizon never rolls. The pitch stays short of the poles,
	// where looking straight down the up axis would leave the view's roll undefined.
	const Vector3 target;
	const Vector3 position = target + Vector3(Math::cos(pitch) * Math::sin(yaw), Math::sin(pitch), Math::cos(pitch) * Math::cos(yaw)) * distance;
	camera->set_transform(Transform3D(Basis::looking_at(target - position, Vector3(0, 1, 0)), position));
}

void VFXPreview::orbit(const Vector2 &p_relative) {
	constexpr float PITCH_LIMIT = Math::PI * 0.5 - 0.05;
	yaw -= p_relative.x * 0.01;
	pitch = CLAMP(pitch + p_relative.y * 0.01, -PITCH_LIMIT, PITCH_LIMIT);
	_update_camera();
}

void VFXPreview::gui_input(const Ref<InputEvent> &p_event) {
	ERR_FAIL_COND(p_event.is_null());
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid() && (motion->get_button_mask().has_flag(MouseButtonMask::LEFT) || motion->get_button_mask().has_flag(MouseButtonMask::RIGHT))) {
		orbit(motion->get_relative());
		accept_event();
		return;
	}
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->is_pressed()) {
		if (button->get_button_index() == MouseButton::WHEEL_UP) {
			distance = MAX(distance / 1.1, 0.5);
		} else if (button->get_button_index() == MouseButton::WHEEL_DOWN) {
			distance = MIN(distance * 1.1, 200.0);
		} else {
			return;
		}
		_update_camera();
		accept_event();
	}
}

VFXInstance3D *VFXPreview::get_instance() const {
	return instance;
}

SubViewport *VFXPreview::get_sub_viewport() const {
	return viewport;
}

Camera3D *VFXPreview::get_camera() const {
	return camera;
}

void VFXPreview::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_instance"), &VFXPreview::get_instance);
	ClassDB::bind_method(D_METHOD("get_camera"), &VFXPreview::get_camera);
	ClassDB::bind_method(D_METHOD("orbit", "relative"), &VFXPreview::orbit);
}

VFXPreview::VFXPreview() {
	set_stretch(true);
	set_custom_minimum_size(Size2(240, 0) * EDSCALE);
	set_tooltip_text(TTRC("Drag to orbit, scroll to zoom."));

	viewport = memnew(SubViewport);
	// A world of its own: nothing here shows in (or is saved with) the edited scene.
	Ref<World3D> world;
	world.instantiate();
	viewport->set_world_3d(world);
	viewport->set_disable_input(true);
	add_child(viewport);

	Ref<Environment> environment;
	environment.instantiate();
	environment->set_background(Environment::BG_COLOR);
	environment->set_bg_color(Color(0.1, 0.1, 0.12));
	environment->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
	environment->set_ambient_light_color(Color(0.5, 0.5, 0.5));

	camera = memnew(Camera3D);
	camera->set_perspective(50, 0.05, 500);
	camera->set_environment(environment);
	viewport->add_child(camera);

	DirectionalLight3D *light = memnew(DirectionalLight3D);
	light->set_transform(Transform3D().looking_at(Vector3(-1, -2, -1), Vector3(0, 1, 0)));
	viewport->add_child(light);

	instance = memnew(VFXInstance3D);
	viewport->add_child(instance);

	// Slightly above the effect, looking down on it.
	pitch = Math::deg_to_rad(20.0);
	yaw = Math::deg_to_rad(30.0);
	_update_camera();
}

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
	instance_id = p_instance ? p_instance->get_instance_id() : ObjectID();
	// Follows the instance's `system` (set in the Inspector, undone) and notices it being freed.
	set_process_internal(p_instance != nullptr);
	_set_system(p_system);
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
	}
	// It plays while the dock is visible.
	if (own && is_visible_in_tree() && !preview_instance->is_playing()) {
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

void VFXEditor::preview_play() {
	VFXInstance3D *target = _get_preview_target();
	ERR_FAIL_NULL(target);
	preview_wanted = true;
	target->play();
}

void VFXEditor::preview_stop() {
	VFXInstance3D *target = _get_preview_target();
	ERR_FAIL_NULL(target);
	preview_wanted = false;
	restart_timer->stop();
	_stop_instance(target);
}

void VFXEditor::preview_restart() {
	VFXInstance3D *target = _get_preview_target();
	ERR_FAIL_NULL(target);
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
	if (p_block->get_binding(p_property) == p_parameter) {
		return;
	}
	// A block of the edited system shares its history; any other block has its own.
	Object *context = is_part_of_system(p_block.ptr()) ? (Object *)system.ptr() : (Object *)p_block.ptr();
	EditorUndoRedoManager *undo_redo = vfx_begin_action(vformat(TTR("Bind %s to VFX Parameter %s"), p_property, p_parameter), context);
	undo_redo->add_do_method(p_block.ptr(), "bind_property", p_property, p_parameter);
	// The whole set: the bindings keep their order.
	undo_redo->add_undo_method(p_block.ptr(), "set_bindings", p_block->get_bindings());
	undo_redo->commit_action();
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
		case NOTIFICATION_INTERNAL_PROCESS: {
			VFXInstance3D *instance = _get_instance();
			if (!instance) {
				edit(Ref<VFXSystem>(), nullptr); // The node was freed.
				return;
			}
			if (instance->get_system() != system) {
				_set_system(instance->get_system());
			}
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
	ClassDB::bind_method(D_METHOD("show_generated_shader", "emitter"), &VFXEditor::show_generated_shader, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("get_generated_shader_text"), &VFXEditor::get_generated_shader_text);
	ClassDB::bind_method(D_METHOD("get_generated_shader_errors"), &VFXEditor::get_generated_shader_errors);
	ClassDB::bind_method(D_METHOD("is_generated_shader_visible"), &VFXEditor::is_generated_shader_visible);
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
	graph->connect(SNAME("block_selected"), callable_mp(this, &VFXEditor::_block_selected));
	graph->connect(SNAME("emitter_selected"), callable_mp(this, &VFXEditor::_emitter_selected));
	graph->connect(SNAME("output_selected"), callable_mp(this, &VFXEditor::_output_selected));
	graph->connect(SNAME("selection_changed"), callable_mp(this, &VFXEditor::_update_toolbar));
	graph_split->add_child(graph);

	preview = memnew(VFXPreview);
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

void VFXEditorPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			vfx_editor = memnew(VFXEditor);
			EditorDockManager::get_singleton()->add_dock(vfx_editor);
			vfx_editor->close();
			inspector_plugin.instantiate();
			inspector_plugin->set_vfx_editor(vfx_editor);
			add_inspector_plugin(inspector_plugin);
		} break;
		case NOTIFICATION_EXIT_TREE: {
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
	// A system resource is edited by the Inspector's owner, so the editor hides the dock as soon
	// as the Inspector shows another object, which the dock itself causes when it inspects an
	// emitter, block or output. Stay while the Inspector shows (or is about to show) a part of
	// the system; anything else hides the dock. A system edited through a VFXInstance3D belongs
	// to the scene tree's selection and hides with it.
	if (!vfx_editor || vfx_editor->get_instance() || vfx_editor->get_system().is_null()) {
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

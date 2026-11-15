/**************************************************************************/
/*  vfx_parameter_panel.cpp                                               */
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

#include "vfx_parameter_panel.h"

#include "vfx_graph.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/inspector/editor_inspector.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"

namespace {

constexpr const char DEFAULT_PREFIX[] = "default/";
constexpr int DEFAULT_PREFIX_LENGTH = sizeof(DEFAULT_PREFIX) - 1;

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
		// The name and the type share what the row buttons leave; they shrink (the type clips
		// its text) so the row always fits the panel and its buttons stay in view, at any
		// editor scale.
		row.name_edit->set_h_size_flags(SIZE_EXPAND_FILL);
		row.name_edit->set_custom_minimum_size(Size2(40 * EDSCALE, 0));
		row.name_edit->add_theme_constant_override(SNAME("minimum_character_width"), 0);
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
		// Its width does not depend on the type's name, so a row (and the panel) never widens.
		row.type_button->set_fit_to_longest_item(false);
		row.type_button->set_clip_text(true);
		row.type_button->set_h_size_flags(SIZE_EXPAND_FILL);
		row.type_button->set_custom_minimum_size(Size2(40 * EDSCALE, 0));
		row.type_button->set_accessibility_name(TTR("Parameter Type"));
		row.type_button->set_tooltip_text(vformat(TTR("The parameter's type (%s). Changing it resets the default."), get_type_name(row.type)));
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
	// Bound block properties and the operators that read the parameter follow (rename_parameter()
	// rewrites them), and back on undo.
	EditorUndoRedoManager *undo_redo = vfx_begin_action(TTR("Rename VFX Parameter"), system.ptr());
	undo_redo->add_do_method(system.ptr(), "rename_parameter", p_from, p_to);
	undo_redo->add_undo_method(system.ptr(), "rename_parameter", p_to, p_from);
	// After the reverse rename: what already named `p_to` gets back exactly what it had.
	RenameGuards guards;
	get_rename_guards(system, p_to, guards);
	for (uint32_t i = 0; i < guards.blocks.size(); i++) {
		undo_redo->add_undo_method(guards.blocks[i].ptr(), "set_bindings", guards.bindings[i]);
	}
	for (const Ref<VFXOperator> &op : guards.operators) {
		undo_redo->add_undo_property(op.ptr(), "parameter_name", p_to);
	}
	undo_redo->commit_action();
	return true;
}

void VFXParameterPanel::get_rename_guards(const Ref<VFXSystem> &p_system, const StringName &p_to, RenameGuards &r_guards) {
	ERR_FAIL_COND(p_system.is_null());
	for (int i = 0; i < p_system->get_emitter_count(); i++) {
		const Ref<VFXEmitter> emitter = p_system->get_emitter(i);
		for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
			for (const Ref<VFXBlock> &block : emitter->get_blocks(stage)) {
				const Dictionary bindings = block->get_bindings();
				bool names_target = false;
				for (const KeyValue<Variant, Variant> &binding : bindings) {
					names_target = names_target || StringName(binding.value) == p_to;
				}
				if (names_target) {
					r_guards.blocks.push_back(block);
					r_guards.bindings.push_back(bindings);
				}
			}
		}
		// Parameter, Sample Curve and Sample Gradient read a parameter by `parameter_name`.
		for (const int id : emitter->get_operator_ids()) {
			const Ref<VFXOperator> op = emitter->get_operator(id);
			bool valid = false;
			const Variant name = op->get("parameter_name", &valid);
			if (valid && (name.get_type() == Variant::STRING_NAME || name.get_type() == Variant::STRING) && StringName(name) == p_to) {
				r_guards.operators.push_back(op);
			}
		}
	}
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

	// The rows fit the panel's width (their fields shrink), so nothing is hidden behind a
	// horizontal scroll bar.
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

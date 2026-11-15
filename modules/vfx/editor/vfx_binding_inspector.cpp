/**************************************************************************/
/*  vfx_binding_inspector.cpp                                             */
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

#include "vfx_binding_inspector.h"

#include "../vfx_operators_input.h"
#include "../vfx_operators_sampling.h"
#include "vfx_editor_plugin.h"
#include "vfx_graph.h"
#include "vfx_graph_operators.h"
#include "vfx_parameter_panel.h"

#include "core/core_string_names.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/box_container.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/popup_menu.h"

namespace {

constexpr int BIND_ID_UNBIND = 1 << 20;
constexpr int BIND_ID_UNLINK = BIND_ID_UNBIND + 1;

// The operator parameter menu: "None" and the hint shown when nothing else can be picked (the
// parameters' ids are their indices).
constexpr int PICK_ID_NONE = 1 << 20;
constexpr int PICK_ID_HINT = PICK_ID_NONE + 1;

} // namespace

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

void VFXBindingProperty::setup(Object *p_block, EditorProperty *p_editor, Variant::Type p_type, const String &p_hint_string, ObjectID p_vfx_editor, bool p_full_width, bool p_linkable) {
	block = p_block->get_instance_id();
	linkable = p_linkable;
	editor = p_editor;
	property_type = p_type;
	hint_string = p_hint_string;
	vfx_editor = p_vfx_editor;
	full_width = p_full_width;
	if (full_width) {
		set_bottom_editor(hbox);
	}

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

void VFXBindingProperty::_disconnect_system() {
	const Callable on_changed = callable_mp(this, &VFXBindingProperty::_block_changed);
	Object *connected = ObjectDB::get_instance(connected_system);
	if (connected && connected->is_connected(CoreStringName(changed), on_changed)) {
		connected->disconnect(CoreStringName(changed), on_changed);
	}
	connected_system = ObjectID();
}

void VFXBindingProperty::_follow_dock_system() {
	const VFXEditor *dock = ObjectDB::get_instance<VFXEditor>(vfx_editor);
	const Ref<VFXSystem> dock_system = dock && is_inside_tree() ? dock->get_system() : Ref<VFXSystem>();
	const ObjectID dock_system_id = dock_system.is_valid() ? dock_system->get_instance_id() : ObjectID();
	if (dock_system_id == connected_system) {
		return;
	}
	// From the system it connected to (not the dock's new one) to the dock's.
	_disconnect_system();
	if (dock_system.is_valid()) {
		dock_system->connect_changed(callable_mp(this, &VFXBindingProperty::_block_changed));
		connected_system = dock_system_id;
	}
	// The binding may be valid, missing or of the wrong type in the other system.
	_update_binding();
}

void VFXBindingProperty::_apply_bound_state() {
	// Bound: read-only (so no revert arrow, nor "Revert Value" in the menu) and no key button.
	applying_bound_state = true;
	set_read_only(inspector_read_only || editor_replaced);
	applying_bound_state = false;
	EditorProperty::set_keying(keying_requested && !editor_replaced);
	update_editor_property_status();
}

void VFXBindingProperty::set_keying(bool p_keying) {
	keying_requested = p_keying;
	EditorProperty::set_keying(p_keying && !editor_replaced);
}

String VFXBindingProperty::_get_link_text(const VFXBlock *p_block, int p_operator, bool &r_valid) const {
	r_valid = true;
	const Ref<VFXSystem> system = _get_system();
	if (system.is_null()) {
		// Not in the dock's system: the operator cannot be looked up.
		return vformat(TTR("Linked: operator %d"), p_operator);
	}
	for (int i = 0; i < system->get_emitter_count(); i++) {
		const Ref<VFXEmitter> emitter = system->get_emitter(i);
		bool found = false;
		for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
			for (const Ref<VFXBlock> &other : emitter->get_blocks(stage)) {
				found = found || other.ptr() == p_block;
			}
		}
		if (!found) {
			continue;
		}
		const Ref<VFXOperator> op = emitter->get_operator(p_operator);
		if (op.is_valid()) {
			return vformat(TTR("Linked: %s"), op->get_operator_name());
		}
		break;
	}
	r_valid = false;
	return vformat(TTR("Linked: operator %d (missing)"), p_operator);
}

void VFXBindingProperty::_update_binding() {
	const VFXBlock *vfx_block = ObjectDB::get_instance<VFXBlock>(block);
	if (!vfx_block || !editor) {
		return;
	}
	const StringName edited_property = editor->get_edited_property();
	const StringName binding = vfx_block->get_binding(edited_property);
	// A link wins over a binding (only a hand-edited file has both), as the compiler reads it.
	int link_operator = -1;
	StringName link_output;
	const bool linked = linkable && vfx_block->get_link(edited_property, link_operator, link_output);
	const bool bound = !linked && binding != StringName();
	String text;
	bool valid = true;
	if (linked) {
		text = _get_link_text(vfx_block, link_operator, valid);
	} else if (bound) {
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
	if (shown && binding == shown_binding && linked == is_linked && bound_edit->get_text() == text) {
		return; // Nothing new: most edits of a block are not about its bindings or links.
	}
	shown = true;
	shown_binding = binding;
	is_linked = linked;
	if (editor_replaced != (bound || linked)) {
		editor_replaced = bound || linked;
		_apply_bound_state();
	}

	// A link takes the whole width under the name (it would be cut beside it); a vector is
	// there already.
	set_bottom_editor(full_width || linked ? hbox : nullptr);
	update_minimum_size();
	queue_sort();

	editor->set_visible(!editor_replaced);
	bound_edit->set_visible(editor_replaced);
	bound_edit->set_text(text);
	if (valid) {
		bound_edit->remove_theme_color_override(SNAME("font_uneditable_color"));
	} else {
		bound_edit->add_theme_color_override(SNAME("font_uneditable_color"), get_theme_color(SNAME("error_color"), EditorStringName(Editor)));
	}
	String tooltip;
	if (linked) {
		// The text first: it is shown in full here, whatever the width.
		tooltip = text + "\n" + vformat(TTR("Linked to the output \"%s\" of an operator: its value comes from the operator graph."), link_output);
	} else if (bound) {
		tooltip = vformat(TTR("Bound to the system parameter \"%s\": its value comes from the parameter (the instance's override, or its default)."), binding);
	}
	bound_edit->set_tooltip_text(tooltip);
	if (linked) {
		bind_button->set_tooltip_text(TTR("Unlink, or bind to a system parameter instead of the link."));
	} else {
		bind_button->set_tooltip_text(bound ? TTR("Bind to another parameter, or unbind.") : TTR("Bind to a system parameter."));
	}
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
	// A linked property can be unlinked (binding it unlinks it too).
	if (linkable && vfx_block && editor && vfx_block->is_linked(editor->get_edited_property())) {
		popup->add_item(TTR("Unlink"), BIND_ID_UNLINK);
		popup->set_item_disabled(-1, system.is_null());
	}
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
	if (p_id == BIND_ID_UNLINK) {
		dock->unlink_block_property(vfx_block, bound_property);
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
	if (!applying_bound_state) {
		inspector_read_only = p_read_only;
		if (editor_replaced && !p_read_only) {
			// The Inspector made it editable: it stays read-only while bound.
			applying_bound_state = true;
			set_read_only(true);
			applying_bound_state = false;
		}
	}
	// The usual editor and the bind menu follow the Inspector only.
	if (editor) {
		editor->set_read_only(inspector_read_only);
	}
	bind_button->set_disabled(inspector_read_only);
}

PopupMenu *VFXBindingProperty::get_bind_popup() {
	_bind_menu_about_to_popup();
	return bind_button->get_popup();
}

bool VFXBindingProperty::is_bound_shown() const {
	return bound_edit->is_visible() && !is_linked;
}

bool VFXBindingProperty::is_linked_shown() const {
	return bound_edit->is_visible() && is_linked;
}

String VFXBindingProperty::get_bound_text() const {
	return bound_edit->get_text();
}

bool VFXBindingProperty::is_revert_shown() const {
	// As EditorProperty draws it.
	return can_revert_to_default() && !is_read_only();
}

void VFXBindingProperty::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			// The block's own `changed` covers bind and unbind; the system's covers a parameter
			// that is renamed, removed or retyped. The system is the dock's, followed as it
			// changes (the dock may have none yet).
			Ref<VFXBlock> vfx_block = ObjectDB::get_instance<VFXBlock>(block);
			const Callable on_changed = callable_mp(this, &VFXBindingProperty::_block_changed);
			if (vfx_block.is_valid() && !vfx_block->is_connected(CoreStringName(changed), on_changed)) {
				vfx_block->connect_changed(on_changed);
			}
			VFXEditor *dock = ObjectDB::get_instance<VFXEditor>(vfx_editor);
			const Callable on_dock_system = callable_mp(this, &VFXBindingProperty::_follow_dock_system);
			if (dock && !dock->is_connected(SNAME("edited_system_changed"), on_dock_system)) {
				dock->connect(SNAME("edited_system_changed"), on_dock_system);
			}
			_follow_dock_system();
			_update_binding();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			const Callable on_changed = callable_mp(this, &VFXBindingProperty::_block_changed);
			Ref<VFXBlock> vfx_block = ObjectDB::get_instance<VFXBlock>(block);
			if (vfx_block.is_valid() && vfx_block->is_connected(CoreStringName(changed), on_changed)) {
				vfx_block->disconnect_changed(on_changed);
			}
			VFXEditor *dock = ObjectDB::get_instance<VFXEditor>(vfx_editor);
			const Callable on_dock_system = callable_mp(this, &VFXBindingProperty::_follow_dock_system);
			if (dock && dock->is_connected(SNAME("edited_system_changed"), on_dock_system)) {
				dock->disconnect(SNAME("edited_system_changed"), on_dock_system);
			}
			// From the system it connected to, whatever the dock edits now.
			_disconnect_system();
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			bind_button->set_button_icon(get_editor_theme_icon(SNAME("Slot")));
		} break;
	}
}

void VFXBindingProperty::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_bind_popup"), &VFXBindingProperty::get_bind_popup);
	ClassDB::bind_method(D_METHOD("is_bound_shown"), &VFXBindingProperty::is_bound_shown);
	ClassDB::bind_method(D_METHOD("is_linked_shown"), &VFXBindingProperty::is_linked_shown);
	ClassDB::bind_method(D_METHOD("get_bound_text"), &VFXBindingProperty::get_bound_text);
	ClassDB::bind_method(D_METHOD("is_revert_shown"), &VFXBindingProperty::is_revert_shown);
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

// VFXOperatorParameterProperty

bool VFXOperatorParameterProperty::has_parameter(const Object *p_object) {
	return Object::cast_to<VFXOperatorParameter>(p_object) || Object::cast_to<VFXOperatorSampleCurve>(p_object) || Object::cast_to<VFXOperatorSampleGradient>(p_object);
}

bool VFXOperatorParameterProperty::can_read(const Object *p_operator, VFXSystem::ParameterType p_type) {
	if (Object::cast_to<VFXOperatorParameter>(p_operator)) {
		return p_type == VFXSystem::PARAM_FLOAT || p_type == VFXSystem::PARAM_INT || p_type == VFXSystem::PARAM_VECTOR2 || p_type == VFXSystem::PARAM_VECTOR3 || p_type == VFXSystem::PARAM_COLOR;
	}
	if (Object::cast_to<VFXOperatorSampleCurve>(p_operator)) {
		return p_type == VFXSystem::PARAM_CURVE;
	}
	if (Object::cast_to<VFXOperatorSampleGradient>(p_operator)) {
		return p_type == VFXSystem::PARAM_GRADIENT;
	}
	return false;
}

void VFXOperatorParameterProperty::get_readable_parameters(const Object *p_operator, const VFXSystem *p_system, LocalVector<int> &r_indices) {
	r_indices.clear();
	if (!p_system) {
		return;
	}
	for (int i = 0; i < p_system->get_parameter_count(); i++) {
		if (can_read(p_operator, p_system->get_parameter_type(i))) {
			r_indices.push_back(i);
		}
	}
}

void VFXOperatorParameterProperty::setup(Object *p_operator, ObjectID p_vfx_editor) {
	op = p_operator->get_instance_id();
	vfx_editor = p_vfx_editor;
}

Ref<VFXSystem> VFXOperatorParameterProperty::_get_system() const {
	const VFXEditor *dock = ObjectDB::get_instance<VFXEditor>(vfx_editor);
	const Object *operator_object = ObjectDB::get_instance(op);
	if (!dock || !operator_object || !dock->is_part_of_system(operator_object)) {
		return Ref<VFXSystem>();
	}
	return dock->get_system();
}

void VFXOperatorParameterProperty::update_property() {
	_update_text();
}

void VFXOperatorParameterProperty::_update_text() {
	const Object *operator_object = ObjectDB::get_instance(op);
	if (!operator_object) {
		return;
	}
	// As set, even if the system has no such parameter (the compiler reports that).
	const StringName name = operator_object->get(SNAME("parameter_name"));
	menu_button->set_text(name == StringName() ? TTR("None") : String(name));
	menu_button->set_tooltip_text(name == StringName() ? TTR("Pick the system parameter to read.") : vformat(TTR("Reads the system parameter \"%s\". Pick another, or None."), name));
}

void VFXOperatorParameterProperty::_menu_about_to_popup() {
	PopupMenu *popup = menu_button->get_popup();
	popup->clear();
	const Object *operator_object = ObjectDB::get_instance(op);
	const StringName current = operator_object ? StringName(operator_object->get(SNAME("parameter_name"))) : StringName();
	popup->add_radio_check_item(TTR("None"), PICK_ID_NONE);
	popup->set_item_checked(-1, current == StringName());
	const Ref<VFXSystem> system = _get_system();
	LocalVector<int> readable;
	get_readable_parameters(operator_object, system.ptr(), readable);
	for (const int index : readable) {
		const StringName name = system->get_parameter_name(index);
		popup->add_radio_check_item(vformat("%s (%s)", name, VFXParameterPanel::get_type_name(system->get_parameter_type(index))), index);
		popup->set_item_metadata(-1, name);
		popup->set_item_checked(-1, name == current);
	}
	if (readable.is_empty()) {
		popup->add_item(system.is_valid() ? TTR("No parameter of a type it reads (add one in the VFX dock)") : TTR("Open the effect in the VFX dock to pick a parameter"), PICK_ID_HINT);
		popup->set_item_disabled(-1, true);
	}
}

void VFXOperatorParameterProperty::_menu_id_pressed(int p_id) {
	Object *operator_object = ObjectDB::get_instance(op);
	if (!operator_object || p_id == PICK_ID_HINT) {
		return;
	}
	StringName name;
	if (p_id != PICK_ID_NONE) {
		const PopupMenu *popup = menu_button->get_popup();
		const int item = popup->get_item_index(p_id);
		ERR_FAIL_COND(item == -1);
		// Looked up by name when picked (the menu was filled when it opened).
		name = popup->get_item_metadata(item);
	}
	const Ref<VFXSystem> system = _get_system();
	Dictionary do_values;
	Dictionary undo_values;
	if (!get_pick_changes(operator_object, system.ptr(), name, do_values, undo_values)) {
		return;
	}
	// An operator of the edited system shares its history; any other has its own.
	Object *context = system.is_valid() ? (Object *)system.ptr() : operator_object;
	EditorUndoRedoManager *undo_redo = vfx_begin_action(TTR("Set VFX Operator Parameter"), context);
	for (const KeyValue<Variant, Variant> &entry : do_values) {
		undo_redo->add_do_property(operator_object, entry.key, entry.value);
		undo_redo->add_undo_property(operator_object, entry.key, undo_values[entry.key]);
	}
	undo_redo->commit_action();
}

bool VFXOperatorParameterProperty::get_pick_changes(const Object *p_operator, const VFXSystem *p_system, const StringName &p_parameter, Dictionary &r_do, Dictionary &r_undo) {
	r_do.clear();
	r_undo.clear();
	ERR_FAIL_COND_V(!has_parameter(p_operator), false);
	VFXSystem::ParameterType type = VFXSystem::PARAM_FLOAT;
	if (p_parameter != StringName()) {
		const int index = p_system ? p_system->find_parameter(p_parameter) : -1;
		ERR_FAIL_COND_V_MSG(index == -1, false, vformat("No parameter %s in the system.", p_parameter));
		type = p_system->get_parameter_type(index);
		ERR_FAIL_COND_V_MSG(!can_read(p_operator, type), false, vformat("The operator cannot read the parameter %s.", p_parameter));
	}
	// The Parameter operator's type follows the parameter's, so its output port does too.
	const VFXOperatorParameter *parameter_operator = Object::cast_to<VFXOperatorParameter>(p_operator);
	if (parameter_operator && p_parameter != StringName() && parameter_operator->get_parameter_type() != type) {
		r_do["parameter_type"] = int(type);
		r_undo["parameter_type"] = int(parameter_operator->get_parameter_type());
	}
	const StringName current = p_operator->get(SNAME("parameter_name"));
	if (current != p_parameter) {
		r_do["parameter_name"] = p_parameter;
		r_undo["parameter_name"] = current;
	}
	return !r_do.is_empty();
}

void VFXOperatorParameterProperty::_set_read_only(bool p_read_only) {
	menu_button->set_disabled(p_read_only);
}

PackedStringArray VFXOperatorParameterProperty::get_menu_items() {
	_menu_about_to_popup();
	const PopupMenu *popup = menu_button->get_popup();
	PackedStringArray items;
	for (int i = 0; i < popup->get_item_count(); i++) {
		items.push_back(popup->get_item_text(i));
	}
	return items;
}

void VFXOperatorParameterProperty::pick(int p_index) {
	_menu_about_to_popup();
	const PopupMenu *popup = menu_button->get_popup();
	ERR_FAIL_INDEX(p_index, popup->get_item_count());
	ERR_FAIL_COND_MSG(popup->is_item_disabled(p_index), "That item cannot be picked.");
	_menu_id_pressed(popup->get_item_id(p_index));
}

void VFXOperatorParameterProperty::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			// Shown at once after a pick, its undo or a script's edit (the Inspector polls later).
			Ref<VFXOperator> vfx_operator = ObjectDB::get_instance<VFXOperator>(op);
			const Callable on_changed = callable_mp(this, &VFXOperatorParameterProperty::_update_text);
			if (vfx_operator.is_valid() && !vfx_operator->is_connected(CoreStringName(changed), on_changed)) {
				vfx_operator->connect_changed(on_changed);
			}
			_update_text();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			Ref<VFXOperator> vfx_operator = ObjectDB::get_instance<VFXOperator>(op);
			const Callable on_changed = callable_mp(this, &VFXOperatorParameterProperty::_update_text);
			if (vfx_operator.is_valid() && vfx_operator->is_connected(CoreStringName(changed), on_changed)) {
				vfx_operator->disconnect_changed(on_changed);
			}
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			menu_button->set_button_icon(get_editor_theme_icon(SNAME("GuiDropdown")));
		} break;
	}
}

void VFXOperatorParameterProperty::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_menu_items"), &VFXOperatorParameterProperty::get_menu_items);
	ClassDB::bind_method(D_METHOD("pick", "index"), &VFXOperatorParameterProperty::pick);
}

VFXOperatorParameterProperty::VFXOperatorParameterProperty() {
	menu_button = memnew(MenuButton);
	menu_button->set_flat(true);
	menu_button->set_theme_type_variation(SNAME("EditorInspectorButton"));
	menu_button->set_clip_text(true);
	menu_button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
	menu_button->set_icon_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
	// Parameter names are not translated.
	menu_button->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	menu_button->get_popup()->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	menu_button->set_h_size_flags(SIZE_EXPAND_FILL);
	menu_button->set_accessibility_name(TTRC("System Parameter"));
	menu_button->connect(SNAME("about_to_popup"), callable_mp(this, &VFXOperatorParameterProperty::_menu_about_to_popup));
	menu_button->get_popup()->connect(SceneStringName(id_pressed), callable_mp(this, &VFXOperatorParameterProperty::_menu_id_pressed));
	add_child(menu_button);
	add_focusable(menu_button);
}

// VFXBlockInspectorPlugin

void VFXBlockInspectorPlugin::set_vfx_editor(Object *p_vfx_editor) {
	vfx_editor = p_vfx_editor ? p_vfx_editor->get_instance_id() : ObjectID();
}

bool VFXBlockInspectorPlugin::can_handle(Object *p_object) {
	// Not while the usual editor of one of its properties is made (that would come back here).
	return (Object::cast_to<VFXBlock>(p_object) != nullptr || VFXOperatorParameterProperty::has_parameter(p_object)) && p_object != creating_for;
}

bool VFXBlockInspectorPlugin::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (VFXOperatorParameterProperty::has_parameter(p_object)) {
		if (p_path != "parameter_name") {
			return false;
		}
		VFXOperatorParameterProperty *property = memnew(VFXOperatorParameterProperty);
		property->setup(p_object, vfx_editor);
		add_property_editor(p_path, property);
		return true;
	}
	VFXOperator::PortType port_type = VFXOperator::PORT_FLOAT;
	const bool linkable = VFXGraphOperators::get_linked_port_type(PropertyInfo(p_type, p_path, p_hint, p_hint_text), port_type);
	// A Vector4 cannot be bound, but it can be linked: while it is, it shows the link. (Linking
	// and unlinking refresh the Inspector.)
	const VFXBlock *vfx_block = Object::cast_to<VFXBlock>(p_object);
	if (!VFXBindingProperty::is_bindable(p_type, p_hint, p_hint_text, p_path) && !(linkable && vfx_block && vfx_block->is_linked(p_path))) {
		return false;
	}
	// A vector laid out horizontally (the editor's default) puts its fields side by side: beside
	// the name and the bind button they would be too narrow to show their values, so they go
	// under the name, across the Inspector, with the bind button at their end.
	const bool vector = p_type == Variant::VECTOR2 || p_type == Variant::VECTOR3 || p_type == Variant::VECTOR4;
	const bool full_width = vector && bool(EDITOR_GET("interface/inspector/horizontal_vector_types_editing"));
	creating_for = p_object;
	EditorProperty *editor = EditorInspector::instantiate_property_editor(p_object, p_type, p_path, p_hint, p_hint_text, p_usage, p_wide || full_width);
	creating_for = nullptr;
	if (!editor) {
		return false;
	}
	editor->set_object_and_property(p_object, p_path);
	VFXBindingProperty *property = memnew(VFXBindingProperty);
	property->setup(p_object, editor, p_type, p_hint_text, vfx_editor, full_width, linkable);
	add_property_editor(p_path, property);
	return true;
}

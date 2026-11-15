/**************************************************************************/
/*  vfx_binding_inspector.h                                               */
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

#pragma once

#include "../vfx_system.h"

#include "core/templates/local_vector.h"
#include "editor/inspector/editor_inspector.h"

class HBoxContainer;
class LineEdit;
class MenuButton;
class PopupMenu;

// An Inspector property of a VFXBlock that can be bound to a system parameter: its usual editor
// with a "bind" menu beside it that lists the parameters of a fitting type and "Unbind". While
// bound, the usual editor gives way to the parameter's name, read-only, and the property shows no
// revert arrow and no key button (they would act on the hidden constant). A property linked to an
// operator output (numbers, vectors and colours) shows "Linked: <operator>" the same way; the link
// wins over a binding, as in the compiler. Its menu then has "Unlink", and binding it replaces the
// link (one action each). It follows the block's bindings and links by itself
// (bind, unbind, link, unlink, undo, a parameter of the dock's system renamed, removed or retyped,
// an operator renamed by its settings or removed; it listens to whichever system the dock edits).
// A vector (laid out horizontally, the editor's default) takes the full width under the
// property's name, so its fields stay readable; so does the "Linked: ..." text of any property,
// and its tooltip repeats it in full. "Unlink" is disabled for a block outside the dock's system,
// as binding is.
class VFXBindingProperty : public EditorProperty {
	GDCLASS(VFXBindingProperty, EditorProperty);

	EditorProperty *editor = nullptr; // The usual editor of the property.
	HBoxContainer *hbox = nullptr;
	LineEdit *bound_edit = nullptr;
	MenuButton *bind_button = nullptr;
	ObjectID vfx_editor; // The dock: it knows the system and makes the undo/redo actions.
	ObjectID block;
	Variant::Type property_type = Variant::NIL;
	String hint_string;
	StringName shown_binding;
	bool shown = false;
	// A number, vector or colour: it can be linked to an operator output.
	bool linkable = false;
	// The editor is under the name whatever is shown (see setup()).
	bool full_width = false;
	// As shown: the usual editor gives way to the binding or the link (read-only, no key button).
	bool editor_replaced = false;
	bool is_linked = false;
	// The system whose `changed` this property listens to: the dock's, as of the last change.
	ObjectID connected_system;
	// What the Inspector asked for; while bound, the property is read-only and not keyed anyway.
	bool inspector_read_only = false;
	bool keying_requested = false;
	bool applying_bound_state = false;

	Ref<VFXSystem> _get_system() const;
	// The text shown for a link to the operator `p_operator` of the block's emitter; `r_valid` is
	// false if the emitter has no such operator.
	String _get_link_text(const VFXBlock *p_block, int p_operator, bool &r_valid) const;
	// Listens to the dock's current system (and no other).
	void _follow_dock_system();
	void _disconnect_system();
	void _apply_bound_state();
	void _block_changed();
	void _update_binding();
	void _bind_menu_about_to_popup();
	void _bind_id_pressed(int p_id);
	void _resource_selected(const String &p_path, const Ref<Resource> &p_resource);
	void _object_id_selected(const StringName &p_property, int64_t p_id);

protected:
	void _notification(int p_what);
	static void _bind_methods();
	virtual void _set_read_only(bool p_read_only) override;

public:
	// Numbers, vectors, colours and textures (curves and gradients included) can be bound;
	// choices (enums), flags, booleans and text cannot, nor the block's `enabled`.
	static bool is_bindable(Variant::Type p_type, PropertyHint p_hint, const String &p_hint_string, const String &p_path);
	// Whether a parameter of the type can feed the property, as the compiler checks it.
	static bool accepts(Variant::Type p_type, const String &p_hint_string, VFXSystem::ParameterType p_parameter_type);

	virtual void update_property() override;
	virtual void set_keying(bool p_keying) override;
	// `p_full_width`: the editor goes under the property's name, across the Inspector.
	// `p_linkable`: the property can be linked to an operator output.
	void setup(Object *p_block, EditorProperty *p_editor, Variant::Type p_type, const String &p_hint_string, ObjectID p_vfx_editor, bool p_full_width = false, bool p_linkable = false);

	// For scripted checks: the "bind" menu (filled when it opens, or by this call) and the shown
	// state.
	PopupMenu *get_bind_popup();
	bool is_bound_shown() const;
	bool is_linked_shown() const;
	// The parameter's name while bound, "Linked: <operator>" while linked.
	String get_bound_text() const;
	// Whether the revert arrow is shown.
	bool is_revert_shown() const;

	VFXBindingProperty();
};

// The Inspector property `parameter_name` of an operator that reads a system parameter (Parameter,
// Sample Curve, Sample Gradient): a button showing the name ("None" if empty; a name that is not
// a parameter, set by a script, is shown as is) whose menu lists "None" and the parameters of the
// dock's system the operator can read, in the system's order, each with its type. Picking one is
// one action, "Set VFX Operator Parameter", that sets `parameter_name` and, for the Parameter
// operator, `parameter_type` to the parameter's type (so its output follows); "None" clears the
// name. An operator outside the dock's system can only be set to "None".
class VFXOperatorParameterProperty : public EditorProperty {
	GDCLASS(VFXOperatorParameterProperty, EditorProperty);

	MenuButton *menu_button = nullptr;
	ObjectID vfx_editor; // The dock: it knows the system.
	ObjectID op;

	// The dock's system if the operator is part of it, else null.
	Ref<VFXSystem> _get_system() const;
	void _update_text();
	void _menu_about_to_popup();
	void _menu_id_pressed(int p_id);

protected:
	void _notification(int p_what);
	static void _bind_methods();
	virtual void _set_read_only(bool p_read_only) override;

public:
	// Whether the object is an operator that reads a system parameter named by `parameter_name`.
	static bool has_parameter(const Object *p_object);
	// Whether the operator can read a parameter of the type: the Parameter operator a Float, Int,
	// Vector2, Vector3 or Color; Sample Curve a Curve; Sample Gradient a Gradient.
	static bool can_read(const Object *p_operator, VFXSystem::ParameterType p_type);
	// The indices of the system's parameters the operator can read, in the system's order.
	static void get_readable_parameters(const Object *p_operator, const VFXSystem *p_system, LocalVector<int> &r_indices);
	// What picking the parameter `p_parameter` of the system (empty: "None") changes on the
	// operator: property name -> new value in `r_do`, -> current value in `r_undo`. Returns false
	// if nothing changes, or (with an error) if the system has no such parameter the operator can
	// read.
	static bool get_pick_changes(const Object *p_operator, const VFXSystem *p_system, const StringName &p_parameter, Dictionary &r_do, Dictionary &r_undo);

	virtual void update_property() override;
	void setup(Object *p_operator, ObjectID p_vfx_editor);

	// For scripted checks: the menu's items (filled as when it opens), and picking the item at
	// `p_index` of them as a click does.
	PackedStringArray get_menu_items();
	void pick(int p_index);

	VFXOperatorParameterProperty();
};

// Blocks: the bindable and linkable properties (VFXBindingProperty). Operators that read a
// parameter: `parameter_name` (VFXOperatorParameterProperty).
class VFXBlockInspectorPlugin : public EditorInspectorPlugin {
	GDCLASS(VFXBlockInspectorPlugin, EditorInspectorPlugin);

	ObjectID vfx_editor;
	// The block whose usual property editor is being made: the plugin stays out of that.
	Object *creating_for = nullptr;

public:
	void set_vfx_editor(Object *p_vfx_editor);
	virtual bool can_handle(Object *p_object) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
};

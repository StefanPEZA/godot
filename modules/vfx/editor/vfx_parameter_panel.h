/**************************************************************************/
/*  vfx_parameter_panel.h                                                 */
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

#include "scene/gui/box_container.h"

class Button;
class EditorProperty;
class Label;
class LineEdit;
class MenuButton;
class OptionButton;

// The defaults of a system's parameters as the properties "default/<name>", so the parameter
// panel can edit them with the editor's own property editors. Read-only: the panel writes
// through undo/redo.
class VFXParameterDefaults : public Object {
	GDCLASS(VFXParameterDefaults, Object);

	Ref<VFXSystem> system;

protected:
	bool _get(const StringName &p_name, Variant &r_ret) const;

public:
	static String get_property_name(const StringName &p_parameter);
	void set_system(const Ref<VFXSystem> &p_system);
};

// The parameter list on the left of the dock: name, type and default of every parameter of the
// system, with add, rename, retype, reorder and remove. Each edit is one undo/redo action that
// undoes exactly (a removed parameter comes back at its index with its type and default). The
// rows are rebuilt only when names or types change, so dragging a default keeps its editor.
class VFXParameterPanel : public VBoxContainer {
	GDCLASS(VFXParameterPanel, VBoxContainer);

	struct Row {
		StringName name;
		VFXSystem::ParameterType type = VFXSystem::PARAM_FLOAT;
		Control *root = nullptr;
		LineEdit *name_edit = nullptr;
		OptionButton *type_button = nullptr;
		Button *up_button = nullptr;
		Button *down_button = nullptr;
		Button *remove_button = nullptr;
		EditorProperty *default_editor = nullptr;
	};

	Ref<VFXSystem> system;
	VFXParameterDefaults *defaults = nullptr;
	LocalVector<Row> rows;

	MenuButton *add_button = nullptr;
	Label *empty_label = nullptr;
	VBoxContainer *list = nullptr;

	bool update_queued = false;
	// Set while rows are rebuilt: the signals of the controls going away are not user input.
	bool updating = false;
	// The parameter whose name field takes the focus after the next rebuild (a new one).
	StringName focus_after_rebuild;

	void _system_changed();
	void _update();
	void _rebuild_rows();
	void _update_icons();
	String _make_unique_name(const String &p_base) const;
	// Whether `p_name` can become the name of the parameter `p_current`; the reason if not.
	bool _check_name(const String &p_name, const StringName &p_current, String *r_reason = nullptr) const;

	void _add_id_pressed(int p_id);
	void _name_changed(const String &p_text, int p_row);
	void _name_submitted(const String &p_text, int p_row);
	void _name_focus_exited(int p_row);
	void _commit_name(int p_row);
	void _type_selected(int p_index, int p_row);
	void _default_changed(const StringName &p_property, const Variant &p_value, const StringName &p_field, bool p_changing, int p_row);
	void _move_pressed(int p_row, int p_offset);
	void _remove_pressed(int p_row);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	static String get_type_name(int p_type);
	static Variant::Type get_variant_type(VFXSystem::ParameterType p_type);
	// The resource class of a resource-typed parameter, else "".
	static String get_resource_class(VFXSystem::ParameterType p_type);
	// What the undo of renaming a parameter to `p_to` puts back after the reverse rename: the
	// references that already named `p_to` (left by a removed parameter of that name), which the
	// reverse rename would move to the old name too. The blocks with such a binding, with all their
	// bindings as they are, and the operators whose `parameter_name` is `p_to`.
	struct RenameGuards {
		LocalVector<Ref<VFXBlock>> blocks;
		LocalVector<Dictionary> bindings;
		LocalVector<Ref<VFXOperator>> operators;
	};
	static void get_rename_guards(const Ref<VFXSystem> &p_system, const StringName &p_to, RenameGuards &r_guards);

	void set_system(const Ref<VFXSystem> &p_system);
	Ref<VFXSystem> get_system() const;

	// Edit operations, each one undo/redo action; the controls call these. Bound for scripted
	// checks. Adds a parameter of the type with a unique name and the type's default; returns
	// its name.
	StringName add_parameter(int p_type);
	// Returns false (and does nothing) if the new name is not a free identifier.
	bool rename_parameter(const StringName &p_from, const StringName &p_to);
	void set_parameter_type(const StringName &p_name, int p_type);
	void set_parameter_default(const StringName &p_name, const Variant &p_value);
	void remove_parameter(const StringName &p_name);
	void move_parameter(int p_from, int p_to);

	// Introspection for scripted checks.
	int get_row_count() const;
	LineEdit *get_name_edit(int p_row) const;
	OptionButton *get_type_button(int p_row) const;
	EditorProperty *get_default_editor(int p_row) const;
	Button *get_row_button(int p_row, int p_which) const; // 0 up, 1 down, 2 remove.
	MenuButton *get_add_button() const;

	VFXParameterPanel();
	~VFXParameterPanel();
};

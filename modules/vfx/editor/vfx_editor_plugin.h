/**************************************************************************/
/*  vfx_editor_plugin.h                                                   */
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

#include "../vfx_instance_3d.h"
#include "../vfx_system.h"

#include "editor/docks/editor_dock.h"
#include "editor/inspector/editor_inspector.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/gui/box_container.h"
#include "scene/gui/subviewport_container.h"

class AcceptDialog;
class Button;
class Camera3D;
class CodeEdit;
class HSplitContainer;
class Label;
class LineEdit;
class MenuButton;
class OptionButton;
class SubViewport;
class Timer;
class VFXGraph;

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

// An Inspector property of a VFXBlock that can be bound to a system parameter: its usual editor
// with a "bind" menu beside it that lists the parameters of a fitting type and "Unbind". While
// bound, the usual editor gives way to the parameter's name, read-only. It follows the block's
// bindings by itself (bind, unbind, undo, a renamed parameter).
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

	Ref<VFXSystem> _get_system() const;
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
	void setup(Object *p_block, EditorProperty *p_editor, Variant::Type p_type, const String &p_hint_string, ObjectID p_vfx_editor);

	// For scripted checks: the "bind" menu (filled when it opens, or by this call) and the shown
	// state.
	PopupMenu *get_bind_popup();
	bool is_bound_shown() const;
	String get_bound_text() const;

	VFXBindingProperty();
};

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

// The dock's own small 3D view of a system that is open as a resource: a VFXInstance3D in a
// world of its own (nothing leaks into the edited scene), with a camera that orbits the origin
// like a turntable when dragged with the mouse (yaw about the world's up axis, pitch above or
// below the effect, never a roll) and zooms with the wheel.
class VFXPreview : public SubViewportContainer {
	GDCLASS(VFXPreview, SubViewportContainer);

	SubViewport *viewport = nullptr;
	Camera3D *camera = nullptr;
	VFXInstance3D *instance = nullptr;
	// Around the world's Y axis, and above the horizon (positive looks down on the effect).
	float yaw = 0.0;
	float pitch = 0.0;
	float distance = 8.0;

	void _update_camera();

protected:
	static void _bind_methods();

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;

	// What a mouse drag by `p_relative` pixels does: right turns the effect to the right, down
	// raises the camera. Bound for scripted checks.
	void orbit(const Vector2 &p_relative);

	VFXInstance3D *get_instance() const;
	SubViewport *get_sub_viewport() const;
	Camera3D *get_camera() const;

	VFXPreview();
};

// The "VFX" bottom dock: a toolbar (Add, Remove and Duplicate Emitter; Play, Stop and Restart of
// the preview; Show Generated Shader), the parameter panel, the VFXGraph of the edited system,
// and the preview viewport when the system is open as a resource. It edits a VFXSystem resource,
// or the system of a VFXInstance3D, which it holds by ObjectID so a freed node never dangles and
// which it follows when its `system` changes. Selecting a block, a context node or an output in
// the graph inspects that resource (Inspector only, so the edited object, and the dock, stay).
//
// Preview: the toolbar plays the edited VFXInstance3D in the scene, or else the dock's own
// preview. Either starts playing by itself: the dock's preview whenever the dock shows, the
// scene's instance when it is selected or the dock shows again. A recompile restarts it
// (debounced, so a dragged slider does not restart it every frame) and the dock's own preview
// starts over when it finishes. The scene's instance is stopped (particles cleared) when the
// dock hides, when another object is edited and before the scene is saved; nothing of it is
// ever saved.
class VFXEditor : public EditorDock {
	GDCLASS(VFXEditor, EditorDock);

	Ref<VFXSystem> system;
	ObjectID instance_id;
	// The emitter, block or output the dock last showed in the Inspector.
	ObjectID inspected_part;
	bool inspected_check_queued = false;
	// The preview should play (it started by itself, or Play or Restart was pressed, and no Stop
	// since).
	bool preview_wanted = false;
	// The scene's instance was just selected (or the dock just shown): it starts playing once it
	// has a system and the dock is visible.
	bool instance_autoplay_pending = false;

	VBoxContainer *main_vbox = nullptr;
	Label *empty_label = nullptr;
	HBoxContainer *toolbar = nullptr;
	Button *add_emitter_button = nullptr;
	Button *remove_emitter_button = nullptr;
	Button *duplicate_emitter_button = nullptr;
	Button *play_button = nullptr;
	Button *stop_button = nullptr;
	Button *restart_button = nullptr;
	Button *shader_button = nullptr;
	HSplitContainer *content = nullptr;
	HSplitContainer *graph_split = nullptr;
	VFXParameterPanel *parameter_panel = nullptr;
	VFXGraph *graph = nullptr;
	VFXPreview *preview = nullptr;
	Timer *restart_timer = nullptr;

	AcceptDialog *shader_dialog = nullptr;
	Label *shader_errors = nullptr;
	CodeEdit *shader_code = nullptr;

	VFXInstance3D *_get_instance() const;
	void _set_system(const Ref<VFXSystem> &p_system);
	void _update_visibility();
	void _update_toolbar();
	void _update_icons();
	void _update_preview_system();
	void _inspect_part(Object *p_part);
	// After an edit, a part shown in the Inspector that left the system (its emitter removed, an
	// add undone) gives way to the system (or the instance), so it is not edited detached.
	void _system_changed();
	void _check_inspected_part();

	// The instance the preview buttons drive: the edited one, else the dock's own; may be null.
	VFXInstance3D *_get_preview_target() const;
	void _stop_instance(VFXInstance3D *p_instance);
	void _shaders_changed();
	void _preview_finished();
	void _restart_timeout();

	void _add_emitter_pressed();
	void _remove_emitter_pressed();
	void _duplicate_emitter_pressed();
	void _shader_pressed();
	void _block_selected(const Ref<VFXBlock> &p_block);
	void _emitter_selected(int p_index);
	void _output_selected(int p_index);

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	// Starts editing the system; `p_instance` (may be null) is the node it belongs to. Both null
	// hides the content. A different instance than before stops the previous one.
	void edit(const Ref<VFXSystem> &p_system, VFXInstance3D *p_instance);
	Ref<VFXSystem> get_system() const;
	VFXInstance3D *get_instance() const;
	VFXGraph *get_graph() const;
	VFXParameterPanel *get_parameter_panel() const;
	// Whether the object is the edited system or one of its emitters, blocks or outputs.
	bool is_part_of_system(const Object *p_object) const;

	// Preview (the toolbar buttons). Stop clears the particles.
	void preview_play();
	void preview_stop();
	void preview_restart();
	bool is_preview_playing() const;
	// The instance the buttons drive (see above), or null.
	VFXInstance3D *get_preview_target() const;
	// The dock's own preview (shown only for a system open as a resource).
	VFXPreview *get_preview() const;
	// Stops the edited instance in the scene (before a save).
	void stop_scene_preview();

	// Binding a block property to a parameter, as the Inspector's "bind" menu does; one undo/redo
	// action each.
	void bind_block_property(const Ref<VFXBlock> &p_block, const StringName &p_property, const StringName &p_parameter);
	void unbind_block_property(const Ref<VFXBlock> &p_block, const StringName &p_property);

	// Opens the generated shader of the emitter (-1: the selected one), with its errors.
	void show_generated_shader(int p_emitter = -1);
	String get_generated_shader_text() const;
	String get_generated_shader_errors() const;
	bool is_generated_shader_visible() const;

	VFXEditor();
};

class VFXEditorPlugin : public EditorPlugin {
	GDCLASS(VFXEditorPlugin, EditorPlugin);

	VFXEditor *vfx_editor = nullptr;
	Ref<VFXBlockInspectorPlugin> inspector_plugin;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	virtual String get_plugin_name() const override { return "VFXSystem"; }
	virtual bool has_main_screen() const override { return false; }
	virtual void edit(Object *p_object) override;
	virtual bool handles(Object *p_object) const override;
	virtual void make_visible(bool p_visible) override;
	virtual bool can_auto_hide() const override;
	// Called before a scene or resource is saved: the previewed instance is stopped first.
	virtual void apply_changes() override;

	VFXEditor *get_vfx_editor() const;
};

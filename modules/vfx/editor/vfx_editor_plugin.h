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
#include "vfx_binding_inspector.h"

#include "core/templates/hash_set.h"
#include "editor/docks/editor_dock.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/gui/box_container.h"

class AcceptDialog;
class Button;
class CodeEdit;
class HSplitContainer;
class Label;
class Timer;
class VFXGraph;
class VFXParameterPanel;
class VFXPreview;

// The "VFX" bottom dock: a toolbar (Add, Remove and Duplicate Emitter; Play, Stop and Restart of
// the preview; Show Generated Shader), the parameter panel, the VFXGraph of the edited system,
// and the preview viewport when the system is open as a resource. It edits a VFXSystem resource,
// or the system of a VFXInstance3D, which it holds by ObjectID so a freed node never dangles,
// whose `system_changed` it follows (every change, not a poll) and which it stops editing as soon
// as the node leaves the scene tree: deleted, freed, or its scene tab switched away (selecting it
// again, or switching back, edits it again). Selecting a block, a context node, an operator or an output in the graph inspects that
// resource (Inspector only, so the edited object, and the dock, stay).
//
// Preview: the toolbar plays the edited VFXInstance3D in the scene, or else the dock's own
// preview. Either starts playing by itself: the dock's preview whenever the dock shows (unless the
// user stopped it for that system: then only Play or Restart start it again), the scene's
// instance when it is selected or the dock shows again. A recompile restarts it
// (debounced, so a dragged slider does not restart it every frame) and the dock's own preview
// starts over when it finishes. The scene's instance is stopped (particles cleared) when the
// dock hides, when another object is edited and before the scene is saved; nothing of it is
// ever saved.
class VFXEditor : public EditorDock {
	GDCLASS(VFXEditor, EditorDock);

	Ref<VFXSystem> system;
	ObjectID instance_id;
	// The emitter, block, operator or output the dock last showed in the Inspector.
	ObjectID inspected_part;
	bool inspected_check_queued = false;
	// The preview should play (it started by itself, or Play or Restart was pressed, and no Stop
	// since).
	bool preview_wanted = false;
	// The scene's instance was just selected (or the dock just shown): it starts playing once it
	// has a system and the dock is visible.
	bool instance_autoplay_pending = false;
	// The systems whose own preview the user stopped: it does not start by itself when the system
	// is edited again or the dock shows again, until Play or Restart.
	HashSet<ObjectID> stopped_previews;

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
	void _follow_instance(VFXInstance3D *p_instance);
	void _instance_system_changed();
	void _instance_exited();
	// Stops editing an instance that left the scene (deleted or freed).
	void _check_instance();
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
	void _remember_preview_stop(bool p_stopped);
	void _shaders_changed();
	void _preview_finished();
	void _restart_timeout();

	void _add_emitter_pressed();
	void _remove_emitter_pressed();
	void _duplicate_emitter_pressed();
	void _shader_pressed();
	void _block_selected(const Ref<VFXBlock> &p_block);
	void _operator_selected(const Ref<VFXOperator> &p_operator);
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
	// Whether the object is the edited system or one of its emitters, blocks, operators or outputs.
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
	// action each. Binding a linked property unlinks it in the same action.
	void bind_block_property(const Ref<VFXBlock> &p_block, const StringName &p_property, const StringName &p_parameter);
	void unbind_block_property(const Ref<VFXBlock> &p_block, const StringName &p_property);
	// The menu's "Unlink": VFXGraph::unlink_block_property() for a block of the edited system.
	void unlink_block_property(const Ref<VFXBlock> &p_block, const StringName &p_property);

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

	// An edit of a system dropped (or converted) overrides of an instance: its scene is marked
	// unsaved, as what the scene saves has changed.
	static void _overrides_pruned(VFXInstance3D *p_instance);
	static void _mark_scene_unsaved(ObjectID p_instance);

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

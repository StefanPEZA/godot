/**************************************************************************/
/*  sequence_editor_plugin.h                                              */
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

#include "../sequence_player.h"

#include "editor/docks/editor_dock.h"
#include "editor/plugins/editor_plugin.h"

class Button;
class CenterContainer;
class CheckBox;
class HBoxContainer;
class Label;
class LineEdit;
class MenuButton;
class SequenceTimeline;
class VBoxContainer;

// The "Sequencer" bottom dock: a toolbar with the transport, a track list on the left and the
// SequenceTimeline on the right. It edits the sequence of one SequencePlayer, which it holds by
// ObjectID so a freed node never dangles.
class SequenceEditor : public EditorDock {
	GDCLASS(SequenceEditor, EditorDock);

public:
	enum TrackType {
		TRACK_CAMERA_CUT,
		TRACK_ANIMATION,
		TRACK_AUDIO,
		TRACK_SUB_SEQUENCE,
		TRACK_EVENT,
		TRACK_TYPE_MAX,
	};

private:
	ObjectID player_id;
	Ref<Sequence> sequence;
	// One row per track in the track list. The rows are rebuilt only when the tracks (or their
	// order) change, and updated in place otherwise, so a name being typed is not lost.
	struct TrackRow {
		ObjectID track;
		HBoxContainer *row = nullptr;
		LineEdit *name_edit = nullptr;
		CheckBox *enabled_check = nullptr;
	};
	Vector<TrackRow> rows;
	bool refresh_queued = false;

	VBoxContainer *main_vbox = nullptr;
	Label *empty_label = nullptr;
	CenterContainer *create_container = nullptr;
	Button *create_sequence_button = nullptr;

	// Toolbar.
	HBoxContainer *toolbar = nullptr;
	Button *play_button = nullptr;
	Button *pause_button = nullptr;
	Button *stop_button = nullptr;
	Button *loop_button = nullptr;
	Label *time_label = nullptr;

	// Track list and timeline. Task 8 adds the cut preview panel to `content`.
	HBoxContainer *content = nullptr;
	VBoxContainer *track_column = nullptr;
	HBoxContainer *track_header = nullptr;
	MenuButton *add_track_button = nullptr;
	Control *track_list_clip = nullptr;
	VBoxContainer *track_rows = nullptr;
	Control *track_bottom_spacer = nullptr;
	SequenceTimeline *timeline = nullptr;

	SequencePlayer *_get_player() const;
	void _set_sequence(const Ref<Sequence> &p_sequence);
	void _update_visibility();

	void _sequence_changed();
	void _queue_refresh();
	void _refresh();
	void _rebuild_track_rows();
	void _update_track_rows();
	void _update_metrics();
	void _update_transport();
	void _update_icons();

	// Called when the dock stops showing a player. Task 8 ends the scrub preview here.
	void _end_preview(SequencePlayer *p_player);

	void _create_sequence_pressed();
	void _add_track_id_pressed(int p_id);
	void _play_pressed();
	void _pause_pressed();
	void _stop_pressed();
	void _loop_toggled(bool p_pressed);

	void _playhead_moved(double p_time);
	void _clip_selected(const Ref<SequenceClip> &p_clip);
	void _track_selected(const Ref<SequenceTrack> &p_track);
	void _inspect_track(int p_index);
	void _inspect_player();
	void _timeline_v_offset_changed(float p_offset);
	void _track_list_gui_input(const Ref<InputEvent> &p_event);
	void _track_list_resized();

	void _track_name_submitted(const String &p_text, int p_index, LineEdit *p_edit);
	void _track_name_focus_exited(int p_index, LineEdit *p_edit);
	void _track_enabled_toggled(bool p_pressed, int p_index);

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	static String get_track_type_name(TrackType p_type);
	static Ref<SequenceTrack> create_track(TrackType p_type);

	// Starts editing the player; null hides the content.
	void edit(SequencePlayer *p_player);
	SequencePlayer *get_player() const;
	SequenceTimeline *get_timeline() const;

	// Edit operations, each one undo/redo action. Also bound for scripted checks.
	void create_sequence();
	void add_track(int p_type);
	void remove_track(int p_index);
	void move_track(int p_from, int p_to);
	void rename_track(int p_index, const String &p_name);
	void set_track_enabled(int p_index, bool p_enabled);

	SequenceEditor();
};

class SequenceEditorPlugin : public EditorPlugin {
	GDCLASS(SequenceEditorPlugin, EditorPlugin);

	SequenceEditor *sequence_editor = nullptr;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	virtual String get_plugin_name() const override { return "SequencePlayer"; }
	virtual bool has_main_screen() const override { return false; }
	virtual void edit(Object *p_object) override;
	virtual bool handles(Object *p_object) const override;
	virtual void make_visible(bool p_visible) override;

	SequenceEditor *get_sequence_editor() const;
};

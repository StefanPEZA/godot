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
#include "scene/animation/animation_mixer.h" // AnimatedValuesBackup, held by Ref.

class Button;
class CenterContainer;
class CheckBox;
class HBoxContainer;
class Label;
class LineEdit;
class MenuButton;
class SequenceCutPreview;
class SequenceMixer;
class SequenceTimeline;
class VBoxContainer;
class VSeparator;

// The "Sequencer" bottom dock: a toolbar with the transport, a track list on the left, the
// SequenceTimeline in the middle and the cut preview on the right. It edits the sequence of
// one SequencePlayer, which it holds by ObjectID so a freed node never dangles.
//
// Preview: scrubbing and playback evaluate the player in the edited scene. The player never
// processes by itself in the editor; the dock seeks it when the playhead is dragged and
// advances it every frame while it plays. Before every such evaluation the dock binds the
// player and backs up each of its mixers that has no backup yet, so every animated value is
// recorded before its first write. Ending the preview (Stop, the dock hidden, another node
// edited, the scene saved, the player's sequence cleared) writes the backups back, then
// restore_scene_state() puts back the cameras, audio players and source mixers, and playback
// stops. Nothing goes through the undo history, so previewing never marks the scene as
// modified. While the preview is paused, an edit to the sequence poses the scene again.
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
	// "Add Track" menu id of "Add Keyframe Track" (the track types use their TrackType).
	static constexpr int MENU_ADD_KEYFRAME_TRACK = 100;

	// The values a mixer can write, recorded before it first wrote them.
	struct PreviewBackup {
		ObjectID mixer;
		Ref<AnimatedValuesBackup> backup;
	};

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

	// Preview state (see the class comment).
	bool previewing = false;
	bool repose_queued = false; // See _queue_repose_preview().
	LocalVector<PreviewBackup> preview_backups;
	LocalVector<ObjectID> preview_mixers; // Scratch for _prepare_preview(), reused.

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

	// Track list, timeline and cut preview.
	HBoxContainer *content = nullptr;
	VBoxContainer *track_column = nullptr;
	HBoxContainer *track_header = nullptr;
	MenuButton *add_track_button = nullptr;
	Control *track_list_clip = nullptr;
	VBoxContainer *track_rows = nullptr;
	Control *track_bottom_spacer = nullptr;
	SequenceTimeline *timeline = nullptr;
	VSeparator *cut_preview_separator = nullptr;
	SequenceCutPreview *cut_preview = nullptr;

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

	// Called before every evaluation the dock causes (seek, play, advance). Binds the player
	// first, so the mixers the evaluation applies are the ones backed up here: a mixer without a
	// backup gets one; a mixer whose cache will be rebuilt (e.g. a rebind re-mirrored its
	// animations) gets its backup written back and taken afresh, so tracks new to its cache are
	// recorded before their first write too; the backups of mixers the rebind dropped are
	// written back. All write-backs happen before any backup is taken. Returns false if the
	// player is gone (binding can run user code).
	bool _prepare_preview(SequencePlayer *p_player);
	// Writes a backup back, through its own mixer or, if that was freed, a temporary one.
	static void _restore_backup(const PreviewBackup &p_backup);
	// Ends the preview: writes every backup back, then restore_scene_state(), then stops the
	// player if it plays. `p_player` may be null (freed). Safe to call when not previewing.
	void _end_preview(SequencePlayer *p_player);
	// Poses the scene again after a save ended the preview (deferred from apply_changes()).
	void _repose(ObjectID p_player, double p_time);
	// Re-seeks a paused preview at the playhead once, deferred, after edits to the sequence
	// (coalesced: one seek per burst of `changed`).
	void _queue_repose_preview();
	void _repose_preview();
	void _update_cut_preview();

	void _create_sequence_pressed();
	void _add_track_id_pressed(int p_id);
	void _edit_keys_pressed(int p_index);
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
	// One action: an AnimationPlayer child of the player (named "Keys", made unique) whose
	// root node is the player's root node target, holding an Animation "keys" as long as the
	// sequence in its default library, plus an animation track driving it with one clip "keys"
	// spanning the sequence.
	void add_keyframe_track();
	// Assigns the selected clip's animation (if on the track, else the first clip's) to the
	// animation track's AnimationPlayer and edits that node, which opens the Animation dock.
	// Selecting it ends the preview.
	void edit_keys(int p_index);

	// Transport, as the toolbar buttons and dragging the playhead do. Also bound for scripted
	// checks.
	void preview_seek(double p_time);
	void preview_play();
	void preview_pause();
	void preview_stop();
	bool is_previewing() const;
	SequenceCutPreview *get_cut_preview() const;

	// Called before the scene is saved (EditorPlugin::apply_changes()): ends the preview so the
	// saved scene holds the original values, cameras and mixer states; a paused preview poses the
	// scene again once the save is done.
	void apply_changes();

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
	virtual void apply_changes() override;

	SequenceEditor *get_sequence_editor() const;
};

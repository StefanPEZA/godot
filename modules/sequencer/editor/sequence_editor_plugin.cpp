/**************************************************************************/
/*  sequence_editor_plugin.cpp                                            */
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

#include "sequence_editor_plugin.h"

#include "../sequence_mixer.h"
#include "sequence_cut_preview.h"
#include "sequence_timeline.h"

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/editor_interface.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/inspector/editor_inspector.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/themes/editor_scale.h"
#include "scene/animation/animation_player.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/center_container.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_rect.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/separator.h"
#include "scene/resources/animation_library.h"

// SequenceEditor

String SequenceEditor::get_track_type_name(TrackType p_type) {
	switch (p_type) {
		case TRACK_CAMERA_CUT:
			return TTR("Camera Cuts");
		case TRACK_ANIMATION:
			return TTR("Animation");
		case TRACK_AUDIO:
			return TTR("Audio");
		case TRACK_SUB_SEQUENCE:
			return TTR("Sub-Sequence");
		case TRACK_EVENT:
			return TTR("Events");
		default:
			return String();
	}
}

Ref<SequenceTrack> SequenceEditor::create_track(TrackType p_type) {
	Ref<SequenceTrack> track;
	switch (p_type) {
		case TRACK_CAMERA_CUT:
			track = memnew(SequenceCameraCutTrack);
			break;
		case TRACK_ANIMATION:
			track = memnew(SequenceAnimationTrack);
			break;
		case TRACK_AUDIO:
			track = memnew(SequenceAudioTrack);
			break;
		case TRACK_SUB_SEQUENCE:
			track = memnew(SequenceSubSequenceTrack);
			break;
		case TRACK_EVENT:
			track = memnew(SequenceEventTrack);
			break;
		default:
			break;
	}
	return track;
}

SequencePlayer *SequenceEditor::_get_player() const {
	return Object::cast_to<SequencePlayer>(ObjectDB::get_instance(player_id));
}

SequencePlayer *SequenceEditor::get_player() const {
	return _get_player();
}

SequenceTimeline *SequenceEditor::get_timeline() const {
	return timeline;
}

void SequenceEditor::edit(SequencePlayer *p_player) {
	const ObjectID new_id = p_player ? p_player->get_instance_id() : ObjectID();
	if (new_id == player_id) {
		return;
	}
	SequencePlayer *current = _get_player();
	if (current || previewing) {
		_end_preview(current); // `current` is null if it was freed; its backups are still written back.
	}
	player_id = new_id;
	_set_sequence(p_player ? p_player->get_sequence() : Ref<Sequence>());
	// Polls the player for changes made elsewhere (its `sequence` set in the Inspector, undo of
	// "Create Sequence", the transport time).
	set_process_internal(p_player != nullptr);
	_update_transport();
}

bool SequenceEditor::_prepare_preview(SequencePlayer *p_player) {
	const ObjectID id = p_player->get_instance_id();
	p_player->ensure_bound();
	if (!ObjectDB::get_instance(id)) {
		return false; // Freed by user code run by the rebind.
	}
	previewing = true;
	preview_mixers.clear();
	p_player->get_mixers(preview_mixers);

	// Write-backs first: a backup taken before them could record another mixer's preview value
	// (two sources animating one property, or a track moved from one source to another).
	// Mixers are looked up by ID each time: writing values runs setters, which run user code.
	for (uint32_t i = 0; i < preview_backups.size();) {
		const PreviewBackup entry = preview_backups[i];
		if (!preview_mixers.has(entry.mixer)) {
			// Dropped by the rebind (it is freed at the end of the frame).
			preview_backups.remove_at_unordered(i);
			_restore_backup(entry);
			continue;
		}
		SequenceMixer *mixer = ObjectDB::get_instance<SequenceMixer>(entry.mixer);
		if (mixer && entry.backup.is_valid() && mixer->is_cache_stale()) {
			preview_backups[i].backup.unref(); // Taken again below.
			mixer->restore_preview_backup(entry.backup);
		}
		i++;
	}

	for (const ObjectID &mixer_id : preview_mixers) {
		int index = -1;
		for (uint32_t i = 0; i < preview_backups.size(); i++) {
			if (preview_backups[i].mixer == mixer_id) {
				index = i;
				break;
			}
		}
		if (index >= 0 && preview_backups[index].backup.is_valid()) {
			continue;
		}
		SequenceMixer *mixer = ObjectDB::get_instance<SequenceMixer>(mixer_id);
		if (!mixer) {
			continue; // The evaluation rebinds and skips this frame (see _evaluate()).
		}
		const Ref<AnimatedValuesBackup> backup = mixer->make_preview_backup();
		if (index >= 0) {
			preview_backups[index].backup = backup;
		} else {
			PreviewBackup entry;
			entry.mixer = mixer_id;
			entry.backup = backup;
			preview_backups.push_back(entry);
		}
	}
	return true;
}

void SequenceEditor::_restore_backup(const PreviewBackup &p_backup) {
	if (p_backup.backup.is_null()) {
		return;
	}
	SequenceMixer *mixer = ObjectDB::get_instance<SequenceMixer>(p_backup.mixer);
	if (mixer) {
		mixer->restore_preview_backup(p_backup.backup);
		return;
	}
	// The backup holds object IDs only, so any SequenceMixer can write it back.
	SequenceMixer *temporary = memnew(SequenceMixer);
	temporary->restore_preview_backup(p_backup.backup);
	memdelete(temporary);
}

void SequenceEditor::_end_preview(SequencePlayer *p_player) {
	// Taken out first: restoring can run user code (setters, camera notifications) that may
	// start a new preview.
	LocalVector<PreviewBackup> backups = std::move(preview_backups);
	previewing = false;
	for (const PreviewBackup &entry : backups) {
		_restore_backup(entry);
	}
	if (p_player) {
		const ObjectID id = p_player->get_instance_id();
		p_player->restore_scene_state();
		// play() suspended the source mixers and audio may still run: stop() ends both.
		if (ObjectDB::get_instance(id) && p_player->is_playing()) {
			p_player->stop();
		}
	}
	_update_cut_preview();
}

void SequenceEditor::_repose(ObjectID p_player, double p_time) {
	SequencePlayer *player = _get_player();
	if (!player || player->get_instance_id() != p_player || previewing || sequence.is_null() || !is_visible_in_tree()) {
		return; // Another player, a new preview, or the dock is closed: nothing to pose.
	}
	preview_seek(p_time);
}

void SequenceEditor::_update_cut_preview() {
	SequencePlayer *player = _get_player();
	cut_preview->update_preview(previewing && player ? player->get_cut_camera() : nullptr);
	cut_preview_separator->set_visible(cut_preview->is_visible());
}

void SequenceEditor::apply_changes() {
	SequencePlayer *player = _get_player();
	if (!previewing && !(player && player->is_playing())) {
		return;
	}
	const bool repose = previewing && player && !player->is_playing() && is_visible_in_tree();
	const ObjectID id = player ? player->get_instance_id() : ObjectID();
	const double time = player ? player->get_current_time() : 0.0;
	_end_preview(player);
	if (repose) {
		// After the save, as the Animation editor restores its pose after saving.
		callable_mp(this, &SequenceEditor::_repose).call_deferred(id, time);
	}
}

bool SequenceEditor::is_previewing() const {
	return previewing;
}

SequenceCutPreview *SequenceEditor::get_cut_preview() const {
	return cut_preview;
}

void SequenceEditor::_set_sequence(const Ref<Sequence> &p_sequence) {
	if (sequence != p_sequence) {
		const Callable on_changed = callable_mp(this, &SequenceEditor::_sequence_changed);
		if (sequence.is_valid()) {
			sequence->disconnect_changed(on_changed);
		}
		sequence = p_sequence;
		if (sequence.is_valid()) {
			sequence->connect_changed(on_changed);
		}
		timeline->set_sequence(sequence);
		_rebuild_track_rows();
	}
	_update_visibility();
}

void SequenceEditor::_update_visibility() {
	const bool has_player = _get_player() != nullptr;
	const bool has_sequence = has_player && sequence.is_valid();
	empty_label->set_visible(!has_player);
	create_container->set_visible(has_player && !has_sequence);
	toolbar->set_visible(has_sequence);
	content->set_visible(has_sequence);
}

void SequenceEditor::_sequence_changed() {
	_queue_refresh();
	// A paused preview shows the sequence at the playhead: pose the scene again after an edit
	// (timeline, Inspector, undo). Playback evaluates every frame anyway.
	const SequencePlayer *player = _get_player();
	if (previewing && player && !player->is_playing()) {
		_queue_repose_preview();
	}
}

void SequenceEditor::_queue_repose_preview() {
	if (repose_queued) {
		return;
	}
	repose_queued = true;
	// Deferred and coalesced: edits arrive in bursts (e.g. while dragging a clip), and `changed`
	// is emitted while an undo/redo action is applied.
	callable_mp(this, &SequenceEditor::_repose_preview).call_deferred();
}

void SequenceEditor::_repose_preview() {
	repose_queued = false;
	const SequencePlayer *player = _get_player();
	if (!player || !previewing || player->is_playing() || sequence.is_null() || !is_visible_in_tree()) {
		return; // The preview ended, resumed playing or moved to another player meanwhile.
	}
	preview_seek(player->get_current_time());
}

void SequenceEditor::_queue_refresh() {
	if (refresh_queued) {
		return;
	}
	refresh_queued = true;
	// Deferred: `changed` is emitted while an undo/redo action is applied, possibly by a button
	// of the very row that a rebuild would free.
	callable_mp(this, &SequenceEditor::_refresh).call_deferred();
}

void SequenceEditor::_refresh() {
	refresh_queued = false;
	if (sequence.is_null()) {
		return;
	}
	bool same_tracks = rows.size() == sequence->get_track_count();
	for (int i = 0; same_tracks && i < rows.size(); i++) {
		same_tracks = rows[i].track == sequence->get_track(i)->get_instance_id();
	}
	if (same_tracks) {
		_update_track_rows();
	} else {
		_rebuild_track_rows();
	}
}

void SequenceEditor::_rebuild_track_rows() {
	// Clear the rows first, so the focus_exited of a name being edited is ignored.
	rows.clear();
	for (int i = track_rows->get_child_count() - 1; i >= 0; i--) {
		Node *child = track_rows->get_child(i);
		track_rows->remove_child(child);
		memdelete(child);
	}

	const int count = sequence.is_valid() ? sequence->get_track_count() : 0;
	for (int i = 0; i < count; i++) {
		const Ref<SequenceTrack> track = sequence->get_track(i);
		TrackRow track_row;
		track_row.track = track->get_instance_id();

		HBoxContainer *row = memnew(HBoxContainer);
		row->add_theme_constant_override("separation", 2 * EDSCALE);
		track_row.row = row;

		ColorRect *color_strip = memnew(ColorRect);
		color_strip->set_color(SequenceTimeline::get_track_color(track.ptr()));
		color_strip->set_custom_minimum_size(Size2(3 * EDSCALE, 0));
		row->add_child(color_strip);

		Button *inspect_button = memnew(Button);
		inspect_button->set_flat(true);
		inspect_button->set_button_icon(get_editor_theme_icon(SequenceTimeline::get_track_icon(track.ptr())));
		inspect_button->set_tooltip_text(vformat(TTR("%s track. Click to edit its properties in the Inspector."), track->get_class()));
		inspect_button->set_accessibility_name(TTRC("Inspect Track"));
		inspect_button->connect(SceneStringName(pressed), callable_mp(this, &SequenceEditor::_inspect_track).bind(i));
		row->add_child(inspect_button);

		LineEdit *name_edit = memnew(LineEdit);
		name_edit->set_flat(true);
		name_edit->set_h_size_flags(SIZE_EXPAND_FILL);
		name_edit->set_text(track->get_track_name());
		name_edit->set_placeholder(TTR("Track Name"));
		name_edit->set_select_all_on_focus(true);
		name_edit->set_accessibility_name(TTRC("Track Name"));
		name_edit->connect(SceneStringName(text_submitted), callable_mp(this, &SequenceEditor::_track_name_submitted).bind(i, name_edit));
		name_edit->connect(SceneStringName(focus_exited), callable_mp(this, &SequenceEditor::_track_name_focus_exited).bind(i, name_edit));
		row->add_child(name_edit);
		track_row.name_edit = name_edit;

		if (Object::cast_to<SequenceAnimationTrack>(track.ptr())) {
			Button *edit_keys_button = memnew(Button);
			edit_keys_button->set_flat(true);
			edit_keys_button->set_button_icon(get_editor_theme_icon(SNAME("EditKey")));
			edit_keys_button->set_tooltip_text(TTR("Edit Keys: select this track's AnimationPlayer in the Animation dock, on the selected clip's animation (or the first clip's).\nThis ends the preview."));
			edit_keys_button->set_accessibility_name(TTRC("Edit Keys"));
			edit_keys_button->connect(SceneStringName(pressed), callable_mp(this, &SequenceEditor::_edit_keys_pressed).bind(i));
			row->add_child(edit_keys_button);
		}

		CheckBox *enabled_check = memnew(CheckBox);
		enabled_check->set_pressed_no_signal(track->is_enabled());
		enabled_check->set_tooltip_text(TTR("Enable or disable this track."));
		enabled_check->set_accessibility_name(TTRC("Track Enabled"));
		enabled_check->connect(SceneStringName(toggled), callable_mp(this, &SequenceEditor::_track_enabled_toggled).bind(i));
		row->add_child(enabled_check);
		track_row.enabled_check = enabled_check;

		Button *up_button = memnew(Button);
		up_button->set_flat(true);
		up_button->set_button_icon(get_editor_theme_icon(SNAME("MoveUp")));
		up_button->set_tooltip_text(TTR("Move Track Up"));
		up_button->set_disabled(i == 0);
		up_button->connect(SceneStringName(pressed), callable_mp(this, &SequenceEditor::move_track).bind(i, i - 1));
		row->add_child(up_button);

		Button *down_button = memnew(Button);
		down_button->set_flat(true);
		down_button->set_button_icon(get_editor_theme_icon(SNAME("MoveDown")));
		down_button->set_tooltip_text(TTR("Move Track Down"));
		down_button->set_disabled(i == count - 1);
		down_button->connect(SceneStringName(pressed), callable_mp(this, &SequenceEditor::move_track).bind(i, i + 1));
		row->add_child(down_button);

		Button *remove_button = memnew(Button);
		remove_button->set_flat(true);
		remove_button->set_button_icon(get_editor_theme_icon(SNAME("Remove")));
		remove_button->set_tooltip_text(TTR("Remove Track"));
		remove_button->connect(SceneStringName(pressed), callable_mp(this, &SequenceEditor::remove_track).bind(i));
		row->add_child(remove_button);

		track_rows->add_child(row);
		rows.push_back(track_row);
	}
	_update_metrics();
}

void SequenceEditor::_update_track_rows() {
	for (int i = 0; i < rows.size(); i++) {
		const Ref<SequenceTrack> track = sequence->get_track(i);
		if (!rows[i].name_edit->has_focus()) {
			rows[i].name_edit->set_text(track->get_track_name());
		}
		rows[i].enabled_check->set_pressed_no_signal(track->is_enabled());
	}
}

void SequenceEditor::_update_metrics() {
	// The ruler is as tall as the track list header and each lane as tall as a row, so the rows
	// line up with their lanes.
	track_header->set_custom_minimum_size(Size2());
	const float ruler_height = MAX(track_header->get_combined_minimum_size().height, 24 * EDSCALE);
	track_header->set_custom_minimum_size(Size2(0, ruler_height));
	timeline->set_ruler_height(ruler_height);

	float lane_height = 28 * EDSCALE;
	for (const TrackRow &track_row : rows) {
		track_row.row->set_custom_minimum_size(Size2());
		lane_height = MAX(lane_height, track_row.row->get_combined_minimum_size().height);
	}
	for (const TrackRow &track_row : rows) {
		track_row.row->set_custom_minimum_size(Size2(0, lane_height));
	}
	timeline->set_lane_height(lane_height);
	track_bottom_spacer->set_custom_minimum_size(Size2(0, timeline->get_bottom_margin()));
	_track_list_resized();
}

void SequenceEditor::_update_transport() {
	SequencePlayer *player = _get_player();
	if (!player || sequence.is_null()) {
		return;
	}
	const double time = player->get_current_time();
	if (!timeline->is_dragging_playhead()) {
		timeline->set_playhead(time);
	}
	const int64_t frame = int64_t(Math::floor(time * sequence->get_frame_rate() + 1e-6));
	time_label->set_text(vformat(TTR("%.3f s  |  frame %d"), time, frame));

	const bool playing = player->is_playing();
	play_button->set_disabled(playing);
	pause_button->set_disabled(!playing);
	loop_button->set_pressed_no_signal(player->get_loop());
}

void SequenceEditor::_update_icons() {
	play_button->set_button_icon(get_editor_theme_icon(SNAME("Play")));
	pause_button->set_button_icon(get_editor_theme_icon(SNAME("Pause")));
	stop_button->set_button_icon(get_editor_theme_icon(SNAME("Stop")));
	loop_button->set_button_icon(get_editor_theme_icon(SNAME("Loop")));
	add_track_button->set_button_icon(get_editor_theme_icon(SNAME("Add")));
	PopupMenu *popup = add_track_button->get_popup();
	for (int i = 0; i < TRACK_TYPE_MAX; i++) {
		const Ref<SequenceTrack> track = create_track(TrackType(i));
		popup->set_item_icon(popup->get_item_index(i), get_editor_theme_icon(SequenceTimeline::get_track_icon(track.ptr())));
	}
	popup->set_item_icon(popup->get_item_index(MENU_ADD_KEYFRAME_TRACK), get_editor_theme_icon(SNAME("KeyValue")));
}

// Edit operations.

void SequenceEditor::create_sequence() {
	SequencePlayer *player = _get_player();
	ERR_FAIL_NULL(player);
	if (player->get_sequence().is_valid()) {
		return;
	}
	Ref<Sequence> new_sequence;
	new_sequence.instantiate();

	EditorUndoRedoManager *undo_redo = sequencer_begin_action(TTR("Create Sequence"), player);
	undo_redo->add_do_property(player, "sequence", new_sequence);
	undo_redo->add_undo_property(player, "sequence", Ref<Sequence>());
	undo_redo->commit_action();

	_set_sequence(player->get_sequence());
}

void SequenceEditor::add_track(int p_type) {
	ERR_FAIL_COND(sequence.is_null());
	ERR_FAIL_INDEX(p_type, TRACK_TYPE_MAX);
	const Ref<SequenceTrack> track = create_track(TrackType(p_type));
	track->set_track_name(get_track_type_name(TrackType(p_type)));
	const int index = sequence->get_track_count();

	EditorUndoRedoManager *undo_redo = sequencer_begin_action(TTR("Add Sequence Track"), sequence.ptr());
	undo_redo->add_do_method(sequence.ptr(), "add_track", track, index);
	undo_redo->add_undo_method(sequence.ptr(), "remove_track", index);
	undo_redo->commit_action();
}

void SequenceEditor::remove_track(int p_index) {
	ERR_FAIL_COND(sequence.is_null());
	ERR_FAIL_INDEX(p_index, sequence->get_track_count());
	const Ref<SequenceTrack> track = sequence->get_track(p_index);

	EditorUndoRedoManager *undo_redo = sequencer_begin_action(TTR("Remove Sequence Track"), sequence.ptr());
	undo_redo->add_do_method(sequence.ptr(), "remove_track", p_index);
	undo_redo->add_undo_method(sequence.ptr(), "add_track", track, p_index);
	undo_redo->commit_action();
}

void SequenceEditor::move_track(int p_from, int p_to) {
	ERR_FAIL_COND(sequence.is_null());
	ERR_FAIL_INDEX(p_from, sequence->get_track_count());
	ERR_FAIL_INDEX(p_to, sequence->get_track_count());
	if (p_from == p_to) {
		return;
	}
	EditorUndoRedoManager *undo_redo = sequencer_begin_action(TTR("Move Sequence Track"), sequence.ptr());
	undo_redo->add_do_method(sequence.ptr(), "move_track", p_from, p_to);
	undo_redo->add_undo_method(sequence.ptr(), "move_track", p_to, p_from);
	undo_redo->commit_action();
}

void SequenceEditor::rename_track(int p_index, const String &p_name) {
	ERR_FAIL_COND(sequence.is_null());
	ERR_FAIL_INDEX(p_index, sequence->get_track_count());
	const Ref<SequenceTrack> track = sequence->get_track(p_index);
	if (track->get_track_name() == p_name) {
		return;
	}
	EditorUndoRedoManager *undo_redo = sequencer_begin_action(TTR("Rename Sequence Track"), sequence.ptr());
	undo_redo->add_do_property(track.ptr(), "track_name", p_name);
	undo_redo->add_undo_property(track.ptr(), "track_name", track->get_track_name());
	undo_redo->commit_action();
}

void SequenceEditor::set_track_enabled(int p_index, bool p_enabled) {
	ERR_FAIL_COND(sequence.is_null());
	ERR_FAIL_INDEX(p_index, sequence->get_track_count());
	const Ref<SequenceTrack> track = sequence->get_track(p_index);
	if (track->is_enabled() == p_enabled) {
		return;
	}
	EditorUndoRedoManager *undo_redo = sequencer_begin_action(p_enabled ? TTR("Enable Sequence Track") : TTR("Disable Sequence Track"), sequence.ptr());
	undo_redo->add_do_property(track.ptr(), "enabled", p_enabled);
	undo_redo->add_undo_property(track.ptr(), "enabled", !p_enabled);
	undo_redo->commit_action();
}

void SequenceEditor::add_keyframe_track() {
	SequencePlayer *player = _get_player();
	ERR_FAIL_NULL(player);
	ERR_FAIL_COND(sequence.is_null());
	Node *scene_root = EditorInterface::get_singleton()->get_edited_scene_root();
	ERR_FAIL_COND_MSG(!scene_root || (player != scene_root && !scene_root->is_ancestor_of(player)), "The SequencePlayer is not part of the edited scene.");
	Node *root = player->get_node_or_null(player->get_root_node());
	ERR_FAIL_NULL_MSG(root, vformat("Cannot add a keyframe track: the SequencePlayer's root_node \"%s\" does not resolve.", player->get_root_node()));

	AnimationPlayer *keys = memnew(AnimationPlayer);
	const String name = player->prevalidate_child_name(keys, SNAME("Keys"));
	keys->set_name(name);
	// Its root node is the player's root node target, against which the sequence's paths resolve
	// too, so a key track's path reads like a sequence path. Seen from the new node (a child of
	// the player), that target is one level further up.
	keys->set_root_node(root == player ? NodePath("..") : NodePath("../" + String(player->get_path_to(root))));

	const StringName animation_name = SNAME("keys");
	Ref<Animation> animation;
	animation.instantiate();
	animation->set_length(sequence->get_length());
	animation->set_step(1.0 / sequence->get_frame_rate()); // Keys snap to the sequence's frames.
	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation(animation_name, animation);
	keys->add_animation_library(StringName(), library);

	// Sequence paths are relative to the player's root node target.
	const NodePath mixer_path = root == player ? NodePath(name) : NodePath(String(root->get_path_to(player)).path_join(name));
	Ref<SequenceAnimationTrack> track = memnew(SequenceAnimationTrack);
	track->set_track_name(name);
	track->set_mixer(mixer_path);
	Ref<SequenceAnimationClip> clip = memnew(SequenceAnimationClip);
	clip->set_animation(animation_name);
	clip->set_start(0.0);
	clip->set_duration(sequence->get_length());
	track->add_clip(clip);
	const int index = sequence->get_track_count();

	// The node operations follow the editor's "Create Node" action.
	EditorUndoRedoManager *undo_redo = sequencer_begin_action(TTR("Add Keyframe Track"), player);
	undo_redo->add_do_method(player, "add_child", keys, true);
	undo_redo->add_do_method(keys, "set_owner", scene_root);
	undo_redo->add_do_reference(keys);
	undo_redo->add_do_method(sequence.ptr(), "add_track", track, index);
	undo_redo->add_undo_method(sequence.ptr(), "remove_track", index);
	undo_redo->add_undo_method(player, "remove_child", keys);
	undo_redo->commit_action();
}

void SequenceEditor::edit_keys(int p_index) {
	SequencePlayer *player = _get_player();
	ERR_FAIL_NULL(player);
	ERR_FAIL_COND(sequence.is_null());
	ERR_FAIL_INDEX(p_index, sequence->get_track_count());
	const Ref<SequenceAnimationTrack> track = sequence->get_track(p_index);
	ERR_FAIL_COND_MSG(track.is_null(), "Only an animation track has keys to edit.");
	Node *root = player->get_node_or_null(player->get_root_node());
	AnimationPlayer *animation_player = root ? Object::cast_to<AnimationPlayer>(root->get_node_or_null(track->get_mixer())) : nullptr;
	ERR_FAIL_NULL_MSG(animation_player, vformat("Cannot edit keys: the track's mixer path \"%s\" does not lead to an AnimationPlayer.", track->get_mixer()));

	// The selected clip's animation if the clip is on this track, else the first clip's.
	Ref<SequenceAnimationClip> clip;
	const Ref<SequenceClip> selected = timeline->get_selected_clip();
	for (int i = 0; i < track->get_clip_count(); i++) {
		if (track->get_clip(i) == selected) {
			clip = selected;
			break;
		}
	}
	if (clip.is_null() && track->get_clip_count() > 0) {
		clip = track->get_clip(0);
	}
	if (clip.is_valid() && animation_player->has_animation(clip->get_animation())) {
		animation_player->set_assigned_animation(clip->get_animation());
	}
	// Deselects the SequencePlayer, which ends the preview.
	EditorInterface::get_singleton()->edit_node(animation_player);
}

// UI callbacks.

void SequenceEditor::_create_sequence_pressed() {
	create_sequence();
}

void SequenceEditor::_add_track_id_pressed(int p_id) {
	if (p_id == MENU_ADD_KEYFRAME_TRACK) {
		add_keyframe_track();
	} else {
		add_track(p_id);
	}
}

void SequenceEditor::_edit_keys_pressed(int p_index) {
	// Deferred: editing another node makes the dock let go of the player, which rebuilds the
	// track rows, including the button that is emitting this.
	callable_mp(this, &SequenceEditor::edit_keys).call_deferred(p_index);
}

void SequenceEditor::_play_pressed() {
	preview_play();
}

void SequenceEditor::_pause_pressed() {
	preview_pause();
}

void SequenceEditor::_stop_pressed() {
	preview_stop();
}

void SequenceEditor::preview_seek(double p_time) {
	SequencePlayer *player = _get_player();
	ERR_FAIL_NULL(player);
	// Only a seek: audio starts during playback only, and events never fire in the editor.
	if (_prepare_preview(player)) {
		player->seek(p_time);
	}
	_update_cut_preview();
	_update_transport();
}

void SequenceEditor::preview_play() {
	SequencePlayer *player = _get_player();
	ERR_FAIL_NULL(player);
	// play() evaluates when it starts at 0; the internal process advances it from then on.
	if (_prepare_preview(player)) {
		player->play();
	}
	_update_cut_preview();
	_update_transport();
}

void SequenceEditor::preview_pause() {
	SequencePlayer *player = _get_player();
	ERR_FAIL_NULL(player);
	player->pause(); // Holds the frame: the scene stays posed until the preview ends.
	_update_transport();
}

void SequenceEditor::preview_stop() {
	SequencePlayer *player = _get_player();
	ERR_FAIL_NULL(player);
	_end_preview(player);
	if (player == _get_player()) {
		player->stop(); // Rewinds even when paused.
	}
	_update_transport();
}

void SequenceEditor::_loop_toggled(bool p_pressed) {
	SequencePlayer *player = _get_player();
	ERR_FAIL_NULL(player);
	if (player->get_loop() == p_pressed) {
		return;
	}
	EditorUndoRedoManager *undo_redo = sequencer_begin_action(TTR("Toggle Sequence Loop"), player);
	undo_redo->add_do_property(player, "loop", p_pressed);
	undo_redo->add_undo_property(player, "loop", !p_pressed);
	undo_redo->commit_action();
}

void SequenceEditor::_playhead_moved(double p_time) {
	preview_seek(p_time);
}

void SequenceEditor::_clip_selected(const Ref<SequenceClip> &p_clip) {
	if (p_clip.is_valid()) {
		// Inspector only: the SequencePlayer stays the edited node, so the dock stays open.
		EditorInterface::get_singleton()->inspect_object(p_clip.ptr(), String(), true);
	} else {
		_inspect_player();
	}
}

void SequenceEditor::_track_selected(const Ref<SequenceTrack> &p_track) {
	if (p_track.is_valid()) {
		EditorInterface::get_singleton()->inspect_object(p_track.ptr(), String(), true);
	} else {
		_inspect_player();
	}
}

void SequenceEditor::_inspect_track(int p_index) {
	ERR_FAIL_COND(sequence.is_null());
	ERR_FAIL_INDEX(p_index, sequence->get_track_count());
	EditorInterface::get_singleton()->inspect_object(sequence->get_track(p_index).ptr(), String(), true);
}

void SequenceEditor::_inspect_player() {
	// Only take the Inspector back if it shows a part of the sequence (e.g. a deleted clip).
	const Object *edited = EditorInterface::get_singleton()->get_inspector()->get_edited_object();
	if (!Object::cast_to<SequenceClip>(edited) && !Object::cast_to<SequenceTrack>(edited)) {
		return;
	}
	if (SequencePlayer *player = _get_player()) {
		EditorInterface::get_singleton()->inspect_object(player, String(), true);
	}
}

void SequenceEditor::_timeline_v_offset_changed(float p_offset) {
	track_rows->set_position(Point2(0, -p_offset));
}

void SequenceEditor::_track_list_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid() && mb->is_pressed() && (mb->get_button_index() == MouseButton::WHEEL_UP || mb->get_button_index() == MouseButton::WHEEL_DOWN)) {
		const float factor = mb->get_factor() > 0 ? mb->get_factor() : 1.0f;
		const float direction = mb->get_button_index() == MouseButton::WHEEL_UP ? -1.0f : 1.0f;
		timeline->scroll_vertically(direction * factor * timeline->get_lane_height() * 0.5f);
		track_list_clip->accept_event();
	}
}

void SequenceEditor::_track_list_resized() {
	track_rows->set_position(Point2(0, -timeline->get_v_offset()));
	track_rows->set_size(Size2(track_list_clip->get_size().width, track_rows->get_combined_minimum_size().height));
}

void SequenceEditor::_track_name_submitted(const String &p_text, int p_index, LineEdit *p_edit) {
	if (p_index < rows.size() && rows[p_index].name_edit == p_edit) {
		rename_track(p_index, p_text);
	}
	p_edit->release_focus();
}

void SequenceEditor::_track_name_focus_exited(int p_index, LineEdit *p_edit) {
	if (p_index < rows.size() && rows[p_index].name_edit == p_edit) {
		rename_track(p_index, p_edit->get_text());
	}
}

void SequenceEditor::_track_enabled_toggled(bool p_pressed, int p_index) {
	set_track_enabled(p_index, p_pressed);
}

void SequenceEditor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			_update_icons();
			if (sequence.is_valid()) {
				_rebuild_track_rows(); // Row icons and sizes.
			} else {
				_update_metrics();
			}
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			SequencePlayer *player = _get_player();
			if (!player) {
				edit(nullptr); // The node was freed.
				return;
			}
			if (player->get_sequence() != sequence) {
				if (player->get_sequence().is_null() && previewing) {
					// The sequence was cleared (undo of "Create Sequence", the Inspector): there is
					// nothing left to preview, so the scene gets its values back.
					const ObjectID id = player->get_instance_id();
					_end_preview(player);
					player = ObjectDB::get_instance<SequencePlayer>(id);
					if (!player) {
						edit(nullptr); // Freed by user code.
						return;
					}
				}
				_set_sequence(player->get_sequence());
			}
			if (player->is_playing() && sequence.is_valid()) {
				// The player never processes by itself in the editor: playback is driven here.
				const ObjectID id = player->get_instance_id();
				if (_prepare_preview(player)) {
					player->advance(get_process_delta_time());
				}
				player = ObjectDB::get_instance<SequencePlayer>(id);
				if (!player) {
					edit(nullptr); // Freed by user code.
					return;
				}
				if (!player->is_playing() && player->get_current_time() >= sequence->get_length() && _prepare_preview(player)) {
					// Playback ended this frame, which gave back the cut camera, audio and source
					// mixers. Hold the last frame with its cut, as a paused preview does.
					player->seek(player->get_current_time());
				}
			}
			_update_cut_preview();
			_update_transport();
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			// The dock was closed (or another bottom panel shown): the preview ends with it.
			if (!is_visible_in_tree() && (previewing || (_get_player() && _get_player()->is_playing()))) {
				_end_preview(_get_player());
				_update_transport();
			}
		} break;
	}
}

void SequenceEditor::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_player"), &SequenceEditor::get_player);
	ClassDB::bind_method(D_METHOD("get_timeline"), &SequenceEditor::get_timeline);
	ClassDB::bind_method(D_METHOD("create_sequence"), &SequenceEditor::create_sequence);
	ClassDB::bind_method(D_METHOD("add_track", "type"), &SequenceEditor::add_track);
	ClassDB::bind_method(D_METHOD("remove_track", "index"), &SequenceEditor::remove_track);
	ClassDB::bind_method(D_METHOD("move_track", "from", "to"), &SequenceEditor::move_track);
	ClassDB::bind_method(D_METHOD("rename_track", "index", "name"), &SequenceEditor::rename_track);
	ClassDB::bind_method(D_METHOD("set_track_enabled", "index", "enabled"), &SequenceEditor::set_track_enabled);
	ClassDB::bind_method(D_METHOD("add_keyframe_track"), &SequenceEditor::add_keyframe_track);
	ClassDB::bind_method(D_METHOD("edit_keys", "index"), &SequenceEditor::edit_keys);
	ClassDB::bind_method(D_METHOD("preview_seek", "time"), &SequenceEditor::preview_seek);
	ClassDB::bind_method(D_METHOD("preview_play"), &SequenceEditor::preview_play);
	ClassDB::bind_method(D_METHOD("preview_pause"), &SequenceEditor::preview_pause);
	ClassDB::bind_method(D_METHOD("preview_stop"), &SequenceEditor::preview_stop);
	ClassDB::bind_method(D_METHOD("is_previewing"), &SequenceEditor::is_previewing);
	ClassDB::bind_method(D_METHOD("get_cut_preview"), &SequenceEditor::get_cut_preview);
}

SequenceEditor::SequenceEditor() {
	set_name(TTRC("Sequencer"));
	set_icon_name("SequencePlayer");
	set_dock_shortcut(ED_SHORTCUT_AND_COMMAND("bottom_panels/toggle_sequencer_bottom_panel", TTRC("Toggle Sequencer Dock")));
	set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
	set_available_layouts(EditorDock::DOCK_LAYOUT_HORIZONTAL | EditorDock::DOCK_LAYOUT_FLOATING);
	set_global(false);
	set_transient(true);
	set_custom_minimum_size(Size2(0, 200 * EDSCALE));

	main_vbox = memnew(VBoxContainer);
	add_child(main_vbox);

	empty_label = memnew(Label);
	empty_label->set_text(TTRC("Select a SequencePlayer node to edit its sequence."));
	empty_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	empty_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	empty_label->set_v_size_flags(SIZE_EXPAND_FILL);
	main_vbox->add_child(empty_label);

	create_container = memnew(CenterContainer);
	create_container->set_v_size_flags(SIZE_EXPAND_FILL);
	main_vbox->add_child(create_container);
	create_sequence_button = memnew(Button);
	create_sequence_button->set_text(TTRC("Create Sequence"));
	create_sequence_button->connect(SceneStringName(pressed), callable_mp(this, &SequenceEditor::_create_sequence_pressed));
	create_container->add_child(create_sequence_button);

	// Toolbar: transport and time.
	toolbar = memnew(HBoxContainer);
	main_vbox->add_child(toolbar);

	play_button = memnew(Button);
	play_button->set_theme_type_variation(SNAME("FlatButton"));
	play_button->set_tooltip_text(TTRC("Play"));
	play_button->set_accessibility_name(TTRC("Play"));
	play_button->connect(SceneStringName(pressed), callable_mp(this, &SequenceEditor::_play_pressed));
	toolbar->add_child(play_button);

	pause_button = memnew(Button);
	pause_button->set_theme_type_variation(SNAME("FlatButton"));
	pause_button->set_tooltip_text(TTRC("Pause"));
	pause_button->set_accessibility_name(TTRC("Pause"));
	pause_button->connect(SceneStringName(pressed), callable_mp(this, &SequenceEditor::_pause_pressed));
	toolbar->add_child(pause_button);

	stop_button = memnew(Button);
	stop_button->set_theme_type_variation(SNAME("FlatButton"));
	stop_button->set_tooltip_text(TTRC("Stop"));
	stop_button->set_accessibility_name(TTRC("Stop"));
	stop_button->connect(SceneStringName(pressed), callable_mp(this, &SequenceEditor::_stop_pressed));
	toolbar->add_child(stop_button);

	loop_button = memnew(Button);
	loop_button->set_theme_type_variation(SNAME("FlatButton"));
	loop_button->set_toggle_mode(true);
	loop_button->set_tooltip_text(TTRC("Loop"));
	loop_button->set_accessibility_name(TTRC("Loop"));
	loop_button->connect(SceneStringName(toggled), callable_mp(this, &SequenceEditor::_loop_toggled));
	toolbar->add_child(loop_button);

	toolbar->add_child(memnew(VSeparator));

	time_label = memnew(Label);
	time_label->set_custom_minimum_size(Size2(180 * EDSCALE, 0));
	toolbar->add_child(time_label);

	// Track list (left) and timeline (right).
	content = memnew(HBoxContainer);
	content->set_v_size_flags(SIZE_EXPAND_FILL);
	content->add_theme_constant_override("separation", 0);
	main_vbox->add_child(content);

	track_column = memnew(VBoxContainer);
	track_column->set_custom_minimum_size(Size2(280 * EDSCALE, 0));
	track_column->add_theme_constant_override("separation", 0);
	content->add_child(track_column);

	track_header = memnew(HBoxContainer);
	track_column->add_child(track_header);
	add_track_button = memnew(MenuButton);
	add_track_button->set_text(TTRC("Add Track"));
	add_track_button->set_flat(false);
	add_track_button->set_accessibility_name(TTRC("Add Track"));
	PopupMenu *add_track_popup = add_track_button->get_popup();
	for (int i = 0; i < TRACK_TYPE_MAX; i++) {
		add_track_popup->add_item(get_track_type_name(TrackType(i)), i);
	}
	add_track_popup->add_separator();
	add_track_popup->add_item(TTRC("Add Keyframe Track"), MENU_ADD_KEYFRAME_TRACK);
	add_track_popup->set_item_tooltip(-1, TTRC("Adds an AnimationPlayer child \"Keys\" with an animation as long as the sequence, and a track playing it.\nUse \"Edit Keys\" on the track to add keys in the Animation dock."));
	add_track_popup->connect(SceneStringName(id_pressed), callable_mp(this, &SequenceEditor::_add_track_id_pressed));
	track_header->add_child(add_track_button);

	track_list_clip = memnew(Control);
	track_list_clip->set_clip_contents(true);
	track_list_clip->set_v_size_flags(SIZE_EXPAND_FILL);
	track_list_clip->connect(SceneStringName(gui_input), callable_mp(this, &SequenceEditor::_track_list_gui_input));
	track_list_clip->connect(SceneStringName(resized), callable_mp(this, &SequenceEditor::_track_list_resized));
	track_column->add_child(track_list_clip);

	track_rows = memnew(VBoxContainer);
	track_rows->add_theme_constant_override("separation", 0);
	track_list_clip->add_child(track_rows);

	track_bottom_spacer = memnew(Control);
	track_column->add_child(track_bottom_spacer);

	content->add_child(memnew(VSeparator));

	timeline = memnew(SequenceTimeline);
	timeline->connect(SNAME("playhead_moved"), callable_mp(this, &SequenceEditor::_playhead_moved));
	timeline->connect(SNAME("clip_selected"), callable_mp(this, &SequenceEditor::_clip_selected));
	timeline->connect(SNAME("track_selected"), callable_mp(this, &SequenceEditor::_track_selected));
	timeline->connect(SNAME("v_offset_changed"), callable_mp(this, &SequenceEditor::_timeline_v_offset_changed));
	content->add_child(timeline);

	// Cut preview (right), shown while a cut camera is active.
	cut_preview_separator = memnew(VSeparator);
	cut_preview_separator->set_visible(false);
	content->add_child(cut_preview_separator);
	cut_preview = memnew(SequenceCutPreview);
	cut_preview->set_tooltip_text(TTRC("Cut preview: the view of the active camera cut."));
	content->add_child(cut_preview);

	_update_visibility();
}

// SequenceEditorPlugin

void SequenceEditorPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			sequence_editor = memnew(SequenceEditor);
			EditorDockManager::get_singleton()->add_dock(sequence_editor);
			sequence_editor->close();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			EditorDockManager::get_singleton()->remove_dock(sequence_editor);
			memdelete(sequence_editor);
			sequence_editor = nullptr;
		} break;
	}
}

void SequenceEditorPlugin::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_sequence_editor"), &SequenceEditorPlugin::get_sequence_editor);
}

void SequenceEditorPlugin::edit(Object *p_object) {
	ERR_FAIL_NULL(sequence_editor);
	sequence_editor->edit(Object::cast_to<SequencePlayer>(p_object));
}

bool SequenceEditorPlugin::handles(Object *p_object) const {
	return Object::cast_to<SequencePlayer>(p_object) != nullptr;
}

void SequenceEditorPlugin::make_visible(bool p_visible) {
	ERR_FAIL_NULL(sequence_editor);
	if (p_visible) {
		sequence_editor->make_visible();
	} else {
		sequence_editor->close();
	}
}

void SequenceEditorPlugin::apply_changes() {
	// Called before the scene is saved: the preview must not be saved with it.
	if (sequence_editor) {
		sequence_editor->apply_changes();
	}
}

SequenceEditor *SequenceEditorPlugin::get_sequence_editor() const {
	return sequence_editor;
}

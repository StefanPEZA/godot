/**************************************************************************/
/*  sequence_timeline.cpp                                                 */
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

#include "sequence_timeline.h"

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/keyboard.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/popup.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/scroll_bar.h"
#include "scene/resources/audio/audio_stream.h"
#include "scene/resources/font.h"
#include "scene/resources/style_box.h"
#include "scene/resources/text_line.h"

namespace {

// Screen distances, multiplied by EDSCALE where used.
constexpr float SNAP_DISTANCE = 8;
constexpr float EDGE_GRAB = 5;
constexpr float DRAG_THRESHOLD = 3;
constexpr float KEY_RADIUS = 6;
constexpr float LEFT_MARGIN = 10;
constexpr float MIN_TICK_SPACING = 70;

constexpr double DEFAULT_CLIP_DURATION = 1.0;
constexpr double MIN_PIXELS_PER_SECOND = 2.0;
constexpr double MAX_PIXELS_PER_SECOND = 5000.0;
constexpr double ZOOM_STEP = 1.2;
constexpr double CONTENT_PADDING = 1.0; // Seconds of scrollable space after the content.

// Picks the major tick step of the ruler (and its subdivisions) so that major ticks are at
// least `p_min_spacing` pixels apart.
void pick_ruler_step(double p_pixels_per_second, double p_min_spacing, double &r_step, int &r_subdivisions, int &r_decimals) {
	static const double steps[] = { 0.001, 0.002, 0.005, 0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 1200, 3600 };
	static const int subdivisions[] = { 5, 4, 5, 5, 4, 5, 5, 4, 5, 5, 4, 5, 5, 3, 3, 4, 4, 5, 4, 4, 4 };
	constexpr int count = sizeof(steps) / sizeof(steps[0]);

	int index = count - 1;
	for (int i = 0; i < count; i++) {
		if (steps[i] * p_pixels_per_second >= p_min_spacing) {
			index = i;
			break;
		}
	}
	r_step = steps[index];
	r_subdivisions = subdivisions[index];
	r_decimals = CLAMP(int(Math::ceil(-Math::log(r_step) / Math::log(10.0) - 1e-9)), 0, 3);
}

} // namespace

EditorUndoRedoManager *sequencer_begin_action(const String &p_name, Object *p_context) {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_name, UndoRedo::MERGE_DISABLE, p_context);
	undo_redo->force_fixed_history();
	return undo_redo;
}

// Static helpers.

Color SequenceTimeline::get_track_color(const SequenceTrack *p_track) {
	if (Object::cast_to<SequenceCameraCutTrack>(p_track)) {
		return Color(0.91, 0.62, 0.31);
	}
	if (Object::cast_to<SequenceAnimationTrack>(p_track)) {
		return Color(0.67, 0.52, 0.94);
	}
	if (Object::cast_to<SequenceAudioTrack>(p_track)) {
		return Color(0.33, 0.75, 0.62);
	}
	if (Object::cast_to<SequenceSubSequenceTrack>(p_track)) {
		return Color(0.4, 0.6, 0.94);
	}
	if (Object::cast_to<SequenceEventTrack>(p_track)) {
		return Color(0.92, 0.8, 0.32);
	}
	return Color(0.7, 0.7, 0.7);
}

StringName SequenceTimeline::get_track_icon(const SequenceTrack *p_track) {
	if (Object::cast_to<SequenceCameraCutTrack>(p_track)) {
		return SNAME("Camera3D");
	}
	if (Object::cast_to<SequenceAnimationTrack>(p_track)) {
		return SNAME("Animation");
	}
	if (Object::cast_to<SequenceAudioTrack>(p_track)) {
		return SNAME("AudioStreamPlayer");
	}
	if (Object::cast_to<SequenceSubSequenceTrack>(p_track)) {
		return SNAME("Sequence");
	}
	if (Object::cast_to<SequenceEventTrack>(p_track)) {
		return SNAME("Signal");
	}
	return SNAME("Object");
}

String SequenceTimeline::get_clip_label(const SequenceClip *p_clip) {
	if (const SequenceCameraCutClip *cut = Object::cast_to<SequenceCameraCutClip>(p_clip)) {
		const NodePath camera = cut->get_camera();
		if (camera.is_empty()) {
			return TTR("(no camera)");
		}
		return camera.get_name_count() > 0 ? String(camera.get_name(camera.get_name_count() - 1)) : String(camera);
	}
	if (const SequenceAnimationClip *animation = Object::cast_to<SequenceAnimationClip>(p_clip)) {
		return animation->get_animation().is_empty() ? TTR("(no animation)") : String(animation->get_animation());
	}
	if (const SequenceAudioClip *audio = Object::cast_to<SequenceAudioClip>(p_clip)) {
		const Ref<AudioStream> stream = audio->get_stream();
		if (stream.is_null()) {
			return TTR("(no stream)");
		}
		if (stream->get_path().is_resource_file()) {
			return stream->get_path().get_file();
		}
		return stream->get_name().is_empty() ? stream->get_class() : stream->get_name();
	}
	if (const SequenceSubSequenceClip *sub = Object::cast_to<SequenceSubSequenceClip>(p_clip)) {
		const Ref<Sequence> sub_sequence = sub->get_sequence();
		if (sub_sequence.is_null()) {
			return TTR("(no sequence)");
		}
		if (sub_sequence->get_path().is_resource_file()) {
			return sub_sequence->get_path().get_file();
		}
		return sub_sequence->get_name().is_empty() ? TTR("Sequence") : sub_sequence->get_name();
	}
	return p_clip ? p_clip->get_class() : String();
}

Ref<SequenceClip> SequenceTimeline::create_clip_for(const SequenceTrack *p_track) {
	Ref<SequenceClip> clip;
	if (Object::cast_to<SequenceCameraCutTrack>(p_track)) {
		clip = memnew(SequenceCameraCutClip);
	} else if (Object::cast_to<SequenceAnimationTrack>(p_track)) {
		clip = memnew(SequenceAnimationClip);
	} else if (Object::cast_to<SequenceAudioTrack>(p_track)) {
		clip = memnew(SequenceAudioClip);
	} else if (Object::cast_to<SequenceSubSequenceTrack>(p_track)) {
		clip = memnew(SequenceSubSequenceClip);
	}
	return clip;
}

// Geometry.

float SequenceTimeline::_get_left_margin() const {
	return LEFT_MARGIN * EDSCALE;
}

Rect2 SequenceTimeline::_get_lanes_rect() const {
	const Size2 size = get_size();
	const float scroll_width = v_scroll->get_combined_minimum_size().width;
	const float scroll_height = h_scroll->get_combined_minimum_size().height;
	return Rect2(0, ruler_height, MAX(size.width - scroll_width, 0.0f), MAX(size.height - ruler_height - scroll_height, 0.0f));
}

double SequenceTimeline::_time_to_x(double p_time) const {
	return _get_left_margin() + (p_time - time_offset) * pixels_per_second;
}

double SequenceTimeline::_x_to_time(double p_x) const {
	return time_offset + (p_x - _get_left_margin()) / pixels_per_second;
}

float SequenceTimeline::_get_lane_y(int p_track) const {
	return ruler_height + p_track * lane_height - v_offset;
}

int SequenceTimeline::_get_track_at(float p_y) const {
	if (sequence.is_null()) {
		return -1;
	}
	const Rect2 lanes = _get_lanes_rect();
	if (p_y < lanes.position.y || p_y >= lanes.get_end().y) {
		return -1;
	}
	const int index = int(Math::floor((p_y - ruler_height + v_offset) / lane_height));
	return (index >= 0 && index < sequence->get_track_count()) ? index : -1;
}

int SequenceTimeline::_get_track_index(const Ref<SequenceTrack> &p_track) const {
	if (sequence.is_null() || p_track.is_null()) {
		return -1;
	}
	for (int i = 0; i < sequence->get_track_count(); i++) {
		if (sequence->get_track(i) == p_track) {
			return i;
		}
	}
	return -1;
}

int SequenceTimeline::_get_clip_index(const Ref<SequenceTrack> &p_track, const Ref<SequenceClip> &p_clip) const {
	if (p_track.is_null() || p_clip.is_null()) {
		return -1;
	}
	for (int i = 0; i < p_track->get_clip_count(); i++) {
		if (p_track->get_clip(i) == p_clip) {
			return i;
		}
	}
	return -1;
}

int SequenceTimeline::_get_clip_at(int p_track, float p_x, ClipPart &r_part) const {
	r_part = PART_NONE;
	const Ref<SequenceTrack> track = sequence->get_track(p_track);
	// Later clips are drawn on top, so they are hit first.
	for (int i = track->get_clip_count() - 1; i >= 0; i--) {
		const Ref<SequenceClip> clip = track->get_clip(i);
		const float x0 = _time_to_x(clip->get_start());
		const float x1 = _time_to_x(clip->get_end());
		const float grab = MIN(EDGE_GRAB * EDSCALE, (x1 - x0) / 3.0f);
		if (p_x < x0 - grab || p_x > x1 + grab) {
			continue;
		}
		if (Math::abs(p_x - x0) <= grab) {
			r_part = PART_START;
		} else if (Math::abs(p_x - x1) <= grab) {
			r_part = PART_END;
		} else if (p_x >= x0 && p_x <= x1) {
			r_part = PART_BODY;
		} else {
			continue;
		}
		return i;
	}
	return -1;
}

int SequenceTimeline::_get_key_at(int p_track, float p_x) const {
	const SequenceEventTrack *events = Object::cast_to<SequenceEventTrack>(sequence->get_track(p_track).ptr());
	if (!events) {
		return -1;
	}
	int best = -1;
	float best_distance = (KEY_RADIUS + 2) * EDSCALE;
	for (int i = 0; i < events->get_key_count(); i++) {
		const float distance = Math::abs(_time_to_x(events->get_key_time(i)) - p_x);
		if (distance <= best_distance) {
			best = i;
			best_distance = distance;
		}
	}
	return best;
}

double SequenceTimeline::_get_content_end() const {
	if (sequence.is_null()) {
		return CONTENT_PADDING;
	}
	double end = sequence->get_length();
	for (int i = 0; i < sequence->get_track_count(); i++) {
		const Ref<SequenceTrack> track = sequence->get_track(i);
		for (int j = 0; j < track->get_clip_count(); j++) {
			end = MAX(end, track->get_clip(j)->get_end());
		}
		if (const SequenceEventTrack *events = Object::cast_to<SequenceEventTrack>(track.ptr())) {
			if (events->get_key_count() > 0) {
				end = MAX(end, events->get_key_time(events->get_key_count() - 1));
			}
		}
	}
	return end + CONTENT_PADDING;
}

// View.

void SequenceTimeline::_update_scroll_bars() {
	const Size2 size = get_size();
	const float scroll_width = v_scroll->get_combined_minimum_size().width;
	const float scroll_height = h_scroll->get_combined_minimum_size().height;
	v_scroll->set_position(Point2(size.width - scroll_width, ruler_height));
	v_scroll->set_size(Size2(scroll_width, MAX(size.height - ruler_height - scroll_height, 0.0f)));
	h_scroll->set_position(Point2(0, size.height - scroll_height));
	h_scroll->set_size(Size2(MAX(size.width - scroll_width, 0.0f), scroll_height));

	const Rect2 lanes = _get_lanes_rect();
	const double page = MAX(lanes.size.width - _get_left_margin(), 1.0f) / pixels_per_second;
	const float content_height = sequence.is_valid() ? sequence->get_track_count() * lane_height : 0.0f;

	updating_scroll = true;
	h_scroll->set_max(MAX(_get_content_end(), page));
	h_scroll->set_page(page);
	v_scroll->set_max(MAX(content_height, lanes.size.height));
	v_scroll->set_page(MAX(lanes.size.height, 1.0f));
	updating_scroll = false;

	// Clamp the offsets to the new ranges (this also syncs the scroll bar values).
	_set_time_offset(time_offset);
	_set_v_offset(v_offset);
}

void SequenceTimeline::_h_scroll_changed(double p_value) {
	if (updating_scroll) {
		return;
	}
	time_offset = p_value;
	queue_redraw();
}

void SequenceTimeline::_v_scroll_changed(double p_value) {
	if (updating_scroll) {
		return;
	}
	v_offset = p_value;
	emit_signal(SNAME("v_offset_changed"), v_offset);
	queue_redraw();
}

void SequenceTimeline::_set_time_offset(double p_offset) {
	const Rect2 lanes = _get_lanes_rect();
	const double page = MAX(lanes.size.width - _get_left_margin(), 1.0f) / pixels_per_second;
	time_offset = CLAMP(p_offset, 0.0, MAX(_get_content_end() - page, 0.0));
	updating_scroll = true;
	h_scroll->set_value(time_offset);
	updating_scroll = false;
	queue_redraw();
}

void SequenceTimeline::_set_v_offset(float p_offset) {
	const Rect2 lanes = _get_lanes_rect();
	const float content_height = sequence.is_valid() ? sequence->get_track_count() * lane_height : 0.0f;
	const float offset = CLAMP(p_offset, 0.0f, MAX(content_height - lanes.size.height, 0.0f));
	updating_scroll = true;
	v_scroll->set_value(offset);
	updating_scroll = false;
	if (offset != v_offset) {
		v_offset = offset;
		emit_signal(SNAME("v_offset_changed"), v_offset);
	}
	queue_redraw();
}

void SequenceTimeline::_zoom_at(float p_x, double p_factor) {
	const double time = _x_to_time(p_x);
	pixels_per_second = CLAMP(pixels_per_second * p_factor, MIN_PIXELS_PER_SECOND * EDSCALE, MAX_PIXELS_PER_SECOND * EDSCALE);
	const double offset = time - (p_x - _get_left_margin()) / pixels_per_second;
	_update_scroll_bars();
	_set_time_offset(offset);
}

void SequenceTimeline::_fit_to_length() {
	const float width = _get_lanes_rect().size.width - _get_left_margin() * 2;
	if (sequence.is_null() || width <= 0) {
		return;
	}
	fit_pending = false;
	pixels_per_second = CLAMP(width / MAX(sequence->get_length(), 0.1), MIN_PIXELS_PER_SECOND * EDSCALE, MAX_PIXELS_PER_SECOND * EDSCALE);
	time_offset = 0.0;
	_update_scroll_bars();
}

// Snapping.

void SequenceTimeline::_gather_snap_targets(const Ref<SequenceClip> &p_exclude) {
	drag.snap_targets.clear();
	if (sequence.is_null()) {
		return;
	}
	drag.snap_targets.push_back(0.0);
	drag.snap_targets.push_back(playhead);
	drag.snap_targets.push_back(sequence->get_length());
	for (int i = 0; i < sequence->get_track_count(); i++) {
		const Ref<SequenceTrack> track = sequence->get_track(i);
		for (int j = 0; j < track->get_clip_count(); j++) {
			const Ref<SequenceClip> clip = track->get_clip(j);
			if (clip != p_exclude) {
				drag.snap_targets.push_back(clip->get_start());
				drag.snap_targets.push_back(clip->get_end());
			}
		}
	}
}

double SequenceTimeline::_snap_to_targets(double p_time, double &r_distance_px) const {
	double best = p_time;
	r_distance_px = Math::INF;
	const double limit = SNAP_DISTANCE * EDSCALE;
	for (const double target : drag.snap_targets) {
		const double distance = Math::abs(target - p_time) * pixels_per_second;
		if (distance <= limit && distance < r_distance_px) {
			best = target;
			r_distance_px = distance;
		}
	}
	return best;
}

double SequenceTimeline::_snap(double p_time) const {
	double distance = 0.0;
	const double snapped = _snap_to_targets(p_time, distance);
	if (Math::is_finite(distance)) {
		return snapped;
	}
	return sequence.is_valid() ? sequence->snap_time(p_time) : p_time;
}

// Dragging.

void SequenceTimeline::_begin_drag(DragMode p_mode, const Ref<SequenceTrack> &p_track, int p_index, float p_x) {
	drag = Drag();
	drag.mode = p_mode;
	drag.press_x = p_x;
	drag.press_time = _x_to_time(p_x);
	drag.track = p_track;
	if (p_mode == DRAG_KEY_MOVE) {
		const SequenceEventTrack *events = Object::cast_to<SequenceEventTrack>(p_track.ptr());
		ERR_FAIL_NULL(events);
		drag.key_index = p_index;
		drag.original_key_time = events->get_key_time(p_index);
		drag.preview_key_time = drag.original_key_time;
		_gather_snap_targets(Ref<SequenceClip>());
	} else {
		drag.clip = p_track->get_clip(p_index);
		drag.clip_index = p_index;
		drag.original_start = drag.clip->get_start();
		drag.original_duration = drag.clip->get_duration();
		drag.preview_start = drag.original_start;
		drag.preview_duration = drag.original_duration;
		_gather_snap_targets(drag.clip);
	}
}

void SequenceTimeline::_update_drag(float p_x) {
	if (!drag.active) {
		if (Math::abs(p_x - drag.press_x) < DRAG_THRESHOLD * EDSCALE) {
			return;
		}
		drag.active = true;
	}

	const double delta = _x_to_time(p_x) - drag.press_time;
	// A trim never makes a clip shorter than one frame (or than it already is).
	const double min_length = MAX(MIN(1.0 / sequence->get_frame_rate(), drag.original_duration), SequenceClip::MIN_DURATION);

	switch (drag.mode) {
		case DRAG_CLIP_MOVE: {
			const double duration = drag.original_duration;
			double start = drag.original_start + delta;
			// Either edge may snap to a target; the closer one wins. Otherwise snap to frames.
			double start_distance = 0.0;
			double end_distance = 0.0;
			const double snapped_start = _snap_to_targets(start, start_distance);
			const double snapped_end = _snap_to_targets(start + duration, end_distance);
			if (Math::is_finite(start_distance) && start_distance <= end_distance) {
				start = snapped_start;
			} else if (Math::is_finite(end_distance)) {
				start = snapped_end - duration;
			} else {
				start = sequence->snap_time(start);
			}
			drag.preview_start = MAX(start, 0.0);
			drag.preview_duration = duration;
		} break;
		case DRAG_CLIP_TRIM_START: {
			const double end = drag.original_start + drag.original_duration;
			const double start = CLAMP(_snap(drag.original_start + delta), 0.0, end - min_length);
			drag.preview_start = start;
			drag.preview_duration = end - start;
		} break;
		case DRAG_CLIP_TRIM_END: {
			const double end = MAX(_snap(drag.original_start + drag.original_duration + delta), drag.original_start + min_length);
			drag.preview_start = drag.original_start;
			drag.preview_duration = end - drag.original_start;
		} break;
		case DRAG_KEY_MOVE: {
			drag.preview_key_time = MAX(_snap(drag.original_key_time + delta), 0.0);
		} break;
		default:
			break;
	}

	if (drag.mode != DRAG_KEY_MOVE) {
		drag.preview_valid = drag.track->can_place_clip(drag.clip_index, drag.preview_start, drag.preview_duration);
	}
	queue_redraw();
}

void SequenceTimeline::_finish_drag() {
	const Drag finished = drag;
	drag = Drag();
	queue_redraw();

	if (!finished.active) {
		return;
	}
	switch (finished.mode) {
		case DRAG_CLIP_MOVE:
		case DRAG_CLIP_TRIM_END: {
			if (finished.preview_valid) {
				_commit_clip_span(finished.track, finished.clip, finished.preview_start, finished.preview_duration, false);
			}
		} break;
		case DRAG_CLIP_TRIM_START: {
			if (finished.preview_valid) {
				_commit_clip_span(finished.track, finished.clip, finished.preview_start, finished.preview_duration, true);
			}
		} break;
		case DRAG_KEY_MOVE: {
			_commit_key_time(finished.track, finished.key_index, finished.preview_key_time);
		} break;
		default:
			break;
	}
}

void SequenceTimeline::_cancel_drag() {
	if (drag.mode == DRAG_NONE) {
		return;
	}
	drag = Drag();
	queue_redraw();
}

// Selection.

void SequenceTimeline::_select_clip(const Ref<SequenceTrack> &p_track, const Ref<SequenceClip> &p_clip) {
	selected_track = p_track;
	selected_clip = p_clip;
	selected_key = -1;
	queue_redraw();
	emit_signal(SNAME("clip_selected"), p_clip);
}

void SequenceTimeline::_select_key(const Ref<SequenceTrack> &p_track, int p_key) {
	selected_track = p_track;
	selected_clip.unref();
	selected_key = p_key;
	queue_redraw();
	// Keys are not resources; their names and arguments are edited on the track.
	emit_signal(SNAME("track_selected"), p_track);
}

void SequenceTimeline::_select_track(const Ref<SequenceTrack> &p_track) {
	selected_track = p_track;
	selected_clip.unref();
	selected_key = -1;
	queue_redraw();
	emit_signal(SNAME("track_selected"), p_track);
}

void SequenceTimeline::_clear_selection() {
	const bool had_selection = selected_track.is_valid();
	selected_track.unref();
	selected_clip.unref();
	selected_key = -1;
	queue_redraw();
	if (had_selection) {
		emit_signal(SNAME("clip_selected"), Ref<SequenceClip>());
	}
}

void SequenceTimeline::_validate_selection() {
	if (selected_track.is_null()) {
		return;
	}
	if (_get_track_index(selected_track) < 0) {
		_clear_selection();
		return;
	}
	if (selected_clip.is_valid() && _get_clip_index(selected_track, selected_clip) < 0) {
		_clear_selection();
		return;
	}
	if (selected_key >= 0) {
		const SequenceEventTrack *events = Object::cast_to<SequenceEventTrack>(selected_track.ptr());
		if (!events || selected_key >= events->get_key_count()) {
			_clear_selection();
		}
	}
}

// Edits.

bool SequenceTimeline::_commit_clip_span(const Ref<SequenceTrack> &p_track, const Ref<SequenceClip> &p_clip, double p_start, double p_duration, bool p_trim_start) {
	const int index = _get_clip_index(p_track, p_clip);
	ERR_FAIL_COND_V(index < 0, false);
	if (p_start < 0.0 || !p_track->can_place_clip(index, p_start, p_duration)) {
		return false;
	}
	const double old_start = p_clip->get_start();
	const double old_duration = p_clip->get_duration();
	if (p_start == old_start && p_duration == old_duration) {
		return false;
	}

	EditorUndoRedoManager *undo_redo = sequencer_begin_action(p_trim_start || p_start == old_start ? TTR("Trim Sequence Clip") : TTR("Move Sequence Clip"), sequence.ptr());
	if (p_start != old_start) {
		undo_redo->add_do_property(p_clip.ptr(), "start", p_start);
		undo_redo->add_undo_property(p_clip.ptr(), "start", old_start);
	}
	if (p_duration != old_duration) {
		undo_redo->add_do_property(p_clip.ptr(), "duration", p_duration);
		undo_redo->add_undo_property(p_clip.ptr(), "duration", old_duration);
	}
	if (p_trim_start && p_start != old_start) {
		// Trimming the start keeps the content in place: the source position advances (or goes
		// back) by the trimmed time, as split_clip() does for the right half.
		double offset = 0.0;
		double speed = 1.0;
		bool has_offset = true;
		if (const SequenceAnimationClip *animation = Object::cast_to<SequenceAnimationClip>(p_clip.ptr())) {
			offset = animation->get_offset();
			speed = animation->get_speed();
		} else if (const SequenceSubSequenceClip *sub = Object::cast_to<SequenceSubSequenceClip>(p_clip.ptr())) {
			offset = sub->get_offset();
			speed = sub->get_speed();
		} else if (const SequenceAudioClip *audio = Object::cast_to<SequenceAudioClip>(p_clip.ptr())) {
			offset = audio->get_offset();
		} else {
			has_offset = false;
		}
		if (has_offset) {
			undo_redo->add_do_property(p_clip.ptr(), "offset", MAX(offset + (p_start - old_start) * speed, 0.0));
			undo_redo->add_undo_property(p_clip.ptr(), "offset", offset);
		}
	}
	undo_redo->commit_action();
	return true;
}

bool SequenceTimeline::_commit_key_time(const Ref<SequenceTrack> &p_track, int p_key, double p_time) {
	SequenceEventTrack *events = Object::cast_to<SequenceEventTrack>(p_track.ptr());
	ERR_FAIL_NULL_V(events, false);
	ERR_FAIL_INDEX_V(p_key, events->get_key_count(), false);
	p_time = MAX(p_time, 0.0);
	if (p_time == events->get_key_time(p_key)) {
		return false;
	}
	const StringName name = events->get_key_name(p_key);

	// The keys stay sorted by time, so a move is a replacement of the key list.
	const Array old_keys = events->get_keys();
	Array new_keys = events->get_keys();
	Dictionary key = new_keys[p_key];
	key["time"] = p_time;

	EditorUndoRedoManager *undo_redo = sequencer_begin_action(TTR("Move Event Key"), sequence.ptr());
	undo_redo->add_do_property(events, "keys", new_keys);
	undo_redo->add_undo_property(events, "keys", old_keys);
	undo_redo->commit_action();

	_select_key_matching(p_track, p_time, name);
	return true;
}

bool SequenceTimeline::_commit_key_name(const Ref<SequenceTrack> &p_track, int p_key, const StringName &p_name) {
	SequenceEventTrack *events = Object::cast_to<SequenceEventTrack>(p_track.ptr());
	ERR_FAIL_NULL_V(events, false);
	ERR_FAIL_INDEX_V(p_key, events->get_key_count(), false);
	if (p_name == events->get_key_name(p_key)) {
		return false;
	}

	const Array old_keys = events->get_keys();
	Array new_keys = events->get_keys();
	Dictionary key = new_keys[p_key];
	key["name"] = p_name;

	EditorUndoRedoManager *undo_redo = sequencer_begin_action(TTR("Rename Event Key"), sequence.ptr());
	undo_redo->add_do_property(events, "keys", new_keys);
	undo_redo->add_undo_property(events, "keys", old_keys);
	undo_redo->commit_action();
	return true;
}

void SequenceTimeline::_select_key_matching(const Ref<SequenceTrack> &p_track, double p_time, const StringName &p_name) {
	const SequenceEventTrack *events = Object::cast_to<SequenceEventTrack>(p_track.ptr());
	ERR_FAIL_NULL(events);
	for (int i = 0; i < events->get_key_count(); i++) {
		if (events->get_key_time(i) == p_time && events->get_key_name(i) == p_name) {
			_select_key(p_track, i);
			return;
		}
	}
}

bool SequenceTimeline::create_clip(int p_track, double p_time) {
	ERR_FAIL_COND_V(sequence.is_null(), false);
	ERR_FAIL_INDEX_V(p_track, sequence->get_track_count(), false);
	const Ref<SequenceTrack> track = sequence->get_track(p_track);
	Ref<SequenceClip> clip = create_clip_for(track.ptr());
	if (clip.is_null()) {
		return false; // An event track holds keys.
	}

	_gather_snap_targets(Ref<SequenceClip>());
	const double start = MAX(_snap(p_time), 0.0);
	// The default length, shortened to end where the next clip starts.
	double duration = DEFAULT_CLIP_DURATION;
	for (int i = 0; i < track->get_clip_count(); i++) {
		const double other_start = track->get_clip(i)->get_start();
		if (other_start > start) {
			duration = MIN(duration, other_start - start);
			break;
		}
	}
	if (!track->can_place_clip(-1, start, duration)) {
		return false;
	}
	clip->set_start(start);
	clip->set_duration(duration);

	const TypedArray<SequenceClip> old_clips = track->get_clips();
	TypedArray<SequenceClip> new_clips = track->get_clips();
	new_clips.push_back(clip);

	EditorUndoRedoManager *undo_redo = sequencer_begin_action(TTR("Add Sequence Clip"), sequence.ptr());
	undo_redo->add_do_property(track.ptr(), "clips", new_clips);
	undo_redo->add_undo_property(track.ptr(), "clips", old_clips);
	undo_redo->commit_action();

	_select_clip(track, clip);
	return true;
}

bool SequenceTimeline::move_clip(int p_track, int p_clip, double p_start) {
	ERR_FAIL_COND_V(sequence.is_null(), false);
	ERR_FAIL_INDEX_V(p_track, sequence->get_track_count(), false);
	const Ref<SequenceTrack> track = sequence->get_track(p_track);
	ERR_FAIL_INDEX_V(p_clip, track->get_clip_count(), false);
	const Ref<SequenceClip> clip = track->get_clip(p_clip);
	return _commit_clip_span(track, clip, p_start, clip->get_duration(), false);
}

bool SequenceTimeline::trim_clip(int p_track, int p_clip, double p_start, double p_end) {
	ERR_FAIL_COND_V(sequence.is_null(), false);
	ERR_FAIL_INDEX_V(p_track, sequence->get_track_count(), false);
	const Ref<SequenceTrack> track = sequence->get_track(p_track);
	ERR_FAIL_INDEX_V(p_clip, track->get_clip_count(), false);
	const Ref<SequenceClip> clip = track->get_clip(p_clip);
	if (p_end - p_start < SequenceClip::MIN_DURATION) {
		return false;
	}
	return _commit_clip_span(track, clip, p_start, p_end - p_start, p_start != clip->get_start());
}

bool SequenceTimeline::split_selected_clip() {
	if (sequence.is_null() || selected_track.is_null() || selected_clip.is_null()) {
		return false;
	}
	const Ref<SequenceTrack> track = selected_track;
	const Ref<SequenceClip> clip = selected_clip;
	const int index = _get_clip_index(track, clip);
	if (index < 0) {
		return false;
	}
	const double time = playhead;
	const double start = clip->get_start();
	if (time - start < SequenceClip::MIN_DURATION || clip->get_end() - time < SequenceClip::MIN_DURATION) {
		return false;
	}
	if (!track->can_place_clip(index, start, time - start) || !track->can_place_clip(index, time, clip->get_end() - time)) {
		return false;
	}

	// split_clip() computes the halves (source offsets, blends) on a copy in a scratch track, so
	// the edited track only changes inside the undo/redo action. The do/undo operations then set
	// exact values, and redo re-inserts the very same right-half object.
	Ref<SequenceTrack> scratch(Object::cast_to<SequenceTrack>(ClassDB::instantiate(track->get_class_name())));
	ERR_FAIL_COND_V(scratch.is_null(), false);
	const Ref<SequenceClip> left = clip->duplicate();
	scratch->add_clip(left);
	const Ref<SequenceClip> right = scratch->split_clip(0, time);
	scratch->set_clips(TypedArray<SequenceClip>()); // Disconnect both halves from the scratch track.
	if (right.is_null()) {
		return false;
	}

	const TypedArray<SequenceClip> old_clips = track->get_clips();
	TypedArray<SequenceClip> new_clips = track->get_clips();
	new_clips.push_back(right);

	EditorUndoRedoManager *undo_redo = sequencer_begin_action(TTR("Split Sequence Clip"), sequence.ptr());
	undo_redo->add_do_property(clip.ptr(), "duration", left->get_duration());
	undo_redo->add_undo_property(clip.ptr(), "duration", clip->get_duration());
	if (const SequenceAnimationClip *animation = Object::cast_to<SequenceAnimationClip>(clip.ptr())) {
		undo_redo->add_do_property(clip.ptr(), "blend_out", Object::cast_to<SequenceAnimationClip>(left.ptr())->get_blend_out());
		undo_redo->add_undo_property(clip.ptr(), "blend_out", animation->get_blend_out());
	}
	undo_redo->add_do_property(track.ptr(), "clips", new_clips);
	undo_redo->add_undo_property(track.ptr(), "clips", old_clips);
	undo_redo->commit_action();

	_select_clip(track, right);
	return true;
}

bool SequenceTimeline::add_key(int p_track, double p_time) {
	ERR_FAIL_COND_V(sequence.is_null(), false);
	ERR_FAIL_INDEX_V(p_track, sequence->get_track_count(), false);
	const Ref<SequenceTrack> track = sequence->get_track(p_track);
	SequenceEventTrack *events = Object::cast_to<SequenceEventTrack>(track.ptr());
	if (!events) {
		return false;
	}

	_gather_snap_targets(Ref<SequenceClip>());
	const double time = MAX(_snap(p_time), 0.0);
	const StringName name = "event";
	Dictionary key;
	key["time"] = time;
	key["name"] = name;
	key["args"] = Array();
	const Array old_keys = events->get_keys();
	Array new_keys = events->get_keys();
	new_keys.push_back(key);

	EditorUndoRedoManager *undo_redo = sequencer_begin_action(TTR("Add Event Key"), sequence.ptr());
	undo_redo->add_do_property(events, "keys", new_keys);
	undo_redo->add_undo_property(events, "keys", old_keys);
	undo_redo->commit_action();

	_select_key_matching(track, time, name);
	return true;
}

bool SequenceTimeline::move_key(int p_track, int p_key, double p_time) {
	ERR_FAIL_COND_V(sequence.is_null(), false);
	ERR_FAIL_INDEX_V(p_track, sequence->get_track_count(), false);
	return _commit_key_time(sequence->get_track(p_track), p_key, p_time);
}

bool SequenceTimeline::delete_selection() {
	if (sequence.is_null() || selected_track.is_null()) {
		return false;
	}
	const Ref<SequenceTrack> track = selected_track;

	if (selected_clip.is_valid()) {
		const int index = _get_clip_index(track, selected_clip);
		if (index < 0) {
			return false;
		}
		const TypedArray<SequenceClip> old_clips = track->get_clips();
		TypedArray<SequenceClip> new_clips = track->get_clips();
		new_clips.remove_at(index);

		_clear_selection();
		EditorUndoRedoManager *undo_redo = sequencer_begin_action(TTR("Delete Sequence Clip"), sequence.ptr());
		undo_redo->add_do_property(track.ptr(), "clips", new_clips);
		undo_redo->add_undo_property(track.ptr(), "clips", old_clips);
		undo_redo->commit_action();
		return true;
	}

	SequenceEventTrack *events = Object::cast_to<SequenceEventTrack>(track.ptr());
	if (events && selected_key >= 0 && selected_key < events->get_key_count()) {
		const Array old_keys = events->get_keys();
		Array new_keys = events->get_keys();
		new_keys.remove_at(selected_key);

		_clear_selection();
		EditorUndoRedoManager *undo_redo = sequencer_begin_action(TTR("Delete Event Key"), sequence.ptr());
		undo_redo->add_do_property(events, "keys", new_keys);
		undo_redo->add_undo_property(events, "keys", old_keys);
		undo_redo->commit_action();
		return true;
	}
	return false;
}

void SequenceTimeline::select_clip(int p_track, int p_clip) {
	ERR_FAIL_COND(sequence.is_null());
	ERR_FAIL_INDEX(p_track, sequence->get_track_count());
	const Ref<SequenceTrack> track = sequence->get_track(p_track);
	ERR_FAIL_INDEX(p_clip, track->get_clip_count());
	_select_clip(track, track->get_clip(p_clip));
}

void SequenceTimeline::select_key(int p_track, int p_key) {
	ERR_FAIL_COND(sequence.is_null());
	ERR_FAIL_INDEX(p_track, sequence->get_track_count());
	const Ref<SequenceTrack> track = sequence->get_track(p_track);
	const SequenceEventTrack *events = Object::cast_to<SequenceEventTrack>(track.ptr());
	ERR_FAIL_NULL(events);
	ERR_FAIL_INDEX(p_key, events->get_key_count());
	_select_key(track, p_key);
}

void SequenceTimeline::clear_selection() {
	_clear_selection();
}

Ref<SequenceClip> SequenceTimeline::get_selected_clip() const {
	return selected_clip;
}

int SequenceTimeline::get_selected_key() const {
	return selected_key;
}

// Playhead and sequence.

void SequenceTimeline::_set_playhead_from_x(float p_x) {
	if (sequence.is_null()) {
		return;
	}
	const double time = CLAMP(sequence->snap_time(_x_to_time(p_x)), 0.0, sequence->get_length());
	if (time == playhead) {
		return;
	}
	playhead = time;
	queue_redraw();
	emit_signal(SNAME("playhead_moved"), playhead);
}

void SequenceTimeline::set_playhead(double p_time) {
	if (playhead == p_time) {
		return;
	}
	playhead = p_time;
	queue_redraw();
}

double SequenceTimeline::get_playhead() const {
	return playhead;
}

bool SequenceTimeline::is_dragging_playhead() const {
	return drag.mode == DRAG_PLAYHEAD;
}

void SequenceTimeline::_sequence_changed() {
	// An edit from elsewhere (undo, the inspector) invalidates a drag in progress.
	if (drag.mode != DRAG_NONE && drag.mode != DRAG_PLAYHEAD) {
		_cancel_drag();
	}
	queue_redraw();
	if (!change_queued) {
		change_queued = true;
		// Deferred: `changed` is emitted while an undo/redo action is being applied, and the
		// selection update may re-target the inspector.
		callable_mp(this, &SequenceTimeline::_sequence_changed_deferred).call_deferred();
	}
}

void SequenceTimeline::_sequence_changed_deferred() {
	change_queued = false;
	_validate_selection();
	_update_scroll_bars();
	queue_redraw();
}

void SequenceTimeline::set_sequence(const Ref<Sequence> &p_sequence) {
	if (sequence == p_sequence) {
		return;
	}
	const Callable on_changed = callable_mp(this, &SequenceTimeline::_sequence_changed);
	if (sequence.is_valid()) {
		sequence->disconnect_changed(on_changed);
	}
	drag = Drag();
	selected_track.unref();
	selected_clip.unref();
	selected_key = -1;

	sequence = p_sequence;
	if (sequence.is_valid()) {
		sequence->connect_changed(on_changed);
	}

	time_offset = 0.0;
	fit_pending = true;
	if (is_inside_tree()) {
		_fit_to_length();
	}
	_update_scroll_bars();
	_set_v_offset(0);
	queue_redraw();
}

Ref<Sequence> SequenceTimeline::get_sequence() const {
	return sequence;
}

void SequenceTimeline::set_lane_height(float p_height) {
	if (lane_height == p_height) {
		return;
	}
	lane_height = MAX(p_height, 1.0f);
	_update_scroll_bars();
	queue_redraw();
}

float SequenceTimeline::get_lane_height() const {
	return lane_height;
}

void SequenceTimeline::set_ruler_height(float p_height) {
	if (ruler_height == p_height) {
		return;
	}
	ruler_height = MAX(p_height, 1.0f);
	_update_scroll_bars();
	queue_redraw();
}

float SequenceTimeline::get_ruler_height() const {
	return ruler_height;
}

float SequenceTimeline::get_bottom_margin() const {
	return h_scroll->get_combined_minimum_size().height;
}

float SequenceTimeline::get_v_offset() const {
	return v_offset;
}

void SequenceTimeline::scroll_vertically(float p_pixels) {
	_set_v_offset(v_offset + p_pixels);
}

// Context menu and key renaming.

void SequenceTimeline::_open_context_menu(const Vector2 &p_position) {
	const int track_index = _get_track_at(p_position.y);
	if (track_index < 0) {
		return;
	}
	const Ref<SequenceTrack> track = sequence->get_track(track_index);
	context_track = track;
	context_time = _x_to_time(p_position.x);
	context_menu->clear();

	if (Object::cast_to<SequenceEventTrack>(track.ptr())) {
		const int key = _get_key_at(track_index, p_position.x);
		if (key >= 0) {
			_select_key(track, key);
			context_menu->add_item(TTR("Rename Key..."), CONTEXT_RENAME_KEY);
			context_menu->add_shortcut(ED_GET_SHORTCUT("sequencer/delete_selection"), CONTEXT_DELETE);
		} else {
			context_menu->add_item(TTR("Add Key Here"), CONTEXT_ADD_KEY);
		}
	} else {
		ClipPart part;
		const int clip = _get_clip_at(track_index, p_position.x, part);
		if (clip >= 0) {
			const Ref<SequenceClip> hit = track->get_clip(clip);
			_select_clip(track, hit);
			context_menu->add_shortcut(ED_GET_SHORTCUT("sequencer/split_clip"), CONTEXT_SPLIT);
			context_menu->set_item_disabled(-1, playhead <= hit->get_start() || playhead >= hit->get_end());
			context_menu->add_shortcut(ED_GET_SHORTCUT("sequencer/delete_selection"), CONTEXT_DELETE);
		} else {
			context_menu->add_item(TTR("Add Clip Here"), CONTEXT_ADD_CLIP);
		}
	}

	context_menu->set_position(get_screen_position() + p_position);
	context_menu->reset_size();
	context_menu->popup();
}

void SequenceTimeline::_context_option(int p_option) {
	if (sequence.is_null()) {
		return;
	}
	switch (p_option) {
		case CONTEXT_ADD_CLIP: {
			const int track_index = _get_track_index(context_track);
			if (track_index >= 0) {
				create_clip(track_index, context_time);
			}
		} break;
		case CONTEXT_ADD_KEY: {
			const int track_index = _get_track_index(context_track);
			if (track_index >= 0) {
				add_key(track_index, context_time);
			}
		} break;
		case CONTEXT_SPLIT: {
			split_selected_clip();
		} break;
		case CONTEXT_RENAME_KEY: {
			_popup_rename_key();
		} break;
		case CONTEXT_DELETE: {
			delete_selection();
		} break;
	}
	context_track.unref();
}

void SequenceTimeline::_popup_rename_key() {
	const SequenceEventTrack *events = Object::cast_to<SequenceEventTrack>(selected_track.ptr());
	if (!events || selected_key < 0 || selected_key >= events->get_key_count()) {
		return;
	}
	const int track_index = _get_track_index(selected_track);
	const Vector2 position(_time_to_x(events->get_key_time(selected_key)), _get_lane_y(track_index) + lane_height);
	rename_edit->set_text(events->get_key_name(selected_key));
	rename_popup->set_position(get_screen_position() + position);
	rename_popup->reset_size();
	rename_popup->popup();
	rename_edit->grab_focus();
	rename_edit->select_all();
}

void SequenceTimeline::_rename_key_submitted(const String &p_text) {
	rename_popup->hide();
	if (selected_track.is_valid() && selected_key >= 0 && !p_text.strip_edges().is_empty()) {
		_commit_key_name(selected_track, selected_key, StringName(p_text.strip_edges()));
	}
}

// Input.

void SequenceTimeline::gui_input(const Ref<InputEvent> &p_event) {
	ERR_FAIL_COND(p_event.is_null());

	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed()) {
		if (drag.mode != DRAG_NONE && key->get_keycode() == Key::ESCAPE) {
			_cancel_drag();
			accept_event();
			return;
		}
		if (sequence.is_valid() && !key->is_echo()) {
			if (ED_IS_SHORTCUT("sequencer/split_clip", p_event)) {
				split_selected_clip();
				accept_event();
				return;
			}
			if (ED_IS_SHORTCUT("sequencer/delete_selection", p_event)) {
				delete_selection();
				accept_event();
				return;
			}
		}
	}

	const Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid()) {
		if (mb->is_pressed()) {
			const MouseButton button = mb->get_button_index();
			const float factor = mb->get_factor() > 0 ? mb->get_factor() : 1.0f;
			if (button == MouseButton::WHEEL_UP || button == MouseButton::WHEEL_DOWN) {
				const float direction = button == MouseButton::WHEEL_UP ? -1.0f : 1.0f;
				if (mb->is_command_or_control_pressed()) {
					_zoom_at(mb->get_position().x, direction < 0 ? ZOOM_STEP : 1.0 / ZOOM_STEP);
				} else if (mb->is_shift_pressed()) {
					_set_time_offset(time_offset + direction * factor * 40 * EDSCALE / pixels_per_second);
				} else {
					scroll_vertically(direction * factor * lane_height * 0.5f);
				}
				accept_event();
				return;
			}
			if (button == MouseButton::WHEEL_LEFT || button == MouseButton::WHEEL_RIGHT) {
				const float direction = button == MouseButton::WHEEL_LEFT ? -1.0f : 1.0f;
				_set_time_offset(time_offset + direction * factor * 40 * EDSCALE / pixels_per_second);
				accept_event();
				return;
			}
		}

		if (sequence.is_null()) {
			return;
		}

		if (mb->get_button_index() == MouseButton::LEFT && !mb->is_pressed()) {
			if (drag.mode == DRAG_PLAYHEAD) {
				drag = Drag();
			} else if (drag.mode != DRAG_NONE) {
				_finish_drag();
			}
			accept_event();
			return;
		}

		if (mb->get_button_index() == MouseButton::RIGHT && mb->is_pressed()) {
			grab_focus();
			_cancel_drag();
			_open_context_menu(mb->get_position());
			accept_event();
			return;
		}

		if (mb->get_button_index() == MouseButton::LEFT && mb->is_pressed()) {
			grab_focus();
			const Point2 position = mb->get_position();
			if (position.y < ruler_height) {
				drag = Drag();
				drag.mode = DRAG_PLAYHEAD;
				_set_playhead_from_x(position.x);
				accept_event();
				return;
			}
			if (!_get_lanes_rect().has_point(position)) {
				return;
			}

			const int track_index = _get_track_at(position.y);
			if (track_index < 0) {
				_clear_selection();
				accept_event();
				return;
			}
			const Ref<SequenceTrack> track = sequence->get_track(track_index);

			if (Object::cast_to<SequenceEventTrack>(track.ptr())) {
				const int key_index = _get_key_at(track_index, position.x);
				if (mb->is_double_click()) {
					if (key_index >= 0) {
						_select_key(track, key_index);
						_popup_rename_key();
					} else {
						add_key(track_index, _x_to_time(position.x));
					}
				} else if (key_index >= 0) {
					_select_key(track, key_index);
					_begin_drag(DRAG_KEY_MOVE, track, key_index, position.x);
				} else {
					_select_track(track);
				}
			} else {
				ClipPart part;
				const int clip_index = _get_clip_at(track_index, position.x, part);
				if (mb->is_double_click()) {
					if (clip_index < 0) {
						create_clip(track_index, _x_to_time(position.x));
					}
				} else if (clip_index >= 0) {
					_select_clip(track, track->get_clip(clip_index));
					const DragMode mode = part == PART_START ? DRAG_CLIP_TRIM_START : (part == PART_END ? DRAG_CLIP_TRIM_END : DRAG_CLIP_MOVE);
					_begin_drag(mode, track, clip_index, position.x);
				} else {
					_select_track(track);
				}
			}
			accept_event();
			return;
		}
	}

	const Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_valid() && drag.mode != DRAG_NONE) {
		if (!mm->get_button_mask().has_flag(MouseButtonMask::LEFT)) {
			// The release was lost (e.g. a popup took the mouse); never commit on a guess.
			_cancel_drag();
			return;
		}
		if (drag.mode == DRAG_PLAYHEAD) {
			_set_playhead_from_x(mm->get_position().x);
		} else {
			_update_drag(mm->get_position().x);
		}
		accept_event();
		return;
	}

	const Ref<InputEventPanGesture> pan = p_event;
	if (pan.is_valid()) {
		if (pan->is_command_or_control_pressed()) {
			_zoom_at(pan->get_position().x, pan->get_delta().y < 0 ? ZOOM_STEP : 1.0 / ZOOM_STEP);
		} else {
			_set_time_offset(time_offset + pan->get_delta().x * 20 * EDSCALE / pixels_per_second);
			scroll_vertically(pan->get_delta().y * lane_height * 0.5f);
		}
		accept_event();
		return;
	}

	const Ref<InputEventMagnifyGesture> magnify = p_event;
	if (magnify.is_valid()) {
		_zoom_at(magnify->get_position().x, magnify->get_factor());
		accept_event();
	}
}

Control::CursorShape SequenceTimeline::get_cursor_shape(const Point2 &p_pos) const {
	if (drag.mode == DRAG_CLIP_TRIM_START || drag.mode == DRAG_CLIP_TRIM_END) {
		return CURSOR_HSIZE;
	}
	if (drag.mode == DRAG_NONE && sequence.is_valid() && _get_lanes_rect().has_point(p_pos)) {
		const int track_index = _get_track_at(p_pos.y);
		if (track_index >= 0 && !Object::cast_to<SequenceEventTrack>(sequence->get_track(track_index).ptr())) {
			ClipPart part;
			if (_get_clip_at(track_index, p_pos.x, part) >= 0 && (part == PART_START || part == PART_END)) {
				return CURSOR_HSIZE;
			}
		}
	}
	return Control::get_cursor_shape(p_pos);
}

// Drawing.

void SequenceTimeline::_update_theme() {
	draw_theme.font = get_theme_font(SceneStringName(font), SNAME("Label"));
	draw_theme.font_size = get_theme_font_size(SceneStringName(font_size), SNAME("Label"));
	draw_theme.font_color = get_theme_color(SceneStringName(font_color), SNAME("Label"));
	draw_theme.font_secondary_color = get_theme_color(SNAME("font_secondary_color"), SNAME("AnimationTimelineEdit"));
	draw_theme.line_color = get_theme_color(SNAME("h_line_color"), SNAME("AnimationTimelineEdit"));
	draw_theme.accent_color = get_theme_color(SNAME("accent_color"), EditorStringName(Editor));
	draw_theme.error_color = get_theme_color(SNAME("error_color"), EditorStringName(Editor));
	draw_theme.lane_alt_color = draw_theme.font_color * Color(1, 1, 1, 0.04);
	draw_theme.ruler_color = get_theme_color(SNAME("dark_color_2"), EditorStringName(Editor));
	draw_theme.disabled_color = get_theme_color(SNAME("font_disabled_color"), EditorStringName(Editor));
	draw_theme.time_available = get_theme_stylebox(SNAME("time_available"), SNAME("AnimationTimelineEdit"));
	draw_theme.time_unavailable = get_theme_stylebox(SNAME("time_unavailable"), SNAME("AnimationTimelineEdit"));
}

void SequenceTimeline::_draw_clip(const SequenceClip *p_clip, const Rect2 &p_rect, const Color &p_color, bool p_selected) {
	Color fill = p_color.darkened(0.5);
	fill.a = p_color.a;
	draw_rect(p_rect, fill);

	// Blend ramps of animation clips.
	if (const SequenceAnimationClip *animation = Object::cast_to<SequenceAnimationClip>(p_clip)) {
		const float top = p_rect.position.y;
		const float bottom = p_rect.get_end().y;
		const float blend_in = MIN(float(animation->get_blend_in() * pixels_per_second), p_rect.size.width);
		const float blend_out = MIN(float(animation->get_blend_out() * pixels_per_second), p_rect.size.width);
		if (blend_in > 0) {
			draw_line(Point2(p_rect.position.x, bottom), Point2(p_rect.position.x + blend_in, top), p_color, Math::round(EDSCALE));
		}
		if (blend_out > 0) {
			draw_line(Point2(p_rect.get_end().x - blend_out, top), Point2(p_rect.get_end().x, bottom), p_color, Math::round(EDSCALE));
		}
	}

	const float border = (p_selected ? 2 : 1) * Math::round(EDSCALE);
	draw_rect(p_rect.grow(-border * 0.5f), p_selected ? draw_theme.accent_color : p_color, false, border);

	const float padding = 4 * EDSCALE;
	const float text_width = p_rect.size.width - padding * 2;
	if (text_width > padding * 2 && draw_theme.font.is_valid()) {
		Ref<TextLine> text;
		text.instantiate();
		text->add_string(get_clip_label(p_clip), draw_theme.font, draw_theme.font_size);
		text->set_width(text_width);
		text->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
		const Vector2 position(p_rect.position.x + padding, p_rect.position.y + (p_rect.size.height - text->get_size().height) * 0.5f);
		Color text_color = draw_theme.font_color;
		text_color.a *= p_color.a;
		text->draw(get_canvas_item(), position, text_color);
	}
}

void SequenceTimeline::_draw_key(const Vector2 &p_center, const Color &p_color, bool p_selected) {
	const float radius = KEY_RADIUS * EDSCALE;
	Vector<Point2> points;
	points.push_back(p_center + Vector2(0, -radius));
	points.push_back(p_center + Vector2(radius, 0));
	points.push_back(p_center + Vector2(0, radius));
	points.push_back(p_center + Vector2(-radius, 0));
	draw_colored_polygon(points, p_color);
	if (p_selected) {
		points.push_back(points[0]);
		draw_polyline(points, draw_theme.accent_color, 2 * Math::round(EDSCALE));
	}
}

void SequenceTimeline::_draw_lanes() {
	const Rect2 lanes = _get_lanes_rect();
	if (draw_theme.time_unavailable.is_valid()) {
		draw_style_box(draw_theme.time_unavailable, lanes);
	}
	if (sequence.is_null()) {
		return;
	}

	const float x_begin = MAX(float(_time_to_x(0.0)), lanes.position.x);
	const float x_end = MIN(float(_time_to_x(sequence->get_length())), lanes.get_end().x);
	if (x_end > x_begin && draw_theme.time_available.is_valid()) {
		draw_style_box(draw_theme.time_available, Rect2(x_begin, lanes.position.y, x_end - x_begin, lanes.size.height));
	}

	// Major grid lines, matching the ruler.
	double step = 1.0;
	int subdivisions = 5;
	int decimals = 0;
	pick_ruler_step(pixels_per_second, MIN_TICK_SPACING * EDSCALE, step, subdivisions, decimals);
	for (int64_t i = int64_t(Math::floor(MAX(_x_to_time(0), 0.0) / step)); _time_to_x(i * step) < lanes.get_end().x; i++) {
		const float x = _time_to_x(i * step);
		if (x >= lanes.position.x) {
			draw_line(Point2(x, lanes.position.y), Point2(x, lanes.get_end().y), draw_theme.line_color * Color(1, 1, 1, 0.5));
		}
	}

	const float inset = 3 * EDSCALE;
	for (int i = 0; i < sequence->get_track_count(); i++) {
		const float y = _get_lane_y(i);
		if (y + lane_height < lanes.position.y || y > lanes.get_end().y) {
			continue;
		}
		const Ref<SequenceTrack> track = sequence->get_track(i);
		const Rect2 lane(lanes.position.x, y, lanes.size.width, lane_height);
		if (i % 2 == 1) {
			draw_rect(lane, draw_theme.lane_alt_color);
		}
		if (track == selected_track && selected_clip.is_null() && selected_key < 0) {
			draw_rect(lane, draw_theme.accent_color * Color(1, 1, 1, 0.12));
		}
		draw_line(Point2(lane.position.x, lane.get_end().y), Point2(lane.get_end().x, lane.get_end().y), draw_theme.line_color);

		Color color = get_track_color(track.ptr());
		if (!track->is_enabled()) {
			color = color.lerp(draw_theme.disabled_color, 0.7);
		}

		if (const SequenceEventTrack *events = Object::cast_to<SequenceEventTrack>(track.ptr())) {
			const float center_y = y + lane_height * 0.5f;
			for (int k = 0; k < events->get_key_count(); k++) {
				const float x = _time_to_x(events->get_key_time(k));
				if (x < lanes.position.x - lane_height || x > lanes.get_end().x + lane_height) {
					continue;
				}
				const bool dragged = drag.mode == DRAG_KEY_MOVE && drag.active && drag.track == track && drag.key_index == k;
				const bool selected = track == selected_track && k == selected_key;
				_draw_key(Vector2(x, center_y), dragged ? color * Color(1, 1, 1, 0.35) : color, selected && !dragged);
				if (draw_theme.font.is_valid()) {
					const float text_y = center_y + (draw_theme.font->get_ascent(draw_theme.font_size) - draw_theme.font->get_descent(draw_theme.font_size)) * 0.5f;
					draw_string(draw_theme.font, Point2(x + (KEY_RADIUS + 3) * EDSCALE, text_y), events->get_key_name(k), HORIZONTAL_ALIGNMENT_LEFT, -1, draw_theme.font_size, draw_theme.font_secondary_color);
				}
			}
			continue;
		}

		for (int c = 0; c < track->get_clip_count(); c++) {
			const Ref<SequenceClip> clip = track->get_clip(c);
			const float x0 = _time_to_x(clip->get_start());
			const float x1 = _time_to_x(clip->get_end());
			if (x1 < lanes.position.x || x0 > lanes.get_end().x) {
				continue;
			}
			const Rect2 rect(x0, y + inset, MAX(x1 - x0, 1.0f), lane_height - inset * 2);
			const bool dragged = drag.active && drag.clip == clip && drag.mode != DRAG_KEY_MOVE;
			_draw_clip(clip.ptr(), rect, dragged ? color * Color(1, 1, 1, 0.35) : color, clip == selected_clip && !dragged);
		}
	}
}

void SequenceTimeline::_draw_drag_preview() {
	if (!drag.active || drag.mode == DRAG_NONE || drag.mode == DRAG_PLAYHEAD) {
		return;
	}
	const int track_index = _get_track_index(drag.track);
	if (track_index < 0) {
		return;
	}
	const float y = _get_lane_y(track_index);
	Color color = get_track_color(drag.track.ptr());

	if (drag.mode == DRAG_KEY_MOVE) {
		_draw_key(Vector2(_time_to_x(drag.preview_key_time), y + lane_height * 0.5f), color, true);
		return;
	}

	// A refused placement is drawn in the error color and is not committed on release.
	if (!drag.preview_valid) {
		color = draw_theme.error_color;
	}
	const float inset = 3 * EDSCALE;
	const float x0 = _time_to_x(drag.preview_start);
	const float x1 = _time_to_x(drag.preview_start + drag.preview_duration);
	_draw_clip(drag.clip.ptr(), Rect2(x0, y + inset, MAX(x1 - x0, 1.0f), lane_height - inset * 2), color, drag.preview_valid);
}

void SequenceTimeline::_draw_ruler() {
	const Size2 size = get_size();
	const Rect2 lanes = _get_lanes_rect();
	draw_rect(Rect2(0, 0, size.width, ruler_height), draw_theme.ruler_color);
	draw_line(Point2(0, ruler_height), Point2(size.width, ruler_height), draw_theme.line_color);
	if (sequence.is_null() || !draw_theme.font.is_valid()) {
		return;
	}

	// The sequence length, as a bar along the bottom of the ruler.
	const float length_x = _time_to_x(sequence->get_length());
	const float zero_x = _time_to_x(0.0);
	if (length_x > 0 && zero_x < lanes.get_end().x) {
		draw_rect(Rect2(MAX(zero_x, 0.0f), ruler_height - 3 * EDSCALE, MIN(length_x, lanes.get_end().x) - MAX(zero_x, 0.0f), 3 * EDSCALE), draw_theme.accent_color * Color(1, 1, 1, 0.35));
	}

	double step = 1.0;
	int subdivisions = 5;
	int decimals = 0;
	pick_ruler_step(pixels_per_second, MIN_TICK_SPACING * EDSCALE, step, subdivisions, decimals);
	const double minor = step / subdivisions;
	const float ascent = draw_theme.font->get_ascent(draw_theme.font_size);
	for (int64_t i = int64_t(Math::floor(MAX(_x_to_time(0), 0.0) / minor)); _time_to_x(i * minor) < lanes.get_end().x; i++) {
		const float x = _time_to_x(i * minor);
		if (x < 0) {
			continue;
		}
		if (i % subdivisions == 0) {
			draw_line(Point2(x, 0), Point2(x, ruler_height), draw_theme.line_color * Color(1, 1, 1, 2.5));
			draw_string(draw_theme.font, Point2(x + 3 * EDSCALE, ascent + 1 * EDSCALE), String::num(i * minor, decimals), HORIZONTAL_ALIGNMENT_LEFT, -1, draw_theme.font_size, draw_theme.font_secondary_color);
		} else {
			draw_line(Point2(x, ruler_height * 0.7f), Point2(x, ruler_height), draw_theme.line_color * Color(1, 1, 1, 2.5));
		}
	}
}

void SequenceTimeline::_draw_playhead() {
	if (sequence.is_null()) {
		return;
	}
	const Rect2 lanes = _get_lanes_rect();
	const float x = _time_to_x(playhead);
	if (x < 0 || x > lanes.get_end().x) {
		return;
	}
	const Color color = draw_theme.accent_color;
	draw_line(Point2(x, 0), Point2(x, lanes.get_end().y), color, Math::round(2 * EDSCALE));
	const float head = 6 * EDSCALE;
	Vector<Point2> points;
	points.push_back(Point2(x - head, 0));
	points.push_back(Point2(x + head, 0));
	points.push_back(Point2(x, head * 1.5f));
	draw_colored_polygon(points, color);
}

void SequenceTimeline::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			_update_theme();
			_update_scroll_bars();
			queue_redraw();
		} break;
		case NOTIFICATION_RESIZED: {
			if (fit_pending) {
				_fit_to_length();
			}
			_update_scroll_bars();
		} break;
		case NOTIFICATION_DRAW: {
			_draw_lanes();
			_draw_drag_preview();
			// Strips under the scroll bars, so partially visible lanes do not show through.
			const Size2 size = get_size();
			const Rect2 lanes = _get_lanes_rect();
			draw_rect(Rect2(0, lanes.get_end().y, size.width, size.height - lanes.get_end().y), draw_theme.ruler_color);
			draw_rect(Rect2(lanes.get_end().x, lanes.position.y, size.width - lanes.get_end().x, lanes.size.height), draw_theme.ruler_color);
			_draw_ruler();
			_draw_playhead();
		} break;
	}
}

void SequenceTimeline::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_playhead", "time"), &SequenceTimeline::set_playhead);
	ClassDB::bind_method(D_METHOD("get_playhead"), &SequenceTimeline::get_playhead);
	ClassDB::bind_method(D_METHOD("get_lane_height"), &SequenceTimeline::get_lane_height);
	ClassDB::bind_method(D_METHOD("get_ruler_height"), &SequenceTimeline::get_ruler_height);
	ClassDB::bind_method(D_METHOD("create_clip", "track", "time"), &SequenceTimeline::create_clip);
	ClassDB::bind_method(D_METHOD("move_clip", "track", "clip", "start"), &SequenceTimeline::move_clip);
	ClassDB::bind_method(D_METHOD("trim_clip", "track", "clip", "start", "end"), &SequenceTimeline::trim_clip);
	ClassDB::bind_method(D_METHOD("split_selected_clip"), &SequenceTimeline::split_selected_clip);
	ClassDB::bind_method(D_METHOD("add_key", "track", "time"), &SequenceTimeline::add_key);
	ClassDB::bind_method(D_METHOD("move_key", "track", "key", "time"), &SequenceTimeline::move_key);
	ClassDB::bind_method(D_METHOD("delete_selection"), &SequenceTimeline::delete_selection);
	ClassDB::bind_method(D_METHOD("select_clip", "track", "clip"), &SequenceTimeline::select_clip);
	ClassDB::bind_method(D_METHOD("select_key", "track", "key"), &SequenceTimeline::select_key);
	ClassDB::bind_method(D_METHOD("clear_selection"), &SequenceTimeline::clear_selection);
	ClassDB::bind_method(D_METHOD("get_selected_clip"), &SequenceTimeline::get_selected_clip);
	ClassDB::bind_method(D_METHOD("get_selected_key"), &SequenceTimeline::get_selected_key);

	ADD_SIGNAL(MethodInfo("playhead_moved", PropertyInfo(Variant::FLOAT, "time")));
	ADD_SIGNAL(MethodInfo("clip_selected", PropertyInfo(Variant::OBJECT, "clip", PROPERTY_HINT_RESOURCE_TYPE, "SequenceClip")));
	ADD_SIGNAL(MethodInfo("track_selected", PropertyInfo(Variant::OBJECT, "track", PROPERTY_HINT_RESOURCE_TYPE, "SequenceTrack")));
	ADD_SIGNAL(MethodInfo("v_offset_changed", PropertyInfo(Variant::FLOAT, "offset")));
}

SequenceTimeline::SequenceTimeline() {
	set_focus_mode(FOCUS_ALL);
	set_clip_contents(true);
	set_h_size_flags(SIZE_EXPAND_FILL);
	set_v_size_flags(SIZE_EXPAND_FILL);

	pixels_per_second = 100 * EDSCALE;
	lane_height = 28 * EDSCALE;
	ruler_height = 24 * EDSCALE;

	ED_SHORTCUT("sequencer/split_clip", TTRC("Split Clip at Playhead"), Key::S);
	ED_SHORTCUT("sequencer/delete_selection", TTRC("Delete Selected Clip or Key"), Key::KEY_DELETE);

	h_scroll = memnew(HScrollBar);
	h_scroll->set_step(0);
	h_scroll->connect(SceneStringName(value_changed), callable_mp(this, &SequenceTimeline::_h_scroll_changed));
	add_child(h_scroll);

	v_scroll = memnew(VScrollBar);
	v_scroll->set_step(0);
	v_scroll->connect(SceneStringName(value_changed), callable_mp(this, &SequenceTimeline::_v_scroll_changed));
	add_child(v_scroll);

	context_menu = memnew(PopupMenu);
	context_menu->connect(SceneStringName(id_pressed), callable_mp(this, &SequenceTimeline::_context_option));
	add_child(context_menu);

	rename_popup = memnew(PopupPanel);
	add_child(rename_popup);
	rename_edit = memnew(LineEdit);
	rename_edit->set_custom_minimum_size(Size2(160 * EDSCALE, 0));
	rename_edit->set_accessibility_name(TTRC("Event Name"));
	rename_edit->connect(SceneStringName(text_submitted), callable_mp(this, &SequenceTimeline::_rename_key_submitted));
	rename_popup->add_child(rename_edit);
}

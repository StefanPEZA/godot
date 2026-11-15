/**************************************************************************/
/*  sequence_timeline.h                                                   */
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

#include "../sequence.h"

#include "scene/gui/control.h"

class EditorUndoRedoManager;
class HScrollBar;
class LineEdit;
class PopupMenu;
class PopupPanel;
class StyleBox;
class VScrollBar;

// Starts an undo/redo action for an edit of `p_context` (the sequence, or the player for
// edits of the player itself) and pins every object added to it to that history, so new
// tracks and clips (which have no path yet) never cause a history mismatch.
EditorUndoRedoManager *sequencer_begin_action(const String &p_name, Object *p_context);

// The time ruler, one lane per track, the clips and event keys on them, and the playhead.
// Every edit is committed as one undo/redo action when it is finished (a drag commits on
// release; while dragging only a preview is drawn).
class SequenceTimeline : public Control {
	GDCLASS(SequenceTimeline, Control);

	enum DragMode {
		DRAG_NONE,
		DRAG_PLAYHEAD,
		DRAG_CLIP_MOVE,
		DRAG_CLIP_TRIM_START,
		DRAG_CLIP_TRIM_END,
		DRAG_KEY_MOVE,
	};

	enum ClipPart {
		PART_NONE,
		PART_BODY,
		PART_START,
		PART_END,
	};

	enum ContextOption {
		CONTEXT_ADD_CLIP,
		CONTEXT_ADD_KEY,
		CONTEXT_SPLIT,
		CONTEXT_RENAME_KEY,
		CONTEXT_DELETE,
	};

	struct Drag {
		DragMode mode = DRAG_NONE;
		bool active = false; // Set once the mouse moved past the threshold.
		float press_x = 0;
		double press_time = 0.0;
		Ref<SequenceTrack> track;
		Ref<SequenceClip> clip;
		int clip_index = -1;
		int key_index = -1;
		double original_start = 0.0;
		double original_duration = 0.0;
		double original_key_time = 0.0;
		double preview_start = 0.0;
		double preview_duration = 0.0;
		double preview_key_time = 0.0;
		bool preview_valid = true;
		Vector<double> snap_targets; // Clip edges and other snap points, gathered on press.
	} drag;

	struct DrawTheme {
		Ref<Font> font;
		int font_size = 0;
		Color font_color;
		Color font_secondary_color;
		Color line_color;
		Color accent_color;
		Color error_color;
		Color lane_alt_color;
		Color ruler_color;
		Color disabled_color;
		Ref<StyleBox> time_available;
		Ref<StyleBox> time_unavailable;
	} draw_theme;

	Ref<Sequence> sequence;
	double playhead = 0.0;
	double pixels_per_second = 100.0; // Includes EDSCALE once the theme is known.
	double time_offset = 0.0; // Time at the left edge of the lanes (plus the margin).
	float v_offset = 0;
	float lane_height = 28;
	float ruler_height = 24;
	bool fit_pending = true;
	bool updating_scroll = false;
	bool change_queued = false;

	Ref<SequenceTrack> selected_track;
	Ref<SequenceClip> selected_clip;
	int selected_key = -1;

	HScrollBar *h_scroll = nullptr;
	VScrollBar *v_scroll = nullptr;

	PopupMenu *context_menu = nullptr;
	Ref<SequenceTrack> context_track;
	double context_time = 0.0;

	PopupPanel *rename_popup = nullptr;
	LineEdit *rename_edit = nullptr;

	// Geometry.
	float _get_left_margin() const;
	Rect2 _get_lanes_rect() const;
	double _time_to_x(double p_time) const;
	double _x_to_time(double p_x) const;
	float _get_lane_y(int p_track) const;
	int _get_track_at(float p_y) const;
	int _get_track_index(const Ref<SequenceTrack> &p_track) const;
	int _get_clip_index(const Ref<SequenceTrack> &p_track, const Ref<SequenceClip> &p_clip) const;
	int _get_clip_at(int p_track, float p_x, ClipPart &r_part) const;
	int _get_key_at(int p_track, float p_x) const;
	double _get_content_end() const;

	// View.
	void _update_scroll_bars();
	void _h_scroll_changed(double p_value);
	void _v_scroll_changed(double p_value);
	void _set_time_offset(double p_offset);
	void _set_v_offset(float p_offset);
	void _zoom_at(float p_x, double p_factor);
	void _fit_to_length();

	// Snapping.
	void _gather_snap_targets(const Ref<SequenceClip> &p_exclude);
	double _snap_to_targets(double p_time, double &r_distance_px) const;
	double _snap(double p_time) const;

	// Dragging (preview only; the commit happens on release).
	void _begin_drag(DragMode p_mode, const Ref<SequenceTrack> &p_track, int p_index, float p_x);
	void _update_drag(float p_x);
	void _finish_drag();
	void _cancel_drag();

	// Selection.
	void _select_clip(const Ref<SequenceTrack> &p_track, const Ref<SequenceClip> &p_clip);
	void _select_key(const Ref<SequenceTrack> &p_track, int p_key);
	void _select_track(const Ref<SequenceTrack> &p_track);
	void _clear_selection();
	void _validate_selection();

	// Edits, each one undo/redo action.
	bool _commit_clip_span(const Ref<SequenceTrack> &p_track, const Ref<SequenceClip> &p_clip, double p_start, double p_duration, bool p_trim_start);
	bool _commit_key_time(const Ref<SequenceTrack> &p_track, int p_key, double p_time);
	bool _commit_key_name(const Ref<SequenceTrack> &p_track, int p_key, const StringName &p_name);
	void _select_key_matching(const Ref<SequenceTrack> &p_track, double p_time, const StringName &p_name);

	void _set_playhead_from_x(float p_x);
	void _sequence_changed();
	void _sequence_changed_deferred();
	void _update_theme();

	void _context_option(int p_option);
	void _open_context_menu(const Vector2 &p_position);
	void _popup_rename_key();
	void _rename_key_submitted(const String &p_text);

	void _draw_ruler();
	void _draw_lanes();
	void _draw_clip(const SequenceClip *p_clip, const Rect2 &p_rect, const Color &p_color, bool p_selected);
	void _draw_key(const Vector2 &p_center, const Color &p_color, bool p_selected);
	void _draw_drag_preview();
	void _draw_playhead();

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	static Color get_track_color(const SequenceTrack *p_track);
	static StringName get_track_icon(const SequenceTrack *p_track);
	static String get_clip_label(const SequenceClip *p_clip);
	static Ref<SequenceClip> create_clip_for(const SequenceTrack *p_track);

	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	virtual CursorShape get_cursor_shape(const Point2 &p_pos = Point2()) const override;

	void set_sequence(const Ref<Sequence> &p_sequence);
	Ref<Sequence> get_sequence() const;

	// Moves the playhead without emitting `playhead_moved`.
	void set_playhead(double p_time);
	double get_playhead() const;
	bool is_dragging_playhead() const;

	// Set by the dock so the lanes line up with the rows of its track list.
	void set_lane_height(float p_height);
	float get_lane_height() const;
	void set_ruler_height(float p_height);
	float get_ruler_height() const;
	// Height of the strip below the lanes (the horizontal scroll bar).
	float get_bottom_margin() const;
	float get_v_offset() const;
	void scroll_vertically(float p_pixels);

	// Edit operations (also used by the input handling and the context menu). Each one is a
	// single undo/redo action, and each returns false and changes nothing when the edit is
	// refused (no valid placement, nothing selected, ...).
	bool create_clip(int p_track, double p_time);
	bool move_clip(int p_track, int p_clip, double p_start);
	bool trim_clip(int p_track, int p_clip, double p_start, double p_end);
	bool split_selected_clip();
	bool add_key(int p_track, double p_time);
	bool move_key(int p_track, int p_key, double p_time);
	bool delete_selection();

	void select_clip(int p_track, int p_clip);
	void select_key(int p_track, int p_key);
	void clear_selection();
	Ref<SequenceClip> get_selected_clip() const;
	int get_selected_key() const;

	SequenceTimeline();
};

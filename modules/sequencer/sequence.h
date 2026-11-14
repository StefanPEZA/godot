/**************************************************************************/
/*  sequence.h                                                            */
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

#include "sequence_track.h"

// A cinematic timeline: an ordered list of tracks, evaluated in order. Pure data, no scene
// access. Forwards the `changed` signal of every track, so one edit emits it once.
class Sequence : public Resource {
	GDCLASS(Sequence, Resource);

	double length = 10.0;
	double frame_rate = 30.0;
	Vector<Ref<SequenceTrack>> tracks;

	void _track_changed();

protected:
	static void _bind_methods();

public:
	void set_length(double p_length);
	double get_length() const;

	void set_frame_rate(double p_frame_rate);
	double get_frame_rate() const;

	// A position of -1 (or past the end) appends.
	void add_track(const Ref<SequenceTrack> &p_track, int p_position = -1);
	void remove_track(int p_index);
	void move_track(int p_from, int p_to);
	int get_track_count() const;
	Ref<SequenceTrack> get_track(int p_index) const;

	// Rounds a time to the nearest frame: `round(t * frame_rate) / frame_rate`.
	double snap_time(double p_time) const;

	// Whether a sub-sequence clip, directly or through other sequences, leads back to this
	// sequence (or into a cycle elsewhere).
	bool has_cycle() const;

	void set_tracks(const TypedArray<SequenceTrack> &p_tracks);
	TypedArray<SequenceTrack> get_tracks() const;
};

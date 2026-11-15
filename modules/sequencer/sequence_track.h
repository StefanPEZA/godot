/**************************************************************************/
/*  sequence_track.h                                                      */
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

#include "sequence_clip.h"

#include "core/templates/local_vector.h"
#include "core/variant/typed_array.h"

// A lane of clips. The clip list is kept sorted by start time (stable for equal starts);
// the invariant is restored whenever a clip is added, removed or edited, never at
// evaluation time. Emits `changed` once per edit.
class SequenceTrack : public Resource {
	GDCLASS(SequenceTrack, Resource);

	String track_name;
	bool enabled = true;

	void _clip_changed();
	void _sort_clips();
	// Whether adding `p_clip` would close a loop: it is a sub-sequence clip whose sequence
	// holds this track, directly or through other sequences.
	bool _closes_cycle(const SequenceClip *p_clip) const;

protected:
	// Sorted by start. Subclasses read it directly so evaluation does no refcounting.
	Vector<Ref<SequenceClip>> clips;

	static void _bind_methods();

	// Whether this track can hold clips of the given type.
	virtual bool _accepts_clip(const Ref<SequenceClip> &p_clip) const = 0;

	// Whether two clips may overlap in time (at most two at any instant, neither containing
	// the other). Tracks that return false allow no overlap at all.
	virtual bool _allows_overlap() const { return false; }

public:
	void set_track_name(const String &p_name);
	String get_track_name() const;

	void set_enabled(bool p_enabled);
	bool is_enabled() const;

	// Returns the index the clip was inserted at, or -1 if it was rejected: null, already here,
	// of a type this track does not accept, or a sub-sequence clip whose sequence holds this
	// track (directly or through other sequences), which would create a cycle.
	int add_clip(const Ref<SequenceClip> &p_clip);
	void remove_clip(int p_index);
	int get_clip_count() const;
	Ref<SequenceClip> get_clip(int p_index) const;

	// Binary search. A clip covers `[start, end)`. Returns -1 if none does; if two clips
	// overlap at the time, returns the later-starting one. Does not allocate.
	int find_clip_at(double p_time) const;
	// Binary search. The last clip that starts at or before `p_time`, whether it still covers
	// the time or has ended, or -1. Since clips never contain one another, no earlier clip ends
	// later. Does not allocate.
	int find_last_started_clip(double p_time) const;

	// Whether a clip spanning `[p_start, p_start + p_duration)` fits in the track. The clip at
	// `p_ignore_index` (the one being moved or trimmed, or -1 for a new clip) is not counted.
	// Touching edges are allowed.
	bool can_place_clip(int p_ignore_index, double p_start, double p_duration) const;

	// Cuts the clip at `p_index` in two at `p_time` and returns the new right half, which is
	// inserted into the track. The left clip keeps its start and gets the shortened duration.
	// Playback is unchanged: the right half's offset is advanced by the time it skipped, and
	// for animation clips the left half's blend_out and the right half's blend_in are set to 0
	// so the weight does not dip at the cut (the left half keeps its blend_in, the right half
	// the original blend_out). That is continuous when the cut is outside the original blend
	// ramps.
	// Returns null and changes nothing if `p_time` is not strictly inside the clip, if either
	// half would be shorter than the minimum duration, or if either half would not be a valid
	// placement (see can_place_clip(): e.g. it would sit inside another clip of the track).
	// To undo, remove the returned clip and restore the left clip's duration and, for animation
	// clips, its blend_out.
	Ref<SequenceClip> split_clip(int p_index, double p_time);

	// Rejected as a whole, keeping the current clips, if one of them would create a cycle (see
	// add_clip()). Null, repeated and wrong-type entries are skipped with an error.
	void set_clips(const TypedArray<SequenceClip> &p_clips);
	TypedArray<SequenceClip> get_clips() const;
};

class SequenceCameraCutTrack : public SequenceTrack {
	GDCLASS(SequenceCameraCutTrack, SequenceTrack);

protected:
	virtual bool _accepts_clip(const Ref<SequenceClip> &p_clip) const override;
};

class SequenceAnimationTrack : public SequenceTrack {
	GDCLASS(SequenceAnimationTrack, SequenceTrack);

	NodePath mixer;

	real_t _get_ramp_in(int p_index, double p_time) const;
	real_t _get_ramp_out(int p_index, double p_time) const;

protected:
	static void _bind_methods();
	virtual bool _accepts_clip(const Ref<SequenceClip> &p_clip) const override;
	virtual bool _allows_overlap() const override { return true; }

public:
	struct ActiveClip {
		int index = -1;
		real_t weight = 0;
	};

	void set_mixer(const NodePath &p_mixer);
	NodePath get_mixer() const;

	// Fills `r_active` with the clips playing at `p_time` and returns how many (0, 1 or 2).
	// With two, `r_active[0]` is the earlier clip and `r_active[1]` the later one, and the
	// weights crossfade linearly over the overlap and sum to exactly 1. A lone clip's weight
	// is `min(ramp_in, ramp_out, 1)`, where a zero blend time means 1. The crossfade replaces
	// the blend of the shared edge only. Does not allocate.
	int get_active_clips(double p_time, ActiveClip r_active[2]) const;
};

class SequenceAudioTrack : public SequenceTrack {
	GDCLASS(SequenceAudioTrack, SequenceTrack);

	NodePath player;

protected:
	static void _bind_methods();
	virtual bool _accepts_clip(const Ref<SequenceClip> &p_clip) const override;

public:
	void set_player(const NodePath &p_player);
	NodePath get_player() const;
};

class SequenceSubSequenceTrack : public SequenceTrack {
	GDCLASS(SequenceSubSequenceTrack, SequenceTrack);

protected:
	virtual bool _accepts_clip(const Ref<SequenceClip> &p_clip) const override;
};

// Holds keyed events instead of clips; the keys are sorted by time (stable for equal times).
class SequenceEventTrack : public SequenceTrack {
	GDCLASS(SequenceEventTrack, SequenceTrack);

	struct Key {
		double time = 0.0;
		StringName name;
		Array args;
	};

	Vector<Key> keys;

	// The form `args` are stored in: a deep copy, read-only at every level (nested arrays and
	// dictionaries too).
	static Array _own_args(const Array &p_args);

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;
	virtual bool _accepts_clip(const Ref<SequenceClip> &p_clip) const override;

public:
	// Returns the index the key was inserted at. The track stores a read-only deep copy of
	// `p_args` (set_keys() too): get_key_args() and the `event` signal hand out that copy.
	int add_key(double p_time, const StringName &p_name, const Array &p_args = Array());
	void remove_key(int p_index);
	int get_key_count() const;
	double get_key_time(int p_index) const;
	StringName get_key_name(int p_index) const;
	Array get_key_args(int p_index) const;

	// Appends the indices of the keys in `(p_from_exclusive, p_to_inclusive]` to `r_keys`
	// (the caller clears it). Binary search for the start; does not allocate by itself.
	void get_keys_in_range(double p_from_exclusive, double p_to_inclusive, LocalVector<int> &r_keys) const;

	// Storage form: an array of dictionaries with "time", "name" and "args".
	void set_keys(const Array &p_keys);
	Array get_keys() const;
};

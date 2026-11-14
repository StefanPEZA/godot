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

#include "core/variant/typed_array.h"

// A lane of clips. The clip list is kept sorted by start time (stable for equal starts);
// the invariant is restored whenever a clip is added, removed or edited, never at
// evaluation time. Emits `changed` once per edit.
class SequenceTrack : public Resource {
	GDCLASS(SequenceTrack, Resource);

	String track_name;
	bool enabled = true;
	Vector<Ref<SequenceClip>> clips;

	void _clip_changed();
	void _sort_clips();

protected:
	static void _bind_methods();

	// Whether this track can hold clips of the given type.
	virtual bool _accepts_clip(const Ref<SequenceClip> &p_clip) const = 0;

public:
	void set_track_name(const String &p_name);
	String get_track_name() const;

	void set_enabled(bool p_enabled);
	bool is_enabled() const;

	// Returns the index the clip was inserted at, or -1 if it was rejected.
	int add_clip(const Ref<SequenceClip> &p_clip);
	void remove_clip(int p_index);
	int get_clip_count() const;
	Ref<SequenceClip> get_clip(int p_index) const;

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

protected:
	static void _bind_methods();
	virtual bool _accepts_clip(const Ref<SequenceClip> &p_clip) const override;

public:
	void set_mixer(const NodePath &p_mixer);
	NodePath get_mixer() const;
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

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;
	virtual bool _accepts_clip(const Ref<SequenceClip> &p_clip) const override;

public:
	// Returns the index the key was inserted at.
	int add_key(double p_time, const StringName &p_name, const Array &p_args = Array());
	void remove_key(int p_index);
	int get_key_count() const;
	double get_key_time(int p_index) const;
	StringName get_key_name(int p_index) const;
	Array get_key_args(int p_index) const;

	// Storage form: an array of dictionaries with "time", "name" and "args".
	void set_keys(const Array &p_keys);
	Array get_keys() const;
};

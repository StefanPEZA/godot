/**************************************************************************/
/*  sequence_clip.h                                                       */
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

#include "core/io/resource.h"
#include "core/string/node_path.h"
#include "core/string/string_name.h"

class AudioStream;
class Sequence;

// A span of time on a track. Times are stored in seconds. Every setter clamps invalid
// values and emits `changed` when the value actually changed, so the owning track can
// restore its sorted order.
class SequenceClip : public Resource {
	GDCLASS(SequenceClip, Resource);

	double start = 0.0;
	double duration = 1.0;

protected:
	static void _bind_methods();

public:
	// The shortest duration a clip can have.
	static constexpr double MIN_DURATION = 0.001;

	void set_start(double p_start);
	double get_start() const;

	void set_duration(double p_duration);
	double get_duration() const;

	double get_end() const;
};

class SequenceCameraCutClip : public SequenceClip {
	GDCLASS(SequenceCameraCutClip, SequenceClip);

	NodePath camera;

protected:
	static void _bind_methods();

public:
	void set_camera(const NodePath &p_camera);
	NodePath get_camera() const;
};

class SequenceAnimationClip : public SequenceClip {
	GDCLASS(SequenceAnimationClip, SequenceClip);

	StringName animation;
	double offset = 0.0;
	double speed = 1.0;
	double blend_in = 0.0;
	double blend_out = 0.0;

protected:
	static void _bind_methods();

public:
	void set_animation(const StringName &p_animation);
	StringName get_animation() const;

	void set_offset(double p_offset);
	double get_offset() const;

	void set_speed(double p_speed);
	double get_speed() const;

	void set_blend_in(double p_blend_in);
	double get_blend_in() const;

	void set_blend_out(double p_blend_out);
	double get_blend_out() const;

	// Position in the source animation at sequence time `p_time`: `offset + (t - start) * speed`.
	// Wraps if the source loops, otherwise clamps to `[0, p_source_length]`.
	double get_local_time(double p_time, double p_source_length, bool p_source_loops) const;
};

class SequenceAudioClip : public SequenceClip {
	GDCLASS(SequenceAudioClip, SequenceClip);

	Ref<AudioStream> stream;
	double offset = 0.0;
	float volume_db = 0.0f;

protected:
	static void _bind_methods();

public:
	void set_stream(const Ref<AudioStream> &p_stream);
	Ref<AudioStream> get_stream() const;

	void set_offset(double p_offset);
	double get_offset() const;

	void set_volume_db(float p_volume_db);
	float get_volume_db() const;

	// Position in the stream at sequence time `p_time`: `offset + (t - start)`.
	double get_local_time(double p_time) const;

	// Out of line: `Ref<AudioStream>` needs the complete type to be destroyed.
	SequenceAudioClip();
	~SequenceAudioClip();
};

class SequenceSubSequenceClip : public SequenceClip {
	GDCLASS(SequenceSubSequenceClip, SequenceClip);

	Ref<Sequence> sequence;
	double offset = 0.0;
	double speed = 1.0;

protected:
	static void _bind_methods();

public:
	// A sequence that plays the sequence holding this clip (directly or through other
	// sequences) is rejected with an error, keeping the current one: it would create a cycle.
	void set_sequence(const Ref<Sequence> &p_sequence);
	Ref<Sequence> get_sequence() const;

	void set_offset(double p_offset);
	double get_offset() const;

	void set_speed(double p_speed);
	double get_speed() const;

	// Position in the sub-sequence at sequence time `p_time`: `offset + (t - start) * speed`.
	double get_local_time(double p_time) const;

	// Out of line: `Ref<Sequence>` needs the complete type to be destroyed, and
	// sequence.h includes this header.
	SequenceSubSequenceClip();
	~SequenceSubSequenceClip();
};

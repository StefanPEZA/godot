/**************************************************************************/
/*  sequence_clip.cpp                                                     */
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

#include "sequence_clip.h"

#include "sequence.h"

#include "core/object/class_db.h"
#include "scene/resources/audio/audio_stream.h"

namespace {

constexpr double MIN_SPEED = 0.001;

// Replaces `r_value` with `p_new_value`; returns whether it actually changed.
bool assign(double &r_value, double p_new_value) {
	if (r_value == p_new_value) {
		return false;
	}
	r_value = p_new_value;
	return true;
}

} // namespace

// SequenceClip

void SequenceClip::set_start(double p_start) {
	if (assign(start, MAX(p_start, 0.0))) {
		emit_changed();
	}
}

double SequenceClip::get_start() const {
	return start;
}

void SequenceClip::set_duration(double p_duration) {
	if (assign(duration, MAX(p_duration, MIN_DURATION))) {
		emit_changed();
	}
}

double SequenceClip::get_duration() const {
	return duration;
}

double SequenceClip::get_end() const {
	return start + duration;
}

void SequenceClip::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_start", "start"), &SequenceClip::set_start);
	ClassDB::bind_method(D_METHOD("get_start"), &SequenceClip::get_start);
	ClassDB::bind_method(D_METHOD("set_duration", "duration"), &SequenceClip::set_duration);
	ClassDB::bind_method(D_METHOD("get_duration"), &SequenceClip::get_duration);
	ClassDB::bind_method(D_METHOD("get_end"), &SequenceClip::get_end);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "start", PROPERTY_HINT_RANGE, "0,3600,0.001,or_greater,suffix:s"), "set_start", "get_start");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "duration", PROPERTY_HINT_RANGE, "0.001,3600,0.001,or_greater,suffix:s"), "set_duration", "get_duration");
}

// SequenceCameraCutClip

void SequenceCameraCutClip::set_camera(const NodePath &p_camera) {
	if (camera == p_camera) {
		return;
	}
	camera = p_camera;
	emit_changed();
}

NodePath SequenceCameraCutClip::get_camera() const {
	return camera;
}

void SequenceCameraCutClip::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_camera", "camera"), &SequenceCameraCutClip::set_camera);
	ClassDB::bind_method(D_METHOD("get_camera"), &SequenceCameraCutClip::get_camera);

	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "camera", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Camera2D,Camera3D"), "set_camera", "get_camera");
}

// SequenceAnimationClip

void SequenceAnimationClip::set_animation(const StringName &p_animation) {
	if (animation == p_animation) {
		return;
	}
	animation = p_animation;
	emit_changed();
}

StringName SequenceAnimationClip::get_animation() const {
	return animation;
}

void SequenceAnimationClip::set_offset(double p_offset) {
	if (assign(offset, MAX(p_offset, 0.0))) {
		emit_changed();
	}
}

double SequenceAnimationClip::get_offset() const {
	return offset;
}

void SequenceAnimationClip::set_speed(double p_speed) {
	if (assign(speed, MAX(p_speed, MIN_SPEED))) {
		emit_changed();
	}
}

double SequenceAnimationClip::get_speed() const {
	return speed;
}

void SequenceAnimationClip::set_blend_in(double p_blend_in) {
	if (assign(blend_in, MAX(p_blend_in, 0.0))) {
		emit_changed();
	}
}

double SequenceAnimationClip::get_blend_in() const {
	return blend_in;
}

void SequenceAnimationClip::set_blend_out(double p_blend_out) {
	if (assign(blend_out, MAX(p_blend_out, 0.0))) {
		emit_changed();
	}
}

double SequenceAnimationClip::get_blend_out() const {
	return blend_out;
}

double SequenceAnimationClip::get_local_time(double p_time, double p_source_length, bool p_source_loops) const {
	const double local = offset + (p_time - get_start()) * speed;
	if (p_source_loops) {
		return p_source_length > 0.0 ? Math::fposmod(local, p_source_length) : 0.0;
	}
	return CLAMP(local, 0.0, MAX(p_source_length, 0.0));
}

void SequenceAnimationClip::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_animation", "animation"), &SequenceAnimationClip::set_animation);
	ClassDB::bind_method(D_METHOD("get_animation"), &SequenceAnimationClip::get_animation);
	ClassDB::bind_method(D_METHOD("set_offset", "offset"), &SequenceAnimationClip::set_offset);
	ClassDB::bind_method(D_METHOD("get_offset"), &SequenceAnimationClip::get_offset);
	ClassDB::bind_method(D_METHOD("set_speed", "speed"), &SequenceAnimationClip::set_speed);
	ClassDB::bind_method(D_METHOD("get_speed"), &SequenceAnimationClip::get_speed);
	ClassDB::bind_method(D_METHOD("set_blend_in", "blend_in"), &SequenceAnimationClip::set_blend_in);
	ClassDB::bind_method(D_METHOD("get_blend_in"), &SequenceAnimationClip::get_blend_in);
	ClassDB::bind_method(D_METHOD("set_blend_out", "blend_out"), &SequenceAnimationClip::set_blend_out);
	ClassDB::bind_method(D_METHOD("get_blend_out"), &SequenceAnimationClip::get_blend_out);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "animation"), "set_animation", "get_animation");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "offset", PROPERTY_HINT_RANGE, "0,3600,0.001,or_greater,suffix:s"), "set_offset", "get_offset");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed", PROPERTY_HINT_RANGE, "0.001,16,0.001,or_greater"), "set_speed", "get_speed");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "blend_in", PROPERTY_HINT_RANGE, "0,3600,0.001,or_greater,suffix:s"), "set_blend_in", "get_blend_in");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "blend_out", PROPERTY_HINT_RANGE, "0,3600,0.001,or_greater,suffix:s"), "set_blend_out", "get_blend_out");
}

// SequenceAudioClip

void SequenceAudioClip::set_stream(const Ref<AudioStream> &p_stream) {
	if (stream == p_stream) {
		return;
	}
	stream = p_stream;
	emit_changed();
}

Ref<AudioStream> SequenceAudioClip::get_stream() const {
	return stream;
}

void SequenceAudioClip::set_offset(double p_offset) {
	if (assign(offset, MAX(p_offset, 0.0))) {
		emit_changed();
	}
}

double SequenceAudioClip::get_offset() const {
	return offset;
}

void SequenceAudioClip::set_volume_db(float p_volume_db) {
	if (volume_db == p_volume_db) {
		return;
	}
	volume_db = p_volume_db;
	emit_changed();
}

float SequenceAudioClip::get_volume_db() const {
	return volume_db;
}

double SequenceAudioClip::get_local_time(double p_time) const {
	return offset + (p_time - get_start());
}

void SequenceAudioClip::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_stream", "stream"), &SequenceAudioClip::set_stream);
	ClassDB::bind_method(D_METHOD("get_stream"), &SequenceAudioClip::get_stream);
	ClassDB::bind_method(D_METHOD("set_offset", "offset"), &SequenceAudioClip::set_offset);
	ClassDB::bind_method(D_METHOD("get_offset"), &SequenceAudioClip::get_offset);
	ClassDB::bind_method(D_METHOD("set_volume_db", "volume_db"), &SequenceAudioClip::set_volume_db);
	ClassDB::bind_method(D_METHOD("get_volume_db"), &SequenceAudioClip::get_volume_db);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "stream", PROPERTY_HINT_RESOURCE_TYPE, "AudioStream"), "set_stream", "get_stream");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "offset", PROPERTY_HINT_RANGE, "0,3600,0.001,or_greater,suffix:s"), "set_offset", "get_offset");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume_db", PROPERTY_HINT_RANGE, "-80,24,0.01,suffix:dB"), "set_volume_db", "get_volume_db");
}

SequenceAudioClip::SequenceAudioClip() {}

SequenceAudioClip::~SequenceAudioClip() {}

// SequenceSubSequenceClip

void SequenceSubSequenceClip::set_sequence(const Ref<Sequence> &p_sequence) {
	if (sequence == p_sequence) {
		return;
	}
	// The clip is reachable from the new sequence if that sequence plays, directly or through
	// other sequences, the sequence holding this clip.
	ERR_FAIL_COND_MSG(p_sequence.is_valid() && p_sequence->can_reach_clip(this), "Cannot assign a sequence that plays this clip's own sequence (directly or through other sequences): it would create a cycle.");
	sequence = p_sequence;
	emit_changed();
}

Ref<Sequence> SequenceSubSequenceClip::get_sequence() const {
	return sequence;
}

void SequenceSubSequenceClip::set_offset(double p_offset) {
	if (assign(offset, MAX(p_offset, 0.0))) {
		emit_changed();
	}
}

double SequenceSubSequenceClip::get_offset() const {
	return offset;
}

void SequenceSubSequenceClip::set_speed(double p_speed) {
	if (assign(speed, MAX(p_speed, MIN_SPEED))) {
		emit_changed();
	}
}

double SequenceSubSequenceClip::get_speed() const {
	return speed;
}

double SequenceSubSequenceClip::get_local_time(double p_time) const {
	return offset + (p_time - get_start()) * speed;
}

void SequenceSubSequenceClip::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_sequence", "sequence"), &SequenceSubSequenceClip::set_sequence);
	ClassDB::bind_method(D_METHOD("get_sequence"), &SequenceSubSequenceClip::get_sequence);
	ClassDB::bind_method(D_METHOD("set_offset", "offset"), &SequenceSubSequenceClip::set_offset);
	ClassDB::bind_method(D_METHOD("get_offset"), &SequenceSubSequenceClip::get_offset);
	ClassDB::bind_method(D_METHOD("set_speed", "speed"), &SequenceSubSequenceClip::set_speed);
	ClassDB::bind_method(D_METHOD("get_speed"), &SequenceSubSequenceClip::get_speed);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "sequence", PROPERTY_HINT_RESOURCE_TYPE, "Sequence"), "set_sequence", "get_sequence");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "offset", PROPERTY_HINT_RANGE, "0,3600,0.001,or_greater,suffix:s"), "set_offset", "get_offset");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed", PROPERTY_HINT_RANGE, "0.001,16,0.001,or_greater"), "set_speed", "get_speed");
}

SequenceSubSequenceClip::SequenceSubSequenceClip() {}

SequenceSubSequenceClip::~SequenceSubSequenceClip() {}

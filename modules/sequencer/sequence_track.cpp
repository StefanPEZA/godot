/**************************************************************************/
/*  sequence_track.cpp                                                    */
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

#include "sequence_track.h"

#include "sequence.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

// SequenceTrack

bool SequenceTrack::_closes_cycle(const SequenceClip *p_clip) const {
	const SequenceSubSequenceClip *sub_clip = Object::cast_to<SequenceSubSequenceClip>(p_clip);
	return sub_clip && sub_clip->get_sequence().is_valid() && sub_clip->get_sequence()->can_reach_track(this);
}

void SequenceTrack::_clip_changed() {
	_sort_clips();
	emit_changed();
}

// Stable insertion sort: the list is already sorted except for (at most) the edited clip.
void SequenceTrack::_sort_clips() {
	Ref<SequenceClip> *ptr = clips.ptrw();
	for (int i = 1; i < clips.size(); i++) {
		Ref<SequenceClip> clip = ptr[i];
		const double start = clip->get_start();
		int j = i;
		while (j > 0 && ptr[j - 1]->get_start() > start) {
			ptr[j] = ptr[j - 1];
			j--;
		}
		ptr[j] = clip;
	}
}

void SequenceTrack::set_track_name(const String &p_name) {
	if (track_name == p_name) {
		return;
	}
	track_name = p_name;
	emit_changed();
}

String SequenceTrack::get_track_name() const {
	return track_name;
}

void SequenceTrack::set_enabled(bool p_enabled) {
	if (enabled == p_enabled) {
		return;
	}
	enabled = p_enabled;
	emit_changed();
}

bool SequenceTrack::is_enabled() const {
	return enabled;
}

int SequenceTrack::add_clip(const Ref<SequenceClip> &p_clip) {
	ERR_FAIL_COND_V(p_clip.is_null(), -1);
	ERR_FAIL_COND_V_MSG(!_accepts_clip(p_clip), -1, vformat("%s does not accept clips of type %s.", get_class(), p_clip->get_class()));
	ERR_FAIL_COND_V_MSG(clips.has(p_clip), -1, "The clip is already in this track.");
	ERR_FAIL_COND_V_MSG(_closes_cycle(p_clip.ptr()), -1, "Cannot add a sub-sequence clip whose sequence plays this track's sequence (directly or through other sequences): it would create a cycle.");

	// Insert after every clip that starts at or before the new one (stable for equal starts).
	const double start = p_clip->get_start();
	int index = clips.size();
	while (index > 0 && clips[index - 1]->get_start() > start) {
		index--;
	}
	clips.insert(index, p_clip);
	p_clip->connect_changed(callable_mp(this, &SequenceTrack::_clip_changed));
	emit_changed();
	return index;
}

void SequenceTrack::remove_clip(int p_index) {
	ERR_FAIL_INDEX(p_index, clips.size());
	clips[p_index]->disconnect_changed(callable_mp(this, &SequenceTrack::_clip_changed));
	clips.remove_at(p_index);
	emit_changed();
}

int SequenceTrack::get_clip_count() const {
	return clips.size();
}

Ref<SequenceClip> SequenceTrack::get_clip(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, clips.size(), Ref<SequenceClip>());
	return clips[p_index];
}

int SequenceTrack::find_last_started_clip(double p_time) const {
	int low = 0;
	int high = clips.size();
	while (low < high) {
		const int mid = low + (high - low) / 2;
		if (clips[mid]->get_start() <= p_time) {
			low = mid + 1;
		} else {
			high = mid;
		}
	}
	return low - 1;
}

int SequenceTrack::find_clip_at(double p_time) const {
	const int index = find_last_started_clip(p_time);
	// Overlapping clips never contain one another, so no earlier clip can outlast this one.
	if (index >= 0 && p_time < clips[index]->get_end()) {
		return index;
	}
	return -1;
}

bool SequenceTrack::can_place_clip(int p_ignore_index, double p_start, double p_duration) const {
	if (p_duration < SequenceClip::MIN_DURATION) {
		return false;
	}
	const double end = p_start + p_duration;
	const bool allows_overlap = _allows_overlap();

	for (int i = 0; i < clips.size(); i++) {
		if (i == p_ignore_index) {
			continue;
		}
		const double other_start = clips[i]->get_start();
		const double other_end = clips[i]->get_end();
		if (p_start >= other_end || other_start >= end) {
			continue; // Disjoint (half-open intervals, touching edges are fine).
		}
		if (!allows_overlap) {
			return false;
		}
		if ((p_start <= other_start && end >= other_end) || (other_start <= p_start && other_end >= end)) {
			return false; // One clip would contain the other.
		}
	}
	if (!allows_overlap) {
		return true;
	}

	// At most two clips at any instant: the count can only peak where a clip starts.
	// Probe 0 is the start of the new clip, probe `i + 1` the start of clip `i`.
	for (int probe = 0; probe <= clips.size(); probe++) {
		if (probe > 0 && probe - 1 == p_ignore_index) {
			continue;
		}
		const double time = probe == 0 ? p_start : clips[probe - 1]->get_start();
		if (time < p_start || time >= end) {
			continue;
		}
		int count = 1; // The new clip.
		for (int i = 0; i < clips.size(); i++) {
			if (i != p_ignore_index && clips[i]->get_start() <= time && time < clips[i]->get_end()) {
				count++;
			}
		}
		if (count > 2) {
			return false;
		}
	}
	return true;
}

Ref<SequenceClip> SequenceTrack::split_clip(int p_index, double p_time) {
	ERR_FAIL_INDEX_V(p_index, clips.size(), Ref<SequenceClip>());
	Ref<SequenceClip> left = clips[p_index];

	const double old_start = left->get_start();
	const double old_end = left->get_end();
	const double left_duration = p_time - old_start;
	const double right_duration = old_end - p_time;
	if (left_duration < SequenceClip::MIN_DURATION || right_duration < SequenceClip::MIN_DURATION) {
		return Ref<SequenceClip>();
	}
	// Both halves must be valid placements: no half may contain, or sit inside, another clip.
	if (!can_place_clip(p_index, old_start, left_duration) || !can_place_clip(p_index, p_time, right_duration)) {
		return Ref<SequenceClip>();
	}

	Ref<SequenceClip> right = left->duplicate();
	ERR_FAIL_COND_V(right.is_null(), Ref<SequenceClip>());
	right->set_start(p_time);
	right->set_duration(right_duration);

	// Advance the right half's source position by the time it skipped.
	if (SequenceAnimationClip *animation = Object::cast_to<SequenceAnimationClip>(right.ptr())) {
		animation->set_offset(animation->get_offset() + left_duration * animation->get_speed());
		// The cut itself must not fade: the right half starts at full weight.
		animation->set_blend_in(0.0);
	} else if (SequenceSubSequenceClip *sub = Object::cast_to<SequenceSubSequenceClip>(right.ptr())) {
		sub->set_offset(sub->get_offset() + left_duration * sub->get_speed());
	} else if (SequenceAudioClip *audio = Object::cast_to<SequenceAudioClip>(right.ptr())) {
		audio->set_offset(audio->get_offset() + left_duration);
	}

	// Shorten the left clip without the per-clip re-sort and `changed`: its start is unchanged,
	// and add_clip() below emits `changed` once for the whole edit.
	const Callable on_changed = callable_mp(this, &SequenceTrack::_clip_changed);
	left->disconnect_changed(on_changed);
	left->set_duration(left_duration);
	if (SequenceAnimationClip *left_animation = Object::cast_to<SequenceAnimationClip>(left.ptr())) {
		left_animation->set_blend_out(0.0); // The left half ends at full weight.
	}
	left->connect_changed(on_changed);
	add_clip(right); // Cannot be rejected: the duplicate has the same type as a clip already here.
	return right;
}

void SequenceTrack::set_clips(const TypedArray<SequenceClip> &p_clips) {
	// Checked before anything changes, so a refused list keeps the current clips (as the
	// Inspector expects when it assigns an edited copy).
	for (int i = 0; i < p_clips.size(); i++) {
		const Ref<SequenceClip> clip = p_clips[i];
		ERR_FAIL_COND_MSG(clip.is_valid() && _closes_cycle(clip.ptr()), vformat("Cannot set the clips: the sequence of clip %d plays this track's sequence (directly or through other sequences), which would create a cycle.", i));
	}

	for (const Ref<SequenceClip> &clip : clips) {
		clip->disconnect_changed(callable_mp(this, &SequenceTrack::_clip_changed));
	}
	clips.clear();

	for (int i = 0; i < p_clips.size(); i++) {
		Ref<SequenceClip> clip = p_clips[i];
		ERR_CONTINUE(clip.is_null());
		ERR_CONTINUE_MSG(!_accepts_clip(clip), vformat("%s does not accept clips of type %s.", get_class(), clip->get_class()));
		ERR_CONTINUE_MSG(clips.has(clip), "The clip is already in this track.");
		clips.push_back(clip);
		clip->connect_changed(callable_mp(this, &SequenceTrack::_clip_changed));
	}
	_sort_clips();
	emit_changed();
}

TypedArray<SequenceClip> SequenceTrack::get_clips() const {
	TypedArray<SequenceClip> ret;
	ret.resize(clips.size());
	for (int i = 0; i < clips.size(); i++) {
		ret[i] = clips[i];
	}
	return ret;
}

void SequenceTrack::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_track_name", "name"), &SequenceTrack::set_track_name);
	ClassDB::bind_method(D_METHOD("get_track_name"), &SequenceTrack::get_track_name);
	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &SequenceTrack::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &SequenceTrack::is_enabled);
	ClassDB::bind_method(D_METHOD("add_clip", "clip"), &SequenceTrack::add_clip);
	ClassDB::bind_method(D_METHOD("remove_clip", "index"), &SequenceTrack::remove_clip);
	ClassDB::bind_method(D_METHOD("get_clip_count"), &SequenceTrack::get_clip_count);
	ClassDB::bind_method(D_METHOD("get_clip", "index"), &SequenceTrack::get_clip);
	ClassDB::bind_method(D_METHOD("set_clips", "clips"), &SequenceTrack::set_clips);
	ClassDB::bind_method(D_METHOD("get_clips"), &SequenceTrack::get_clips);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "track_name"), "set_track_name", "get_track_name");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "clips", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("SequenceClip")), "set_clips", "get_clips");
}

// SequenceCameraCutTrack

bool SequenceCameraCutTrack::_accepts_clip(const Ref<SequenceClip> &p_clip) const {
	return Object::cast_to<SequenceCameraCutClip>(p_clip.ptr()) != nullptr;
}

// SequenceAnimationTrack

bool SequenceAnimationTrack::_accepts_clip(const Ref<SequenceClip> &p_clip) const {
	return Object::cast_to<SequenceAnimationClip>(p_clip.ptr()) != nullptr;
}

void SequenceAnimationTrack::set_mixer(const NodePath &p_mixer) {
	if (mixer == p_mixer) {
		return;
	}
	mixer = p_mixer;
	emit_changed();
}

NodePath SequenceAnimationTrack::get_mixer() const {
	return mixer;
}

// The ramp-in of a clip is replaced by the crossfade if an earlier clip overlaps its start.
real_t SequenceAnimationTrack::_get_ramp_in(int p_index, double p_time) const {
	const SequenceAnimationClip *clip = static_cast<const SequenceAnimationClip *>(clips[p_index].ptr());
	if (p_index > 0 && clips[p_index - 1]->get_end() > clip->get_start()) {
		return real_t(1);
	}
	const double blend = clip->get_blend_in();
	return blend > 0.0 ? real_t(MIN((p_time - clip->get_start()) / blend, 1.0)) : real_t(1);
}

// The ramp-out of a clip is replaced by the crossfade if a later clip overlaps its end.
real_t SequenceAnimationTrack::_get_ramp_out(int p_index, double p_time) const {
	const SequenceAnimationClip *clip = static_cast<const SequenceAnimationClip *>(clips[p_index].ptr());
	if (p_index + 1 < clips.size() && clips[p_index + 1]->get_start() < clip->get_end()) {
		return real_t(1);
	}
	const double blend = clip->get_blend_out();
	return blend > 0.0 ? real_t(MIN((clip->get_end() - p_time) / blend, 1.0)) : real_t(1);
}

int SequenceAnimationTrack::get_active_clips(double p_time, ActiveClip r_active[2]) const {
	const int later = find_clip_at(p_time);
	if (later < 0) {
		return 0;
	}

	const int earlier = later - 1;
	if (earlier >= 0 && clips[earlier]->get_end() > p_time) {
		// Crossfade over the overlap. The later clip fades in, the earlier one is its complement.
		const double overlap = clips[earlier]->get_end() - clips[later]->get_start();
		const real_t fade = real_t(CLAMP((p_time - clips[later]->get_start()) / overlap, 0.0, 1.0));
		// The outer edges still apply: the earlier clip's own ramp-in, the later clip's own ramp-out.
		r_active[0].index = earlier;
		r_active[0].weight = MIN(real_t(1) - fade, _get_ramp_in(earlier, p_time));
		r_active[1].index = later;
		r_active[1].weight = MIN(fade, _get_ramp_out(later, p_time));
		return 2;
	}

	r_active[0].index = later;
	r_active[0].weight = MIN(_get_ramp_in(later, p_time), _get_ramp_out(later, p_time));
	return 1;
}

void SequenceAnimationTrack::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_mixer", "mixer"), &SequenceAnimationTrack::set_mixer);
	ClassDB::bind_method(D_METHOD("get_mixer"), &SequenceAnimationTrack::get_mixer);

	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "mixer", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "AnimationMixer"), "set_mixer", "get_mixer");
}

// SequenceAudioTrack

bool SequenceAudioTrack::_accepts_clip(const Ref<SequenceClip> &p_clip) const {
	return Object::cast_to<SequenceAudioClip>(p_clip.ptr()) != nullptr;
}

void SequenceAudioTrack::set_player(const NodePath &p_player) {
	if (player == p_player) {
		return;
	}
	player = p_player;
	emit_changed();
}

NodePath SequenceAudioTrack::get_player() const {
	return player;
}

void SequenceAudioTrack::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_player", "player"), &SequenceAudioTrack::set_player);
	ClassDB::bind_method(D_METHOD("get_player"), &SequenceAudioTrack::get_player);

	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "player", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "AudioStreamPlayer,AudioStreamPlayer2D,AudioStreamPlayer3D"), "set_player", "get_player");
}

// SequenceSubSequenceTrack

bool SequenceSubSequenceTrack::_accepts_clip(const Ref<SequenceClip> &p_clip) const {
	return Object::cast_to<SequenceSubSequenceClip>(p_clip.ptr()) != nullptr;
}

// SequenceEventTrack

bool SequenceEventTrack::_accepts_clip(const Ref<SequenceClip> &p_clip) const {
	return false;
}

// Makes the arrays and dictionaries in `p_value` read-only, nested ones included. `p_depth`
// bounds a pathological nesting (Array::duplicate() bounds it the same way).
static void _make_read_only_deep(const Variant &p_value, int p_depth = 0) {
	if (p_depth > 64) {
		return;
	}
	if (p_value.get_type() == Variant::ARRAY) {
		Array array = p_value; // Shares the data: the original becomes read-only.
		for (int i = 0; i < array.size(); i++) {
			_make_read_only_deep(array[i], p_depth + 1);
		}
		array.make_read_only();
	} else if (p_value.get_type() == Variant::DICTIONARY) {
		Dictionary dictionary = p_value;
		const Array keys = dictionary.keys();
		const Array values = dictionary.values();
		for (int i = 0; i < keys.size(); i++) {
			_make_read_only_deep(keys[i], p_depth + 1);
			_make_read_only_deep(values[i], p_depth + 1);
		}
		dictionary.make_read_only();
	}
}

Array SequenceEventTrack::_own_args(const Array &p_args) {
	// A deep copy, so nothing outside the track (the caller, the Inspector, the undo history)
	// shares it; read-only down to the nested arrays and dictionaries, so a handler of
	// SequencePlayer's `event` cannot change it either. The copy is made here, at edit time, so
	// emitting the stored array allocates nothing.
	const Array args = p_args.duplicate(true);
	_make_read_only_deep(args);
	return args;
}

int SequenceEventTrack::add_key(double p_time, const StringName &p_name, const Array &p_args) {
	Key key;
	key.time = MAX(p_time, 0.0);
	key.name = p_name;
	key.args = _own_args(p_args);

	// Insert after every key at or before the new time (stable for equal times).
	int index = keys.size();
	while (index > 0 && keys[index - 1].time > key.time) {
		index--;
	}
	keys.insert(index, key);
	emit_changed();
	return index;
}

void SequenceEventTrack::remove_key(int p_index) {
	ERR_FAIL_INDEX(p_index, keys.size());
	keys.remove_at(p_index);
	emit_changed();
}

int SequenceEventTrack::get_key_count() const {
	return keys.size();
}

double SequenceEventTrack::get_key_time(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, keys.size(), 0.0);
	return keys[p_index].time;
}

StringName SequenceEventTrack::get_key_name(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, keys.size(), StringName());
	return keys[p_index].name;
}

Array SequenceEventTrack::get_key_args(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, keys.size(), Array());
	return keys[p_index].args;
}

void SequenceEventTrack::get_keys_in_range(double p_from_exclusive, double p_to_inclusive, LocalVector<int> &r_keys) const {
	// Find the first key strictly after `p_from_exclusive`.
	int low = 0;
	int high = keys.size();
	while (low < high) {
		const int mid = low + (high - low) / 2;
		if (keys[mid].time <= p_from_exclusive) {
			low = mid + 1;
		} else {
			high = mid;
		}
	}
	for (int i = low; i < keys.size() && keys[i].time <= p_to_inclusive; i++) {
		r_keys.push_back(i);
	}
}

void SequenceEventTrack::set_keys(const Array &p_keys) {
	keys.clear();
	for (int i = 0; i < p_keys.size(); i++) {
		ERR_CONTINUE_MSG(p_keys[i].get_type() != Variant::DICTIONARY, "Event keys must be dictionaries.");
		const Dictionary dict = p_keys[i];

		Key key;
		key.time = MAX(double(dict.get("time", 0.0)), 0.0);
		key.name = dict.get("name", StringName());
		const Variant args = dict.get("args", Array());
		key.args = _own_args(args.get_type() == Variant::ARRAY ? Array(args) : Array());

		int index = keys.size();
		while (index > 0 && keys[index - 1].time > key.time) {
			index--;
		}
		keys.insert(index, key);
	}
	emit_changed();
}

Array SequenceEventTrack::get_keys() const {
	Array ret;
	ret.resize(keys.size());
	for (int i = 0; i < keys.size(); i++) {
		Dictionary dict;
		dict["time"] = keys[i].time;
		dict["name"] = keys[i].name;
		dict["args"] = keys[i].args;
		ret[i] = dict;
	}
	return ret;
}

void SequenceEventTrack::_validate_property(PropertyInfo &p_property) const {
	// An event track holds keys, not clips.
	if (p_property.name == "clips") {
		p_property.usage = PROPERTY_USAGE_NONE;
	}
}

void SequenceEventTrack::_bind_methods() {
	ClassDB::bind_method(D_METHOD("add_key", "time", "name", "args"), &SequenceEventTrack::add_key, DEFVAL(Array()));
	ClassDB::bind_method(D_METHOD("remove_key", "index"), &SequenceEventTrack::remove_key);
	ClassDB::bind_method(D_METHOD("get_key_count"), &SequenceEventTrack::get_key_count);
	ClassDB::bind_method(D_METHOD("get_key_time", "index"), &SequenceEventTrack::get_key_time);
	ClassDB::bind_method(D_METHOD("get_key_name", "index"), &SequenceEventTrack::get_key_name);
	ClassDB::bind_method(D_METHOD("get_key_args", "index"), &SequenceEventTrack::get_key_args);
	ClassDB::bind_method(D_METHOD("set_keys", "keys"), &SequenceEventTrack::set_keys);
	ClassDB::bind_method(D_METHOD("get_keys"), &SequenceEventTrack::get_keys);

	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "keys"), "set_keys", "get_keys");
}

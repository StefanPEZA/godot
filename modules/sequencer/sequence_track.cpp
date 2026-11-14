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

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

// SequenceTrack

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

void SequenceTrack::set_clips(const TypedArray<SequenceClip> &p_clips) {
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

int SequenceEventTrack::add_key(double p_time, const StringName &p_name, const Array &p_args) {
	Key key;
	key.time = MAX(p_time, 0.0);
	key.name = p_name;
	key.args = p_args;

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

void SequenceEventTrack::set_keys(const Array &p_keys) {
	keys.clear();
	for (int i = 0; i < p_keys.size(); i++) {
		ERR_CONTINUE_MSG(p_keys[i].get_type() != Variant::DICTIONARY, "Event keys must be dictionaries.");
		const Dictionary dict = p_keys[i];

		Key key;
		key.time = MAX(double(dict.get("time", 0.0)), 0.0);
		key.name = dict.get("name", StringName());
		const Variant args = dict.get("args", Array());
		if (args.get_type() == Variant::ARRAY) {
			key.args = args;
		}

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

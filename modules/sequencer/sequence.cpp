/**************************************************************************/
/*  sequence.cpp                                                          */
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

#include "sequence.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/hash_set.h"

namespace {

constexpr double MIN_LENGTH = 0.001;
constexpr double MIN_FRAME_RATE = 1.0;

// Depth-first search through the sub-sequence clips. `r_path` holds the sequences on the
// current path, `r_done` the ones already fully explored without finding a cycle.
bool find_cycle(const Sequence *p_sequence, HashSet<const Sequence *> &r_path, HashSet<const Sequence *> &r_done) {
	if (r_path.has(p_sequence)) {
		return true;
	}
	if (r_done.has(p_sequence)) {
		return false;
	}
	r_path.insert(p_sequence);
	for (int i = 0; i < p_sequence->get_track_count(); i++) {
		const Ref<SequenceTrack> track = p_sequence->get_track(i);
		for (int j = 0; j < track->get_clip_count(); j++) {
			const SequenceSubSequenceClip *clip = Object::cast_to<SequenceSubSequenceClip>(track->get_clip(j).ptr());
			if (clip && clip->get_sequence().is_valid() && find_cycle(clip->get_sequence().ptr(), r_path, r_done)) {
				return true;
			}
		}
	}
	r_path.erase(p_sequence);
	r_done.insert(p_sequence);
	return false;
}

// What reach() looks for; null members never match.
struct ReachTarget {
	const Sequence *sequence = nullptr;
	const SequenceTrack *track = nullptr;
	const SequenceClip *clip = nullptr;
};

// Depth-first search from `p_from` through the sub-sequence clips. `r_visited` makes it end on
// a cycle.
bool reach(const Sequence *p_from, const ReachTarget &p_target, HashSet<const Sequence *> &r_visited) {
	if (p_from == p_target.sequence) {
		return true;
	}
	if (r_visited.has(p_from)) {
		return false;
	}
	r_visited.insert(p_from);
	for (int i = 0; i < p_from->get_track_count(); i++) {
		const Ref<SequenceTrack> track = p_from->get_track(i);
		if (track.is_null()) {
			continue;
		}
		if (track.ptr() == p_target.track) {
			return true;
		}
		for (int j = 0; j < track->get_clip_count(); j++) {
			const Ref<SequenceClip> clip = track->get_clip(j);
			if (clip.ptr() == p_target.clip) {
				return true;
			}
			const SequenceSubSequenceClip *sub_clip = Object::cast_to<SequenceSubSequenceClip>(clip.ptr());
			if (sub_clip && sub_clip->get_sequence().is_valid() && reach(sub_clip->get_sequence().ptr(), p_target, r_visited)) {
				return true;
			}
		}
	}
	return false;
}

} // namespace

void Sequence::_track_changed() {
	emit_changed();
}

void Sequence::set_length(double p_length) {
	p_length = MAX(p_length, MIN_LENGTH);
	if (length == p_length) {
		return;
	}
	length = p_length;
	emit_changed();
}

double Sequence::get_length() const {
	return length;
}

void Sequence::set_frame_rate(double p_frame_rate) {
	p_frame_rate = MAX(p_frame_rate, MIN_FRAME_RATE);
	if (frame_rate == p_frame_rate) {
		return;
	}
	frame_rate = p_frame_rate;
	emit_changed();
}

double Sequence::get_frame_rate() const {
	return frame_rate;
}

double Sequence::snap_time(double p_time) const {
	return Math::round(p_time * frame_rate) / frame_rate;
}

bool Sequence::has_cycle() const {
	HashSet<const Sequence *> path;
	HashSet<const Sequence *> done;
	return find_cycle(this, path, done);
}

bool Sequence::can_reach_sequence(const Sequence *p_sequence) const {
	ReachTarget target;
	target.sequence = p_sequence;
	HashSet<const Sequence *> visited;
	return reach(this, target, visited);
}

bool Sequence::can_reach_track(const SequenceTrack *p_track) const {
	ReachTarget target;
	target.track = p_track;
	HashSet<const Sequence *> visited;
	return reach(this, target, visited);
}

bool Sequence::can_reach_clip(const SequenceClip *p_clip) const {
	ReachTarget target;
	target.clip = p_clip;
	HashSet<const Sequence *> visited;
	return reach(this, target, visited);
}

bool Sequence::_closes_cycle(const SequenceTrack *p_track) const {
	for (int i = 0; i < p_track->get_clip_count(); i++) {
		const Ref<SequenceClip> clip = p_track->get_clip(i);
		const SequenceSubSequenceClip *sub_clip = Object::cast_to<SequenceSubSequenceClip>(clip.ptr());
		if (sub_clip && sub_clip->get_sequence().is_valid() && sub_clip->get_sequence()->can_reach_sequence(this)) {
			return true;
		}
	}
	return false;
}

void Sequence::add_track(const Ref<SequenceTrack> &p_track, int p_position) {
	ERR_FAIL_COND(p_track.is_null());
	ERR_FAIL_COND_MSG(tracks.has(p_track), "The track is already in this sequence.");
	ERR_FAIL_COND(p_position < -1 || p_position > tracks.size());
	ERR_FAIL_COND_MSG(_closes_cycle(p_track.ptr()), "Cannot add a track whose sub-sequence clips play this sequence (directly or through other sequences): it would create a cycle.");

	if (p_position == -1) {
		p_position = tracks.size();
	}
	tracks.insert(p_position, p_track);
	p_track->connect_changed(callable_mp(this, &Sequence::_track_changed));
	emit_changed();
}

void Sequence::remove_track(int p_index) {
	ERR_FAIL_INDEX(p_index, tracks.size());
	tracks[p_index]->disconnect_changed(callable_mp(this, &Sequence::_track_changed));
	tracks.remove_at(p_index);
	emit_changed();
}

void Sequence::move_track(int p_from, int p_to) {
	ERR_FAIL_INDEX(p_from, tracks.size());
	ERR_FAIL_INDEX(p_to, tracks.size());
	if (p_from == p_to) {
		return;
	}
	Ref<SequenceTrack> track = tracks[p_from];
	tracks.remove_at(p_from);
	tracks.insert(p_to, track);
	emit_changed();
}

int Sequence::get_track_count() const {
	return tracks.size();
}

Ref<SequenceTrack> Sequence::get_track(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, tracks.size(), Ref<SequenceTrack>());
	return tracks[p_index];
}

void Sequence::set_tracks(const TypedArray<SequenceTrack> &p_tracks) {
	// Checked before anything changes, so a refused list keeps the current tracks (as the
	// Inspector expects when it assigns an edited copy).
	for (int i = 0; i < p_tracks.size(); i++) {
		const Ref<SequenceTrack> track = p_tracks[i];
		ERR_FAIL_COND_MSG(track.is_valid() && _closes_cycle(track.ptr()), vformat("Cannot set the tracks: the sub-sequence clips of track %d play this sequence (directly or through other sequences), which would create a cycle.", i));
	}

	for (const Ref<SequenceTrack> &track : tracks) {
		track->disconnect_changed(callable_mp(this, &Sequence::_track_changed));
	}
	tracks.clear();

	for (int i = 0; i < p_tracks.size(); i++) {
		Ref<SequenceTrack> track = p_tracks[i];
		ERR_CONTINUE(track.is_null());
		ERR_CONTINUE_MSG(tracks.has(track), "The track is already in this sequence.");
		tracks.push_back(track);
		track->connect_changed(callable_mp(this, &Sequence::_track_changed));
	}
	emit_changed();
}

TypedArray<SequenceTrack> Sequence::get_tracks() const {
	TypedArray<SequenceTrack> ret;
	ret.resize(tracks.size());
	for (int i = 0; i < tracks.size(); i++) {
		ret[i] = tracks[i];
	}
	return ret;
}

void Sequence::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_length", "length"), &Sequence::set_length);
	ClassDB::bind_method(D_METHOD("get_length"), &Sequence::get_length);
	ClassDB::bind_method(D_METHOD("set_frame_rate", "frame_rate"), &Sequence::set_frame_rate);
	ClassDB::bind_method(D_METHOD("get_frame_rate"), &Sequence::get_frame_rate);
	ClassDB::bind_method(D_METHOD("add_track", "track", "position"), &Sequence::add_track, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("remove_track", "index"), &Sequence::remove_track);
	ClassDB::bind_method(D_METHOD("move_track", "from", "to"), &Sequence::move_track);
	ClassDB::bind_method(D_METHOD("get_track_count"), &Sequence::get_track_count);
	ClassDB::bind_method(D_METHOD("get_track", "index"), &Sequence::get_track);
	ClassDB::bind_method(D_METHOD("set_tracks", "tracks"), &Sequence::set_tracks);
	ClassDB::bind_method(D_METHOD("get_tracks"), &Sequence::get_tracks);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "length", PROPERTY_HINT_RANGE, "0.001,3600,0.001,or_greater,suffix:s"), "set_length", "get_length");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "frame_rate", PROPERTY_HINT_RANGE, "1,240,0.001,or_greater,suffix:fps"), "set_frame_rate", "get_frame_rate");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "tracks", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("SequenceTrack")), "set_tracks", "get_tracks");
}

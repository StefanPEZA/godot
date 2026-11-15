/**************************************************************************/
/*  motion_matching_playback.cpp                                          */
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

#include "motion_matching_playback.h"

#include "core/math/math_funcs.h"
#include "core/object/class_db.h"

bool AnimationNodeMotionMatchingPlayback::_is_fully_faded(int p_index, double p_blend_time) const {
	return p_index == 0 || p_blend_time <= 0.0 || entries[p_index].fade_elapsed >= p_blend_time;
}

float AnimationNodeMotionMatchingPlayback::_get_fade(int p_index, double p_blend_time) const {
	if (_is_fully_faded(p_index, p_blend_time)) {
		return 1.0f;
	}
	return Math::smoothstep(0.0f, 1.0f, (float)(entries[p_index].fade_elapsed / p_blend_time));
}

void AnimationNodeMotionMatchingPlayback::reset() {
	entries.clear();
	time_since_search = 0.0;
	search_requested = false;
}

bool AnimationNodeMotionMatchingPlayback::is_empty() const {
	return entries.is_empty();
}

void AnimationNodeMotionMatchingPlayback::push(int p_clip, const StringName &p_animation, double p_time) {
	if (entries.size() >= MAX_ENTRIES) {
		entries.remove_at(0);
	}
	Entry entry;
	entry.clip = p_clip;
	entry.animation = p_animation;
	entry.time = p_time;
	entries.push_back(entry);
}

void AnimationNodeMotionMatchingPlayback::mark_end_search_done() {
	if (!entries.is_empty()) {
		entries[entries.size() - 1].end_search_done = true;
	}
}

void AnimationNodeMotionMatchingPlayback::advance(double p_delta, const MotionMatchingDatabase &p_database, double p_blend_time) {
	const double delta = Math::is_finite(p_delta) && p_delta > 0.0 ? p_delta : 0.0; // Also turns NaN into 0.
	time_since_search += delta;

	for (Entry &entry : entries) {
		entry.wrapped = false;
		entry.last_delta = 0.0;
		entry.fade_elapsed += delta;

		const double start = entry.time;
		if (entry.clip < 0 || entry.clip >= p_database.get_clip_count()) {
			entry.time += delta; // Not a clip of this database; the node reports it, we only keep time.
			entry.last_delta = delta;
			continue;
		}
		const MotionMatchingDatabase::Clip &clip = p_database.get_clip(entry.clip);
		double time = start + delta;
		if (clip.loop && clip.length > 0.0) {
			if (time >= clip.length) {
				entry.wrapped = delta > 0.0;
				time = Math::fposmod(time, clip.length);
			}
			entry.last_delta = delta;
		} else {
			time = MIN(time, clip.length);
			entry.last_delta = MAX(time - start, 0.0);
		}
		entry.time = time;
	}

	// Entries below a fully faded one are invisible.
	int newest_faded = 0;
	for (int i = (int)entries.size() - 1; i > 0; i--) {
		if (_is_fully_faded(i, p_blend_time)) {
			newest_faded = i;
			break;
		}
	}
	for (int i = 0; i < newest_faded; i++) {
		entries.remove_at(0);
	}
}

int AnimationNodeMotionMatchingPlayback::get_entry_count() const {
	return entries.size();
}

const AnimationNodeMotionMatchingPlayback::Entry &AnimationNodeMotionMatchingPlayback::get_entry(int p_index) const {
	static const Entry empty;
	ERR_FAIL_INDEX_V(p_index, (int)entries.size(), empty);
	return entries[p_index];
}

float AnimationNodeMotionMatchingPlayback::get_entry_weight(int p_index, double p_blend_time) const {
	ERR_FAIL_INDEX_V(p_index, (int)entries.size(), 0.0f);
	float weight = _get_fade(p_index, p_blend_time);
	for (int i = p_index + 1; i < (int)entries.size(); i++) {
		weight *= 1.0f - _get_fade(i, p_blend_time);
	}
	return weight;
}

StringName AnimationNodeMotionMatchingPlayback::get_current_animation() const {
	return entries.is_empty() ? StringName() : entries[entries.size() - 1].animation;
}

double AnimationNodeMotionMatchingPlayback::get_current_time() const {
	return entries.is_empty() ? 0.0 : entries[entries.size() - 1].time;
}

float AnimationNodeMotionMatchingPlayback::get_last_cost() const {
	return last_cost;
}

PackedVector3Array AnimationNodeMotionMatchingPlayback::get_desired_trajectory() const {
	return desired_trajectory;
}

void AnimationNodeMotionMatchingPlayback::request_search() {
	search_requested = true;
}

void AnimationNodeMotionMatchingPlayback::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_current_animation"), &AnimationNodeMotionMatchingPlayback::get_current_animation);
	ClassDB::bind_method(D_METHOD("get_current_time"), &AnimationNodeMotionMatchingPlayback::get_current_time);
	ClassDB::bind_method(D_METHOD("get_last_cost"), &AnimationNodeMotionMatchingPlayback::get_last_cost);
	ClassDB::bind_method(D_METHOD("get_desired_trajectory"), &AnimationNodeMotionMatchingPlayback::get_desired_trajectory);
	ClassDB::bind_method(D_METHOD("request_search"), &AnimationNodeMotionMatchingPlayback::request_search);
}

AnimationNodeMotionMatchingPlayback::AnimationNodeMotionMatchingPlayback() {
	set_local_to_scene(true); // Only one per instantiated scene.
}

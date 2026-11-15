/**************************************************************************/
/*  motion_matching_playback.h                                            */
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

#include "motion_matching_database.h"

#include "core/io/resource.h"
#include "core/templates/local_vector.h"
#include "core/variant/variant.h"

// The state of one character's AnimationNodeMotionMatching: the stack of clips being blended
// and what the node needs between frames. Local to the scene, like the state machine playback,
// so that trees sharing a node resource stay independent.
//
// Stack: entry 0 is the oldest. The fade of an entry rises from 0 to 1 over the blend time (the
// oldest entry counts as fully faded), and the weight of an entry is its fade multiplied by
// (1 - fade) of every newer entry, so the weights always sum to 1.
class AnimationNodeMotionMatchingPlayback : public Resource {
	GDCLASS(AnimationNodeMotionMatchingPlayback, Resource);

public:
	static constexpr int MAX_ENTRIES = 4;

	struct Entry {
		int clip = 0;
		StringName animation;
		double time = 0.0;
		double fade_elapsed = 0.0;
		double last_delta = 0.0; // What advance() actually moved this entry by.
		bool wrapped = false; // Looped during the last advance().
		bool end_search_done = false; // The search forced by the end of its clip has run for it.
	};

private:
	LocalVector<Entry> entries;

	float _get_fade(int p_index, double p_blend_time) const;
	bool _is_fully_faded(int p_index, double p_blend_time) const;

protected:
	static void _bind_methods();

public:
	AnimationNodeMotionMatchingPlayback();

	void reset(); // Clears the stack, the search timer and the request flag.
	bool is_empty() const;
	void push(int p_clip, const StringName &p_animation, double p_time); // First entry is fully faded in; a fifth drops the oldest.
	void mark_end_search_done(); // On the newest entry, if any.
	// Moves every entry and the search timer by p_delta (a negative or non-finite delta counts as
	// zero), then removes the entries hidden under a fully faded one.
	void advance(double p_delta, const MotionMatchingDatabase &p_database, double p_blend_time);
	int get_entry_count() const;
	const Entry &get_entry(int p_index) const; // 0 is the oldest.
	float get_entry_weight(int p_index, double p_blend_time) const;

	// Used by the node.
	double time_since_search = 0.0;
	bool search_requested = false;
	uint32_t seen_bake_version = 0;
	ObjectID seen_database; // Bake versions of different databases may be equal.
	bool database_matches = false; // As last checked; re-checked at the search cadence.
	double time_since_match_check = 0.0; // While the database does not match.
	float last_cost = 0.0f;
	PackedVector3Array desired_trajectory;

	// Bound to script.
	StringName get_current_animation() const; // Newest entry, or empty.
	double get_current_time() const;
	float get_last_cost() const;
	PackedVector3Array get_desired_trajectory() const; // One (x, 0, z) per trajectory time.
	void request_search();
};

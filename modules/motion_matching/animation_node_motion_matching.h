/**************************************************************************/
/*  animation_node_motion_matching.h                                      */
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
#include "motion_matching_playback.h"

#include "scene/animation/animation_tree.h"

// Plays a MotionMatchingDatabase: each frame it advances the blend stack of the tree's playback,
// searches the database when due, jumps to the best frame and blends the stack's clips.
//
// The node resource and the database may be shared between trees, which may be processed on
// different threads: _process() only reads them. Everything that changes lives in the
// per-tree `playback` parameter.
class AnimationNodeMotionMatching : public AnimationRootNode {
	GDCLASS(AnimationNodeMotionMatching, AnimationRootNode);

	StringName desired_velocity = "desired_velocity";
	StringName desired_facing = "desired_facing";
	StringName playback = "playback";

	Ref<MotionMatchingDatabase> database;
	double blend_time = 0.3;
	double search_interval = 0.1;
	double velocity_halflife = 0.25;
	double facing_halflife = 0.15;

	// Results of a search that _process() applies to the playback.
	struct SearchResult {
		int frame = -1;
		float cost = 0.0f;
	};

	SearchResult _search(const AnimationNodeMotionMatchingPlayback &p_playback, const Vector3 &p_desired_velocity, const Vector3 &p_desired_facing, PackedVector3Array &r_trajectory) const;
	NodeTimeInfo _make_time_info(const AnimationNodeMotionMatchingPlayback &p_playback, double p_delta) const;
	void _report_mismatch(ProcessState &p_process_state, AnimationNodeInstance &p_instance, const MotionMatchingDatabase &p_database);

protected:
	static void _bind_methods();

public:
	virtual void get_parameter_list(LocalVector<PropertyInfo> *r_list) const override;
	virtual Variant get_parameter_default_value(const StringName &p_parameter) const override;
	virtual bool is_parameter_read_only(const StringName &p_parameter) const override;

	virtual String get_caption() const override;
	virtual void validate_node(const AnimationTree *p_tree, const StringName &p_path) const override;

	virtual NodeTimeInfo _process(ProcessState &p_process_state, AnimationNodeInstance &p_instance, const AnimationMixer::PlaybackInfo &p_playback_info, bool p_test_only = false) override;

	void set_database(const Ref<MotionMatchingDatabase> &p_database);
	Ref<MotionMatchingDatabase> get_database() const;
	void set_blend_time(double p_time);
	double get_blend_time() const;
	void set_search_interval(double p_interval);
	double get_search_interval() const;
	void set_velocity_halflife(double p_halflife);
	double get_velocity_halflife() const;
	void set_facing_halflife(double p_halflife);
	double get_facing_halflife() const;

	AnimationNodeMotionMatching() = default;
};

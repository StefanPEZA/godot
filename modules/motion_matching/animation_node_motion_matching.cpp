/**************************************************************************/
/*  animation_node_motion_matching.cpp                                    */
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

#include "animation_node_motion_matching.h"

#include "motion_matching_trajectory.h"

#include "core/object/class_db.h"

void AnimationNodeMotionMatching::get_parameter_list(LocalVector<PropertyInfo> *r_list) const {
	AnimationRootNode::get_parameter_list(r_list);
	r_list->push_back(PropertyInfo(Variant::OBJECT, playback, PROPERTY_HINT_RESOURCE_TYPE, AnimationNodeMotionMatchingPlayback::get_class_static(), PROPERTY_USAGE_EDITOR | PROPERTY_USAGE_ALWAYS_DUPLICATE)); // Never stored: each tree needs its own.
	r_list->push_back(PropertyInfo(Variant::VECTOR3, desired_velocity));
	r_list->push_back(PropertyInfo(Variant::VECTOR3, desired_facing));
}

Variant AnimationNodeMotionMatching::get_parameter_default_value(const StringName &p_parameter) const {
	Variant ret = AnimationRootNode::get_parameter_default_value(p_parameter);
	if (ret != Variant()) {
		return ret;
	}
	if (p_parameter == playback) {
		Ref<AnimationNodeMotionMatchingPlayback> p;
		p.instantiate();
		return p;
	}
	if (p_parameter == desired_velocity || p_parameter == desired_facing) {
		return Vector3();
	}
	return Variant();
}

bool AnimationNodeMotionMatching::is_parameter_read_only(const StringName &p_parameter) const {
	if (AnimationRootNode::is_parameter_read_only(p_parameter)) {
		return true;
	}
	return p_parameter == playback;
}

String AnimationNodeMotionMatching::get_caption() const {
	return "MotionMatching";
}

static String _not_baked_message() {
	return RTR("The database is not baked for this AnimationTree. Select the database and press Bake.");
}

void AnimationNodeMotionMatching::validate_node(const AnimationTree *p_tree, const StringName &p_path) const {
	AnimationRootNode::validate_node(p_tree, p_path);

	if (database.is_null()) {
		add_validation_error(p_tree, p_path, RTR("No database assigned."));
	} else if (!database->matches(p_tree)) {
		add_validation_error(p_tree, p_path, _not_baked_message());
	}
}

// The caller guarantees that the database's baked columns are its bone columns followed by 4
// per trajectory time, so the query below is exactly one baked row wide.
AnimationNodeMotionMatching::SearchResult AnimationNodeMotionMatching::_search(const AnimationNodeMotionMatchingPlayback &p_playback, const Vector3 &p_desired_velocity, const Vector3 &p_desired_facing, PackedVector3Array &r_trajectory) const {
	const MotionMatchingDatabase &db = *database.ptr();
	const int columns = db.get_baked_column_count();
	const int bone_columns = db.get_bone_column_count();
	const PackedFloat32Array times = db.get_trajectory_times();

	LocalVector<float> query;
	query.resize(columns);

	// The pose half: the bone columns of the frame now playing, already normalised. With nothing
	// playing only the trajectory columns are compared.
	int first_column = bone_columns;
	Vector2 velocity;
	if (!p_playback.is_empty()) {
		const AnimationNodeMotionMatchingPlayback::Entry &newest = p_playback.get_entry(p_playback.get_entry_count() - 1);
		const int frame = db.get_frame_at(newest.clip, newest.time);
		const float *row = frame >= 0 ? db.get_frame_row(frame) : nullptr;
		if (row != nullptr) {
			memcpy(query.ptr(), row, bone_columns * sizeof(float));
			velocity = db.get_frame_root_velocity(frame);
			first_column = 0;
		}
	}
	if (first_column > 0) {
		memset(query.ptr(), 0, bone_columns * sizeof(float)); // Not compared.
	}

	// The trajectory half, predicted in the character frame, then normalised like the table.
	float *trajectory = query.ptr() + bone_columns;
	MotionMatchingTrajectory::build(velocity, Vector2(p_desired_velocity.x, p_desired_velocity.z), Vector2(p_desired_facing.x, p_desired_facing.z),
			(float)velocity_halflife, (float)facing_halflife, times, trajectory);
	r_trajectory.resize(times.size());
	Vector3 *positions = r_trajectory.ptrw();
	for (int i = 0; i < times.size(); i++) {
		positions[i] = Vector3(trajectory[4 * i], 0.0f, trajectory[4 * i + 1]);
	}
	db.normalize_query(query.ptr(), bone_columns);

	SearchResult result;
	result.frame = db.find_best(query.ptr(), first_column, &result.cost);
	return result;
}

AnimationNode::NodeTimeInfo AnimationNodeMotionMatching::_make_time_info(const AnimationNodeMotionMatchingPlayback &p_playback, double p_delta) const {
	NodeTimeInfo nti;
	if (!p_playback.is_empty()) {
		const AnimationNodeMotionMatchingPlayback::Entry &newest = p_playback.get_entry(p_playback.get_entry_count() - 1);
		if (database.is_valid() && newest.clip >= 0 && newest.clip < database->get_clip_count()) {
			nti.length = database->get_clip(newest.clip).length;
		}
		nti.position = newest.time;
	}
	nti.delta = p_delta;
	nti.is_infinity = true; // Motion matching never ends by itself.
	return nti;
}

AnimationNode::NodeTimeInfo AnimationNodeMotionMatching::_process(ProcessState &p_process_state, AnimationNodeInstance &p_instance, const AnimationMixer::PlaybackInfo &p_playback_info, bool p_test_only) {
	const double delta = p_playback_info.delta > 0.0 ? p_playback_info.delta : 0.0; // Also turns NaN into 0.

	if (p_test_only) {
		// Nothing may change: not the playback, not the tree's state.
		const Ref<AnimationNodeMotionMatchingPlayback> test_playback = p_instance.get_parameter(playback);
		return test_playback.is_valid() ? _make_time_info(*test_playback.ptr(), delta) : NodeTimeInfo();
	}

	if (database.is_null()) {
		make_invalid(p_process_state, p_instance, RTR("No database assigned."));
		return NodeTimeInfo();
	}
	const Ref<MotionMatchingDatabase> db_ref = database; // Kept alive while processing.
	const MotionMatchingDatabase &db = *db_ref.ptr();

	const Ref<AnimationNodeMotionMatchingPlayback> playback_ref = p_instance.get_parameter(playback);
	ERR_FAIL_COND_V(playback_ref.is_null(), NodeTimeInfo());
	AnimationNodeMotionMatchingPlayback &state = *playback_ref.ptr();

	// A new bake (or another database) invalidates the clip indices and times of the stack.
	if (state.seen_bake_version != db.get_bake_version() || state.seen_database != db.get_instance_id()) {
		state.seen_bake_version = db.get_bake_version();
		state.seen_database = db.get_instance_id();
		state.database_matches = db.matches(p_process_state.tree);
		state.reset();
	}
	// The match is only re-checked after a bake. Settings edited since that change the row layout
	// would make the query disagree with the table, so they count as not baked too.
	const PackedFloat32Array times = db.get_trajectory_times();
	if (!state.database_matches || db.get_baked_column_count() != db.get_bone_column_count() + 4 * times.size()) {
		make_invalid(p_process_state, p_instance, _not_baked_message());
		return NodeTimeInfo();
	}

	// The tree starting or a state machine entering the node: start over.
	if (p_playback_info.seeked && !p_playback_info.is_external_seeking) {
		state.reset();
	}

	state.advance(delta, db, blend_time);

	// Search.
	const bool was_empty = state.is_empty();
	bool forced_by_end = false;
	if (!was_empty) {
		const AnimationNodeMotionMatchingPlayback::Entry &newest = state.get_entry(state.get_entry_count() - 1);
		const MotionMatchingDatabase::Clip &clip = db.get_clip(newest.clip);
		forced_by_end = !clip.loop && clip.length - newest.time <= blend_time;
	}
	if (was_empty || state.search_requested || state.time_since_search >= search_interval || forced_by_end) {
		const Vector3 desired_velocity_value = p_instance.get_parameter(desired_velocity);
		const Vector3 desired_facing_value = p_instance.get_parameter(desired_facing);
		const SearchResult result = _search(state, desired_velocity_value, desired_facing_value, state.desired_trajectory);
		state.time_since_search = 0.0;
		state.search_requested = false;

		const int clip_index = db.get_frame_clip(result.frame); // -1 when nothing was found.
		if (clip_index >= 0) {
			state.last_cost = result.cost;
			const MotionMatchingDatabase::Clip &clip = db.get_clip(clip_index);
			const double time = CLAMP(db.get_frame_time(result.frame), 0.0, clip.length);

			// Keep playing undisturbed when the best frame is about where we already are.
			bool jump = true;
			if (!was_empty && !forced_by_end) {
				const AnimationNodeMotionMatchingPlayback::Entry &newest = state.get_entry(state.get_entry_count() - 1);
				if (newest.clip == clip_index) {
					double distance = Math::abs(time - newest.time);
					if (clip.loop) {
						distance = MIN(distance, clip.length - distance);
					}
					jump = distance > 0.2;
				}
			}
			if (jump) {
				state.push(clip_index, clip.name, time);
			}
		}
	}

	// Blend.
	AnimationTree *tree = p_process_state.tree;
	for (int i = 0; i < state.get_entry_count(); i++) {
		const float weight = state.get_entry_weight(i, blend_time);
		if (weight <= 0.0f) {
			continue;
		}
		const AnimationNodeMotionMatchingPlayback::Entry &entry = state.get_entry(i);
		if (!tree->has_animation(entry.animation)) {
			make_invalid(p_process_state, p_instance, vformat(RTR("Animation '%s' not found."), entry.animation));
			break;
		}
		AnimationMixer::PlaybackInfo pi = p_playback_info;
		pi.time = entry.time;
		pi.delta = entry.last_delta;
		pi.start = 0.0;
		pi.end = db.get_clip(entry.clip).length;
		pi.weight = weight;
		pi.seeked = false;
		pi.looped_flag = entry.wrapped ? Animation::LOOPED_FLAG_END : Animation::LOOPED_FLAG_NONE;
		blend_animation(p_process_state, p_instance, entry.animation, pi);
	}

	return _make_time_info(state, delta);
}

void AnimationNodeMotionMatching::set_database(const Ref<MotionMatchingDatabase> &p_database) {
	database = p_database;
}

Ref<MotionMatchingDatabase> AnimationNodeMotionMatching::get_database() const {
	return database;
}

void AnimationNodeMotionMatching::set_blend_time(double p_time) {
	blend_time = p_time;
}

double AnimationNodeMotionMatching::get_blend_time() const {
	return blend_time;
}

void AnimationNodeMotionMatching::set_search_interval(double p_interval) {
	search_interval = p_interval;
}

double AnimationNodeMotionMatching::get_search_interval() const {
	return search_interval;
}

void AnimationNodeMotionMatching::set_velocity_halflife(double p_halflife) {
	velocity_halflife = p_halflife;
}

double AnimationNodeMotionMatching::get_velocity_halflife() const {
	return velocity_halflife;
}

void AnimationNodeMotionMatching::set_facing_halflife(double p_halflife) {
	facing_halflife = p_halflife;
}

double AnimationNodeMotionMatching::get_facing_halflife() const {
	return facing_halflife;
}

void AnimationNodeMotionMatching::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_database", "database"), &AnimationNodeMotionMatching::set_database);
	ClassDB::bind_method(D_METHOD("get_database"), &AnimationNodeMotionMatching::get_database);
	ClassDB::bind_method(D_METHOD("set_blend_time", "time"), &AnimationNodeMotionMatching::set_blend_time);
	ClassDB::bind_method(D_METHOD("get_blend_time"), &AnimationNodeMotionMatching::get_blend_time);
	ClassDB::bind_method(D_METHOD("set_search_interval", "interval"), &AnimationNodeMotionMatching::set_search_interval);
	ClassDB::bind_method(D_METHOD("get_search_interval"), &AnimationNodeMotionMatching::get_search_interval);
	ClassDB::bind_method(D_METHOD("set_velocity_halflife", "halflife"), &AnimationNodeMotionMatching::set_velocity_halflife);
	ClassDB::bind_method(D_METHOD("get_velocity_halflife"), &AnimationNodeMotionMatching::get_velocity_halflife);
	ClassDB::bind_method(D_METHOD("set_facing_halflife", "halflife"), &AnimationNodeMotionMatching::set_facing_halflife);
	ClassDB::bind_method(D_METHOD("get_facing_halflife"), &AnimationNodeMotionMatching::get_facing_halflife);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "database", PROPERTY_HINT_RESOURCE_TYPE, MotionMatchingDatabase::get_class_static()), "set_database", "get_database");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "blend_time", PROPERTY_HINT_RANGE, "0,2,0.01,or_greater,suffix:s"), "set_blend_time", "get_blend_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "search_interval", PROPERTY_HINT_RANGE, "0,1,0.01,or_greater,suffix:s"), "set_search_interval", "get_search_interval");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "velocity_halflife", PROPERTY_HINT_RANGE, "0.01,2,0.01,or_greater,suffix:s"), "set_velocity_halflife", "get_velocity_halflife");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "facing_halflife", PROPERTY_HINT_RANGE, "0.01,2,0.01,or_greater,suffix:s"), "set_facing_halflife", "get_facing_halflife");
}

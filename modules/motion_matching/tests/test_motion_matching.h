/**************************************************************************/
/*  test_motion_matching.h                                                */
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

#include "../animation_node_motion_matching.h"
#include "../motion_matching_baker.h"
#include "../motion_matching_database.h"
#include "../motion_matching_playback.h"
#include "../motion_matching_trajectory.h"

#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/math/random_pcg.h"
#include "core/os/os.h"
#include "scene/3d/node_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/animation/animation_blend_tree.h"
#include "scene/animation/animation_node_state_machine.h"
#include "scene/animation/animation_tree.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/animation.h"
#include "scene/resources/animation_library.h"
#include "tests/signal_watcher.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

namespace TestMotionMatching {

// A database of one feature bone and one trajectory time (10 columns) with two clips of four
// frames. Clip 0 loops and is fully searchable, clip 1 does not loop and only its first two
// frames are searchable. Offset 0, scale 1, and row r holds the value r in every column.
// Frame r has the root velocity (r, -r). Later tests reuse this table.
static Ref<MotionMatchingDatabase> make_table() {
	Ref<MotionMatchingDatabase> db;
	db.instantiate();
	PackedStringArray bones;
	bones.push_back("Hips");
	db->set_feature_bones(bones);
	PackedFloat32Array times;
	times.push_back(1.0);
	db->set_trajectory_times(times);

	const int columns = db->get_feature_count();
	MotionMatchingDatabase::BakedData data;
	for (int c = 0; c < columns; c++) {
		data.offset.push_back(0.0f);
		data.scale.push_back(1.0f);
	}
	for (int r = 0; r < 8; r++) {
		for (int c = 0; c < columns; c++) {
			data.features.push_back((float)r);
		}
		data.root_velocities.push_back(Vector2(r, -r));
	}
	MotionMatchingDatabase::Clip clip_a;
	clip_a.name = "a";
	clip_a.first_frame = 0;
	clip_a.frame_count = 4;
	clip_a.searchable_count = 4;
	clip_a.length = 4.0 / 30.0;
	clip_a.loop = true;
	data.clips.push_back(clip_a);
	MotionMatchingDatabase::Clip clip_b;
	clip_b.name = "b";
	clip_b.first_frame = 4;
	clip_b.frame_count = 4;
	clip_b.searchable_count = 2;
	clip_b.length = 3.0 / 30.0;
	clip_b.loop = false;
	data.clips.push_back(clip_b);
	data.fingerprint = 0xC0FFEEu;
	db->set_baked(data);
	return db;
}

static Vector<float> filled_query(int p_columns, float p_value) {
	Vector<float> query;
	query.resize(p_columns);
	for (int i = 0; i < p_columns; i++) {
		query.write[i] = p_value;
	}
	return query;
}

TEST_CASE("[MotionMatching] Database defaults and layout") {
	Ref<MotionMatchingDatabase> db;
	db.instantiate();
	CHECK(db->get_animations().is_empty());
	CHECK(db->get_feature_bones().is_empty());
	CHECK(db->get_trajectory_times().size() == 3);
	CHECK(db->get_trajectory_times()[0] == doctest::Approx(0.33f));
	CHECK(db->get_trajectory_times()[1] == doctest::Approx(0.67f));
	CHECK(db->get_trajectory_times()[2] == doctest::Approx(1.0f));
	CHECK(db->get_sample_rate() == doctest::Approx(30.0f));
	CHECK(db->get_bone_position_weight() == doctest::Approx(0.5f));
	CHECK(db->get_bone_velocity_weight() == doctest::Approx(0.5f));
	CHECK(db->get_trajectory_position_weight() == doctest::Approx(1.0f));
	CHECK(db->get_trajectory_facing_weight() == doctest::Approx(1.5f));

	// 3 feature bones, 3 trajectory times.
	PackedStringArray bones;
	bones.push_back("LeftFoot");
	bones.push_back("RightFoot");
	bones.push_back("Hips");
	db->set_feature_bones(bones);
	CHECK(db->get_bone_column_count() == 18);
	CHECK(db->get_feature_count() == 30);
	CHECK_FALSE(db->is_baked());
	CHECK(db->get_frame_count() == 0);
	CHECK(db->get_clip_count() == 0);
	float query[30] = {};
	CHECK(db->find_best(query, 0) == -1);
	float cost = 123.0f;
	CHECK(db->find_best(query, 0, &cost) == -1);
}

TEST_CASE("[MotionMatching] Settings emit changed") {
	Ref<MotionMatchingDatabase> db;
	db.instantiate();
	SIGNAL_WATCH(db.ptr(), "changed");
	db->set_sample_rate(60.0);
	SIGNAL_CHECK("changed", { {} });
	db->set_bone_position_weight(2.0);
	SIGNAL_CHECK("changed", { {} });
	db->set_bone_velocity_weight(2.0);
	SIGNAL_CHECK("changed", { {} });
	db->set_trajectory_position_weight(2.0);
	SIGNAL_CHECK("changed", { {} });
	db->set_trajectory_facing_weight(2.0);
	SIGNAL_CHECK("changed", { {} });
	db->set_feature_bones(PackedStringArray());
	SIGNAL_CHECK("changed", { {} });
	db->set_trajectory_times(PackedFloat32Array());
	SIGNAL_CHECK("changed", { {} });
	db->set_animations(TypedArray<StringName>());
	SIGNAL_CHECK("changed", { {} });
	CHECK(db->get_sample_rate() == doctest::Approx(60.0f));
	SIGNAL_UNWATCH(db.ptr(), "changed");
}

TEST_CASE("[MotionMatching] Search") {
	Ref<MotionMatchingDatabase> db = make_table();
	REQUIRE(db->is_baked());
	REQUIRE(db->get_feature_count() == 10);
	CHECK(db->get_frame_count() == 8);

	float cost = -1.0f;
	Vector<float> query = filled_query(10, 2.2f);
	CHECK(db->find_best(query.ptr(), 0, &cost) == 2);
	CHECK(cost == doctest::Approx(10 * 0.2f * 0.2f));

	query = filled_query(10, 7.0f);
	CHECK(db->find_best(query.ptr(), 0) == 5); // Rows 6 and 7 are not searchable.

	// `mixed` is 1 in the 6 bone columns and 3 in the 4 trajectory columns. The full distance
	// to row r is 6 (r - 1)^2 + 4 (r - 3)^2: 16, 10, 24 for rows 1, 2, 3.
	Vector<float> mixed = filled_query(10, 1.0f);
	for (int i = 6; i < 10; i++) {
		mixed.write[i] = 3.0f;
	}
	CHECK(db->find_best(mixed.ptr(), 0) == 2);
	// Only the trajectory columns: 4 (r - 3)^2.
	CHECK(db->find_best(mixed.ptr(), 6, &cost) == 3);
	CHECK(cost == doctest::Approx(0.0f));

	query = filled_query(10, 1.5f);
	CHECK(db->find_best(query.ptr(), 0) == 1); // Rows 1 and 2 are equally far: the lowest frame wins.

	// A first column past the end compares nothing: every row ties and the lowest frame wins.
	CHECK(db->find_best(query.ptr(), 10, &cost) == 0);
	CHECK(cost == doctest::Approx(0.0f));
}

TEST_CASE("[MotionMatching] Search matches a brute force scan") {
	const int columns = 10;
	// Two clips: 120 frames with 100 searchable, 80 frames with 60 searchable.
	RandomPCG rng(1234, 5678);
	MotionMatchingDatabase::BakedData data;
	for (int c = 0; c < columns; c++) {
		data.offset.push_back(0.0f);
		data.scale.push_back(1.0f);
	}
	for (int r = 0; r < 200; r++) {
		for (int c = 0; c < columns; c++) {
			data.features.push_back(rng.randf() * 4.0f - 2.0f);
		}
		data.root_velocities.push_back(Vector2());
	}
	MotionMatchingDatabase::Clip a;
	a.first_frame = 0;
	a.frame_count = 120;
	a.searchable_count = 100;
	a.length = 4.0;
	MotionMatchingDatabase::Clip b;
	b.first_frame = 120;
	b.frame_count = 80;
	b.searchable_count = 60;
	b.length = 80.0 / 30.0;
	data.clips.push_back(a);
	data.clips.push_back(b);

	Ref<MotionMatchingDatabase> db;
	db.instantiate();
	PackedStringArray bones;
	bones.push_back("Hips");
	db->set_feature_bones(bones);
	PackedFloat32Array times;
	times.push_back(1.0);
	db->set_trajectory_times(times);
	db->set_baked(data);
	REQUIRE(db->get_feature_count() == columns);

	for (int q = 0; q < 50; q++) {
		Vector<float> query;
		query.resize(columns);
		for (int c = 0; c < columns; c++) {
			query.write[c] = rng.randf() * 4.0f - 2.0f;
		}
		const int first_column = q % 3 == 0 ? 6 : 0;

		int best_frame = -1;
		float best_cost = 0.0f;
		for (int clip = 0; clip < 2; clip++) {
			const MotionMatchingDatabase::Clip &cl = data.clips[clip];
			for (int i = 0; i < cl.searchable_count; i++) {
				const int frame = cl.first_frame + i;
				float sum = 0.0f;
				for (int c = first_column; c < columns; c++) {
					const float d = data.features[frame * columns + c] - query[c];
					sum += d * d;
				}
				if (best_frame == -1 || sum < best_cost) {
					best_frame = frame;
					best_cost = sum;
				}
			}
		}

		float cost = -1.0f;
		CHECK(db->find_best(query.ptr(), first_column, &cost) == best_frame);
		CHECK(cost == doctest::Approx(best_cost));
	}
}

TEST_CASE("[MotionMatching] Search time") {
	// Ten minutes at 30 Hz with two feet and the hips and three trajectory times.
	const int frames = 18000;
	const int columns = 30;
	const int searches = 1000;

	RandomPCG rng(4321, 8765);
	MotionMatchingDatabase::BakedData data;
	for (int c = 0; c < columns; c++) {
		data.offset.push_back(0.0f);
		data.scale.push_back(1.0f);
	}
	data.features.resize(frames * columns);
	for (int i = 0; i < frames * columns; i++) {
		data.features[i] = rng.randf() * 4.0f - 2.0f;
	}
	MotionMatchingDatabase::Clip clip;
	clip.first_frame = 0;
	clip.frame_count = frames;
	clip.searchable_count = frames;
	clip.length = frames / 30.0;
	clip.loop = true;
	data.clips.push_back(clip);

	Ref<MotionMatchingDatabase> db;
	db.instantiate();
	PackedStringArray bones;
	bones.push_back("LeftFoot");
	bones.push_back("RightFoot");
	bones.push_back("Hips");
	db->set_feature_bones(bones);
	REQUIRE(db->get_feature_count() == columns);
	REQUIRE(db->set_baked(data));

	LocalVector<float> queries;
	queries.resize(searches * columns);
	for (int i = 0; i < searches * columns; i++) {
		queries[i] = rng.randf() * 4.0f - 2.0f;
	}

	LocalVector<int> results;
	results.resize(searches);
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	for (int q = 0; q < searches; q++) {
		results[q] = db->find_best(queries.ptr() + q * columns, 0);
	}
	const uint64_t elapsed = OS::get_singleton()->get_ticks_usec() - start;
	const String report = vformat("Mean time per search over %d frames x %d features: %.1f us (%d searches).",
			frames, columns, elapsed / (double)searches, searches);
	MESSAGE(doctest::String(report.utf8().get_data()));

	for (int q = 0; q < 10; q++) {
		const float *query = queries.ptr() + q * columns;
		int best_frame = -1;
		float best_cost = 0.0f;
		for (int frame = 0; frame < frames; frame++) {
			float sum = 0.0f;
			for (int c = 0; c < columns; c++) {
				const float d = data.features[frame * columns + c] - query[c];
				sum += d * d;
			}
			if (best_frame == -1 || sum < best_cost) {
				best_frame = frame;
				best_cost = sum;
			}
		}
		CHECK(results[q] == best_frame);
	}
}

TEST_CASE("[MotionMatching] Frame lookup") {
	Ref<MotionMatchingDatabase> db = make_table();
	CHECK(db->get_clip_count() == 2);
	CHECK(db->get_clip(1).first_frame == 4);
	CHECK(db->get_frame_clip(0) == 0);
	CHECK(db->get_frame_clip(3) == 0);
	CHECK(db->get_frame_clip(4) == 1);
	CHECK(db->get_frame_clip(5) == 1);
	CHECK(db->get_frame_clip(7) == 1);
	CHECK(db->get_frame_clip(8) == -1);
	CHECK(db->get_frame_clip(-1) == -1);
	CHECK(db->get_frame_time(5) == doctest::Approx(1.0 / 30.0));
	CHECK(db->get_frame_time(3) == doctest::Approx(3.0 / 30.0));
	CHECK(db->get_frame_at(0, 5.0 / 30.0) == 1); // Looping clip of 4 frames wraps.
	CHECK(db->get_frame_at(0, -1.0 / 30.0) == 3);
	CHECK(db->get_frame_at(0, 0.0) == 0);
	CHECK(db->get_frame_at(1, 0.0) == 4);
	CHECK(db->get_frame_at(1, 1.6 / 30.0) == 6); // Nearest sample.
	CHECK(db->get_frame_at(1, 99.0) == 7); // Non-looping clamps to the last frame.
	CHECK(db->get_frame_at(1, -5.0) == 4);
	CHECK(db->get_frame_root_velocity(3) == Vector2(3, -3));
	CHECK(db->get_frame_root_velocity(100) == Vector2());
	CHECK(db->get_frame_row(6)[0] == 6.0f);

	PackedFloat32Array features = db->get_frame_features(3);
	REQUIRE(features.size() == 10);
	CHECK(features[0] == 3.0f);
	CHECK(features[9] == 3.0f);
	CHECK(db->get_frame_features(8).is_empty());

	// normalize_query: (value - offset) * scale per column.
	MotionMatchingDatabase::BakedData data;
	for (int c = 0; c < 10; c++) {
		data.offset.push_back(1.0f);
		data.scale.push_back(2.0f);
	}
	for (int c = 0; c < 10; c++) {
		data.features.push_back(4.0f); // One row, normalised.
	}
	data.root_velocities.push_back(Vector2());
	MotionMatchingDatabase::Clip clip;
	clip.frame_count = 1;
	clip.searchable_count = 1;
	clip.length = 0.1;
	data.clips.push_back(clip);
	const uint32_t version_before_set_baked = db->get_bake_version();
	db->set_baked(data);
	CHECK(db->get_bake_version() == version_before_set_baked + 1);
	float query[10];
	for (int c = 0; c < 10; c++) {
		query[c] = 3.0f;
	}
	db->normalize_query(query);
	CHECK(query[0] == doctest::Approx(4.0f));
	CHECK(query[9] == doctest::Approx(4.0f));
	// Row 0 is stored normalised as 4; its de-normalised value is 4 / 2 + 1 = 3.
	CHECK(db->get_frame_features(0)[5] == doctest::Approx(3.0f));
	CHECK(db->find_best(query, 0) == 0);

	db->clear_baked();
	CHECK_FALSE(db->is_baked());
	CHECK(db->get_bake_version() == version_before_set_baked + 2);
	CHECK(db->find_best(query, 0) == -1);
}

TEST_CASE("[MotionMatching] Inconsistent baked data is rejected") {
	Ref<MotionMatchingDatabase> db = make_table();
	const uint32_t version = db->get_bake_version();
	const uint32_t fingerprint = db->get_fingerprint();

	MotionMatchingDatabase::BakedData data;
	data.offset.push_back(0.0f);
	data.scale.push_back(1.0f);
	data.features.push_back(0.0f);
	data.features.push_back(1.0f); // Two values but one frame of one column.
	data.root_velocities.push_back(Vector2());
	MotionMatchingDatabase::Clip clip;
	clip.frame_count = 1;
	clip.searchable_count = 1;
	data.clips.push_back(clip);
	data.fingerprint = 7;

	ERR_PRINT_OFF;
	CHECK_FALSE(db->set_baked(data));
	ERR_PRINT_ON;
	// The previous data is kept.
	CHECK(db->is_baked());
	CHECK(db->get_frame_count() == 8);
	CHECK(db->get_bake_version() == version);
	CHECK(db->get_fingerprint() == fingerprint);
}

TEST_CASE("[MotionMatching] Baked data survives save and load") {
	Ref<MotionMatchingDatabase> db = make_table();
	db->set_sample_rate(24.0);
	TypedArray<StringName> animations;
	animations.push_back(StringName("lib/walk"));
	db->set_animations(animations);

	const String path = TestUtils::get_temp_path("mm_db.tres");
	REQUIRE(ResourceSaver::save(db, path) == OK);

	Ref<MotionMatchingDatabase> loaded = ResourceLoader::load(path);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->is_baked());
	CHECK(loaded->get_frame_count() == db->get_frame_count());
	CHECK(loaded->get_clip_count() == db->get_clip_count());
	CHECK(loaded->get_fingerprint() == 0xC0FFEEu);
	for (int i = 0; i < db->get_clip_count(); i++) {
		const MotionMatchingDatabase::Clip &a = db->get_clip(i);
		const MotionMatchingDatabase::Clip &b = loaded->get_clip(i);
		CHECK(a.name == b.name);
		CHECK(a.first_frame == b.first_frame);
		CHECK(a.frame_count == b.frame_count);
		CHECK(a.searchable_count == b.searchable_count);
		CHECK(a.length == doctest::Approx(b.length));
		CHECK(a.loop == b.loop);
	}
	CHECK(loaded->get_frame_features(3) == db->get_frame_features(3));
	CHECK(loaded->get_frame_root_velocity(5) == db->get_frame_root_velocity(5));
	CHECK(loaded->get_sample_rate() == doctest::Approx(24.0f));
	CHECK(loaded->get_animations().size() == 1);
	CHECK(StringName(loaded->get_animations()[0]) == StringName("lib/walk"));
	CHECK(loaded->get_feature_bones() == db->get_feature_bones());

	Vector<float> query = filled_query(10, 7.0f);
	CHECK(loaded->find_best(query.ptr(), 0) == 5);
}

TEST_CASE("[MotionMatching] Frame times use the baked sample rate") {
	Ref<MotionMatchingDatabase> db = make_table(); // Baked while the setting is 30 Hz.
	db->set_sample_rate(15.0f); // Edited after the bake.
	CHECK(db->get_frame_time(5) == doctest::Approx(1.0 / 30.0));
	CHECK(db->get_frame_at(1, 1.6 / 30.0) == 6);
	CHECK(db->get_frame_at(0, 5.0 / 30.0) == 1);

	// The baked rate is stored with the data.
	Dictionary storage = db->get("_baked");
	Ref<MotionMatchingDatabase> copy;
	copy.instantiate();
	copy->set_sample_rate(15.0f);
	copy->set("_baked", storage);
	REQUIRE(copy->is_baked());
	CHECK(copy->get_frame_time(5) == doctest::Approx(1.0 / 30.0));
	CHECK(copy->get_frame_at(1, 1.6 / 30.0) == 6);

	// Data stored without the rate (saved by an earlier version) uses the setting.
	storage.erase("sample_rate");
	Ref<MotionMatchingDatabase> old;
	old.instantiate();
	old->set_sample_rate(15.0f);
	old->set("_baked", storage);
	REQUIRE(old->is_baked());
	CHECK(old->get_frame_time(5) == doctest::Approx(1.0 / 15.0));
}

// The test character, built by make_character(): a Node3D added to the test SceneTree, holding
// - a Skeleton3D "Skeleton" with the bones Root, Hips (child of Root, rest origin (0, 1, 0)),
//   FootL and FootR (children of Hips, rest origins (0.2, -1, 0) and (-0.2, -1, 0));
// - an AnimationTree "AnimationTree" with root_motion_track "Skeleton:Root" and one library
//   (the default one, so the clips are named without a prefix) holding, keyed at 30 Hz:
//   idle (loops, 1 s): everything at rest (only a constant root position key).
//   walk_fwd (loops, 1 s): root at (0, 0, 1.5 t), FootL z = 0.3 sin(2 pi t), FootR z = -0.3 sin(2 pi t).
//   walk_right (loops, 1 s): root at (1.5 t, 0, 0), FootL x = 0.2 + 0.3 sin(2 pi t), FootR x = -0.2 - 0.3 sin(2 pi t).
//   stop (does not loop, 1.5 s): root at (0, 0, 1.5 t - 0.5 t^2).
//   start_fwd (does not loop, 1.5 s): root at (0, 0, d(t)), FootL z = 0.3 min(t, 1) sin(2 pi t),
//     FootR z = -0.3 min(t, 1) sin(2 pi t), where d(t) = 0.75 t^2 up to t = 1 and 0.75 + 1.5 (t - 1) after.
//   start_right (does not loop, 1.5 s): root at (d(t), 0, 0), FootL x = 0.2 + 0.3 min(t, 1) sin(2 pi t),
//     FootR x = -0.2 - 0.3 min(t, 1) sin(2 pi t).
// Every clip has a key at t = length. The tree has no tree_root. The Node3D and its children are
// deleted when the TestCharacter is destroyed, so a test may build several characters.
struct TestCharacter {
	Node3D *root = nullptr;
	Skeleton3D *skeleton = nullptr;
	AnimationTree *tree = nullptr;
	Ref<AnimationLibrary> library;

	TestCharacter() = default;
	TestCharacter(const TestCharacter &) = delete;
	TestCharacter &operator=(const TestCharacter &) = delete;
	TestCharacter(TestCharacter &&p_other) :
			root(p_other.root), skeleton(p_other.skeleton), tree(p_other.tree), library(p_other.library) {
		p_other.root = nullptr;
		p_other.skeleton = nullptr;
		p_other.tree = nullptr;
		p_other.library.unref();
	}
	TestCharacter &operator=(TestCharacter &&) = delete;
	~TestCharacter() {
		if (root) {
			memdelete(root);
		}
	}
};

// Adds a position track for p_bone with a key every 1/30 s from 0 to the clip's length, both included.
template <typename F>
static void _add_bone_position_track(const Ref<Animation> &p_animation, const String &p_bone, F p_position) {
	const int track = p_animation->add_track(Animation::TYPE_POSITION_3D);
	p_animation->track_set_path(track, NodePath("Skeleton:" + p_bone));
	const int last_key = (int)Math::round(p_animation->get_length() * 30.0);
	for (int i = 0; i <= last_key; i++) {
		const double t = i / 30.0;
		p_animation->position_track_insert_key(track, t, p_position(t));
	}
}

static Ref<Animation> _make_clip(double p_length, Animation::LoopMode p_loop_mode) {
	Ref<Animation> animation;
	animation.instantiate();
	animation->set_length(p_length);
	animation->set_loop_mode(p_loop_mode);
	return animation;
}

static TestCharacter make_character() {
	TestCharacter character;
	character.root = memnew(Node3D);
	character.root->set_name("Character");

	character.skeleton = memnew(Skeleton3D);
	character.skeleton->set_name("Skeleton");
	const int root_bone = character.skeleton->add_bone("Root");
	const int hips = character.skeleton->add_bone("Hips");
	character.skeleton->set_bone_parent(hips, root_bone);
	character.skeleton->set_bone_rest(hips, Transform3D(Basis(), Vector3(0, 1, 0)));
	const int foot_l = character.skeleton->add_bone("FootL");
	character.skeleton->set_bone_parent(foot_l, hips);
	character.skeleton->set_bone_rest(foot_l, Transform3D(Basis(), Vector3(0.2, -1, 0)));
	const int foot_r = character.skeleton->add_bone("FootR");
	character.skeleton->set_bone_parent(foot_r, hips);
	character.skeleton->set_bone_rest(foot_r, Transform3D(Basis(), Vector3(-0.2, -1, 0)));
	character.root->add_child(character.skeleton);

	character.library.instantiate();

	Ref<Animation> idle = _make_clip(1.0, Animation::LOOP_LINEAR);
	_add_bone_position_track(idle, "Root", [](double) { return Vector3(); });
	character.library->add_animation("idle", idle);

	Ref<Animation> walk_fwd = _make_clip(1.0, Animation::LOOP_LINEAR);
	_add_bone_position_track(walk_fwd, "Root", [](double t) { return Vector3(0, 0, 1.5 * t); });
	_add_bone_position_track(walk_fwd, "FootL", [](double t) { return Vector3(0.2, -1, 0.3 * Math::sin(Math::TAU * t)); });
	_add_bone_position_track(walk_fwd, "FootR", [](double t) { return Vector3(-0.2, -1, -0.3 * Math::sin(Math::TAU * t)); });
	character.library->add_animation("walk_fwd", walk_fwd);

	Ref<Animation> walk_right = _make_clip(1.0, Animation::LOOP_LINEAR);
	_add_bone_position_track(walk_right, "Root", [](double t) { return Vector3(1.5 * t, 0, 0); });
	_add_bone_position_track(walk_right, "FootL", [](double t) { return Vector3(0.2 + 0.3 * Math::sin(Math::TAU * t), -1, 0); });
	_add_bone_position_track(walk_right, "FootR", [](double t) { return Vector3(-0.2 - 0.3 * Math::sin(Math::TAU * t), -1, 0); });
	character.library->add_animation("walk_right", walk_right);

	Ref<Animation> stop = _make_clip(1.5, Animation::LOOP_NONE);
	_add_bone_position_track(stop, "Root", [](double t) { return Vector3(0, 0, 1.5 * t - 0.5 * t * t); });
	character.library->add_animation("stop", stop);

	// The distance travelled by the start clips: accelerates to 1.5 m/s in 1 s, then keeps that speed.
	auto start_distance = [](double t) { return t <= 1.0 ? 0.75 * t * t : 0.75 + 1.5 * (t - 1.0); };
	auto start_swing = [](double t) { return 0.3 * MIN(t, 1.0) * Math::sin(Math::TAU * t); };

	Ref<Animation> start_fwd = _make_clip(1.5, Animation::LOOP_NONE);
	_add_bone_position_track(start_fwd, "Root", [&](double t) { return Vector3(0, 0, start_distance(t)); });
	_add_bone_position_track(start_fwd, "FootL", [&](double t) { return Vector3(0.2, -1, start_swing(t)); });
	_add_bone_position_track(start_fwd, "FootR", [&](double t) { return Vector3(-0.2, -1, -start_swing(t)); });
	character.library->add_animation("start_fwd", start_fwd);

	Ref<Animation> start_right = _make_clip(1.5, Animation::LOOP_NONE);
	_add_bone_position_track(start_right, "Root", [&](double t) { return Vector3(start_distance(t), 0, 0); });
	_add_bone_position_track(start_right, "FootL", [&](double t) { return Vector3(0.2 + start_swing(t), -1, 0); });
	_add_bone_position_track(start_right, "FootR", [&](double t) { return Vector3(-0.2 - start_swing(t), -1, 0); });
	character.library->add_animation("start_right", start_right);

	character.tree = memnew(AnimationTree);
	character.tree->set_name("AnimationTree");
	character.tree->add_animation_library("", character.library);
	character.tree->set_root_motion_track(NodePath("Skeleton:Root"));
	character.root->add_child(character.tree);

	SceneTree::get_singleton()->get_root()->add_child(character.root);
	return character;
}

// The database of the test character: the four clips idle, walk_fwd, walk_right and stop (plus
// start_fwd and start_right, in that order, when p_with_start_clips), feature bones FootL, FootR
// and Hips, and the default trajectory times (0.33, 0.67, 1.0 s): 18 bone columns and 30 columns
// in all.
static Ref<MotionMatchingDatabase> make_character_database(bool p_with_start_clips = false) {
	Ref<MotionMatchingDatabase> db;
	db.instantiate();
	TypedArray<StringName> animations;
	animations.push_back(StringName("idle"));
	animations.push_back(StringName("walk_fwd"));
	animations.push_back(StringName("walk_right"));
	animations.push_back(StringName("stop"));
	if (p_with_start_clips) {
		animations.push_back(StringName("start_fwd"));
		animations.push_back(StringName("start_right"));
	}
	db->set_animations(animations);
	PackedStringArray bones;
	bones.push_back("FootL");
	bones.push_back("FootR");
	bones.push_back("Hips");
	db->set_feature_bones(bones);
	return db;
}

TEST_CASE("[MotionMatching][SceneTree] Bake: frames and clips") {
	TestCharacter character = make_character();
	Ref<MotionMatchingDatabase> db = make_character_database();
	SIGNAL_WATCH(db.ptr(), "changed");
	CHECK(db->bake(character.tree) == OK);
	SIGNAL_CHECK("changed", { {} });
	SIGNAL_UNWATCH(db.ptr(), "changed");
	CHECK(db->get_bake_errors().is_empty());
	CHECK(db->is_baked());
	REQUIRE(db->get_clip_count() == 4);
	CHECK(db->get_clip(0).name == StringName("idle"));
	CHECK(db->get_clip(0).frame_count == 30);
	CHECK(db->get_clip(1).name == StringName("walk_fwd"));
	CHECK(db->get_clip(1).first_frame == 30);
	CHECK(db->get_clip(1).frame_count == 30); // walk_fwd, looping.
	CHECK(db->get_clip(1).searchable_count == 30);
	CHECK(db->get_clip(1).loop);
	CHECK(db->get_clip(1).length == doctest::Approx(1.0));
	CHECK(db->get_clip(2).name == StringName("walk_right"));
	CHECK(db->get_clip(3).name == StringName("stop"));
	CHECK(db->get_clip(3).first_frame == 90);
	CHECK(db->get_clip(3).frame_count == 46); // stop: floor(1.5 * 30) + 1.
	CHECK(db->get_clip(3).searchable_count == 16); // Times 0 .. 0.5 s.
	CHECK_FALSE(db->get_clip(3).loop);
	CHECK(db->get_clip(3).length == doctest::Approx(1.5));
	CHECK(db->get_frame_count() == 136);
	CHECK(db->get_feature_count() == 30);
	CHECK(db->get_frame_features(0).size() == 30);
	CHECK(db->matches(character.tree));
	CHECK_FALSE(db->matches(nullptr));
}

TEST_CASE("[MotionMatching][SceneTree] Bake: the start clips") {
	TestCharacter character = make_character();
	Ref<MotionMatchingDatabase> db = make_character_database(true);
	CHECK(db->bake(character.tree) == OK);
	CHECK(db->get_bake_errors().is_empty());
	REQUIRE(db->get_clip_count() == 6);
	CHECK(db->get_clip(4).name == StringName("start_fwd"));
	CHECK(db->get_clip(4).first_frame == 136);
	CHECK(db->get_clip(4).frame_count == 46);
	CHECK_FALSE(db->get_clip(4).loop);
	CHECK(db->get_clip(4).length == doctest::Approx(1.5));
	CHECK(db->get_clip(5).name == StringName("start_right"));
	CHECK(db->get_clip(5).first_frame == 182);
	CHECK(db->get_clip(5).frame_count == 46);
	CHECK(db->get_frame_count() == 228);
}

// The 30 de-normalised features of p_frame. REQUIRE does not stop a test in this build, so a
// frame that does not exist gives 30 NaNs (which fail every check) instead of an empty array.
static PackedFloat32Array _features(const Ref<MotionMatchingDatabase> &p_db, int p_frame) {
	PackedFloat32Array features = p_db->get_frame_features(p_frame);
	CHECK(features.size() == 30);
	if (features.size() != 30) {
		features.resize(30);
		features.fill(NAN);
	}
	return features;
}

TEST_CASE("[MotionMatching][SceneTree] Bake: features") {
	TestCharacter character = make_character();
	Ref<MotionMatchingDatabase> db = make_character_database();
	REQUIRE(db->bake(character.tree) == OK);
	const int B = 18;
	REQUIRE(db->get_bone_column_count() == B);

	// walk_fwd at t = 0.5.
	const int frame = db->get_frame_at(1, 0.5);
	REQUIRE(frame == 45);
	PackedFloat32Array f = _features(db, frame);
	CHECK(f[B + 0] == doctest::Approx(0.0)); // Trajectory 0 x.
	CHECK(f[B + 1] == doctest::Approx(1.5 * 0.33).epsilon(0.01)); // Trajectory 0 z.
	CHECK(f[B + 9] == doctest::Approx(1.5 * 1.0).epsilon(0.01)); // Trajectory 2 z: wraps the loop, keeps moving.
	CHECK(f[B + 2] == doctest::Approx(0.0)); // Facing x.
	CHECK(f[B + 3] == doctest::Approx(1.0)); // Facing z.
	CHECK(db->get_frame_root_velocity(frame).x == doctest::Approx(0.0));
	CHECK(db->get_frame_root_velocity(frame).y == doctest::Approx(1.5).epsilon(0.01));

	// Bone features are relative to the root: FootL (bone 0) position z is 0.3 sin(2 pi t) with no
	// 1.5 t term, and its y is 0 (hips rest 1 + foot rest -1); Hips (bone 2) position is (0, 1, 0).
	CHECK(f[0] == doctest::Approx(0.2));
	CHECK(f[1] == doctest::Approx(0.0));
	CHECK(f[2] == doctest::Approx(0.0));
	CHECK(f[12] == doctest::Approx(0.0));
	CHECK(f[13] == doctest::Approx(1.0));
	CHECK(f[14] == doctest::Approx(0.0));
	// walk_fwd at t = 0.2 (sample 6). Velocities are forward differences one sample apart.
	PackedFloat32Array sixth = _features(db, db->get_frame_at(1, 0.2));
	const double foot_z = 0.3 * Math::sin(Math::TAU * 6.0 / 30.0);
	const double foot_z_next = 0.3 * Math::sin(Math::TAU * 7.0 / 30.0);
	CHECK(sixth[2] == doctest::Approx(foot_z));
	CHECK(sixth[5] == doctest::Approx((foot_z_next - foot_z) * 30.0)); // FootL velocity z.
	CHECK(sixth[8] == doctest::Approx(-foot_z)); // FootR (bone 1) position z.
	CHECK(sixth[13] == doctest::Approx(1.0));

	// walk_right: trajectory 0 is (1.5 * 0.33, 0), root velocity (1.5, 0).
	const int right = db->get_frame_at(2, 0.5);
	PackedFloat32Array r = _features(db, right);
	CHECK(r[B + 0] == doctest::Approx(1.5 * 0.33).epsilon(0.01));
	CHECK(r[B + 1] == doctest::Approx(0.0));
	CHECK(r[B + 2] == doctest::Approx(0.0)); // The root does not turn: facing stays +Z.
	CHECK(r[B + 3] == doctest::Approx(1.0));
	CHECK(db->get_frame_root_velocity(right).x == doctest::Approx(1.5).epsilon(0.01));
	CHECK(db->get_frame_root_velocity(right).y == doctest::Approx(0.0));

	// stop at t = 0: trajectory 2 z == 1.5 * 1.0 - 0.5 == 1.0.
	PackedFloat32Array s = _features(db, db->get_frame_at(3, 0.0));
	CHECK(s[B + 9] == doctest::Approx(1.0));
	CHECK(s[B + 8] == doctest::Approx(0.0));

	// idle: every trajectory position is 0.
	const MotionMatchingDatabase::Clip &idle = db->get_clip(0);
	for (int i = 0; i < idle.frame_count; i++) {
		PackedFloat32Array g = _features(db, idle.first_frame + i);
		for (int j = 0; j < 3; j++) {
			CHECK(g[B + 4 * j] == doctest::Approx(0.0));
			CHECK(g[B + 4 * j + 1] == doctest::Approx(0.0));
		}
	}

	// A database with only "idle" (every trajectory and foot column constant, so zero standard deviation)
	// bakes OK and every value of every get_frame_row() is finite.
	Ref<MotionMatchingDatabase> idle_db = make_character_database();
	TypedArray<StringName> only_idle;
	only_idle.push_back(StringName("idle"));
	idle_db->set_animations(only_idle);
	REQUIRE(idle_db->bake(character.tree) == OK);
	REQUIRE(idle_db->get_frame_count() == 30);
	bool all_finite = true;
	for (int i = 0; i < idle_db->get_frame_count(); i++) {
		const float *row = idle_db->get_frame_row(i);
		for (int c = 0; c < 30; c++) {
			all_finite = all_finite && Math::is_finite(row[c]);
		}
	}
	CHECK(all_finite);
}

TEST_CASE("[MotionMatching][SceneTree] Bake: disabled tracks are skipped") {
	TestCharacter character = make_character();
	// A copy of walk_fwd whose FootL position track is disabled, as the mixer would skip it.
	Ref<Animation> walk_fwd = character.tree->get_animation("walk_fwd");
	Ref<Animation> copy = walk_fwd->duplicate();
	const int foot_track = copy->find_track(NodePath("Skeleton:FootL"), Animation::TYPE_POSITION_3D);
	REQUIRE(foot_track >= 0);
	copy->track_set_enabled(foot_track, false);
	character.library->add_animation("walk_fwd_no_foot_l", copy);

	Ref<MotionMatchingDatabase> db = make_character_database();
	TypedArray<StringName> animations;
	animations.push_back(StringName("walk_fwd_no_foot_l"));
	db->set_animations(animations);
	REQUIRE(db->bake(character.tree) == OK);

	// Near t = 0.25 the enabled track would put FootL at z = 0.3 sin(2 pi t), about 0.3; FootL keeps
	// its rest instead, (0.2, -1, 0) under the hips at (0, 1, 0): (0.2, 0, 0) relative to the root,
	// not moving.
	const int frame = db->get_frame_at(0, 0.25);
	const double t = db->get_frame_time(frame);
	PackedFloat32Array f = _features(db, frame);
	CHECK(f[0] == doctest::Approx(0.2));
	CHECK(f[1] == doctest::Approx(0.0));
	CHECK(f[2] == doctest::Approx(0.0));
	CHECK(f[5] == doctest::Approx(0.0)); // FootL velocity z.
	// FootR's track is still enabled and the root still moves.
	CHECK(f[8] == doctest::Approx(-0.3 * Math::sin(Math::TAU * t)));
	CHECK(f[18 + 1] == doctest::Approx(1.5 * 0.33).epsilon(0.01));
}

// Expects p_db->bake(p_mixer) to fail with an error containing p_text and to keep the old data.
static void check_bake_fails(const Ref<MotionMatchingDatabase> &p_db, AnimationMixer *p_mixer, const String &p_text) {
	INFO("Expected a bake error containing: ", p_text);
	const int frames = p_db->get_frame_count();
	const uint32_t fingerprint = p_db->get_fingerprint();
	const uint32_t version = p_db->get_bake_version();
	ERR_PRINT_OFF;
	const Error err = p_db->bake(p_mixer);
	ERR_PRINT_ON;
	CHECK(err == FAILED);
	bool found = false;
	for (const String &error : p_db->get_bake_errors()) {
		found = found || error.contains(p_text);
	}
	CHECK(found);
	CHECK(p_db->get_frame_count() == frames);
	CHECK(p_db->get_fingerprint() == fingerprint);
	CHECK(p_db->get_bake_version() == version);
}

TEST_CASE("[MotionMatching][SceneTree] Bake: errors keep the old data") {
	TestCharacter character = make_character();
	Ref<MotionMatchingDatabase> db = make_character_database();
	REQUIRE(db->bake(character.tree) == OK);
	REQUIRE(db->get_frame_count() == 136);
	const TypedArray<StringName> animations = db->get_animations();
	const PackedStringArray bones = db->get_feature_bones();
	const PackedFloat32Array times = db->get_trajectory_times();

	check_bake_fails(db, nullptr, "AnimationMixer");

	character.tree->set_root_motion_track(NodePath());
	check_bake_fails(db, character.tree, "root_motion_track");
	character.tree->set_root_motion_track(NodePath("Skeleton:Nope"));
	check_bake_fails(db, character.tree, "Skeleton:Nope");
	character.tree->set_root_motion_track(NodePath("AnimationTree:Root")); // Not a Skeleton3D.
	check_bake_fails(db, character.tree, "AnimationTree:Root");
	character.tree->set_root_motion_track(NodePath("Skeleton:Root"));

	TypedArray<StringName> with_missing = animations.duplicate();
	with_missing.push_back(StringName("missing"));
	db->set_animations(with_missing);
	check_bake_fails(db, character.tree, "missing");
	db->set_animations(animations);

	PackedStringArray with_tail = bones;
	with_tail.push_back("Tail");
	db->set_feature_bones(with_tail);
	check_bake_fails(db, character.tree, "Tail");
	db->set_feature_bones(bones);

	db->set_animations(TypedArray<StringName>());
	check_bake_fails(db, character.tree, "no animations");
	db->set_animations(animations);

	db->set_feature_bones(PackedStringArray());
	check_bake_fails(db, character.tree, "no feature bones");
	db->set_feature_bones(bones);

	db->set_trajectory_times(PackedFloat32Array());
	check_bake_fails(db, character.tree, "no trajectory times");
	PackedFloat32Array with_zero = times;
	with_zero.push_back(0.0f);
	db->set_trajectory_times(with_zero);
	check_bake_fails(db, character.tree, "trajectory time 0.0 ");
	db->set_trajectory_times(times);

	db->set_sample_rate(0.0f);
	check_bake_fails(db, character.tree, "sample rate 0.0 ");
	db->set_sample_rate(30.0f);

	// "stop" is 1.5 s long: with a trajectory time of 2 s none of its frames has a real future.
	TypedArray<StringName> only_stop;
	only_stop.push_back(StringName("stop"));
	db->set_animations(only_stop);
	PackedFloat32Array two_seconds;
	two_seconds.push_back(2.0f);
	db->set_trajectory_times(two_seconds);
	check_bake_fails(db, character.tree, "searchable");
	db->set_trajectory_times(times);

	Ref<Animation> tiny = _make_clip(0.01, Animation::LOOP_NONE);
	character.library->add_animation("tiny", tiny);
	TypedArray<StringName> with_tiny = animations.duplicate();
	with_tiny.push_back(StringName("tiny"));
	db->set_animations(with_tiny);
	check_bake_fails(db, character.tree, "tiny");

	// The errors are those of the last call: a good bake clears them.
	db->set_animations(animations);
	CHECK(db->bake(character.tree) == OK);
	CHECK(db->get_bake_errors().is_empty());
	CHECK(db->matches(character.tree));
}

TEST_CASE("[MotionMatching][SceneTree] Fingerprint") {
	TestCharacter character = make_character();
	Ref<MotionMatchingDatabase> db = make_character_database();
	REQUIRE(db->bake(character.tree) == OK);
	CHECK(db->matches(character.tree));
	CHECK(db->get_fingerprint() == MotionMatchingBaker::compute_fingerprint(*db.ptr(), character.tree));

	const TypedArray<StringName> animations = db->get_animations();
	const PackedStringArray bones = db->get_feature_bones();
	const PackedFloat32Array times = db->get_trajectory_times();
	PackedStringArray two_bones;
	two_bones.push_back("FootL");
	two_bones.push_back("FootR");
	PackedFloat32Array other_times;
	other_times.push_back(0.5f);
	TypedArray<StringName> three_animations = animations.duplicate();
	three_animations.remove_at(0);
	Ref<Animation> walk_fwd = character.tree->get_animation("walk_fwd");
	Ref<Animation> stop = character.tree->get_animation("stop");

	// Change p_change (p_apply) or undo it (!p_apply); returns its name.
	auto change = [&](int p_change, bool p_apply) -> const char * {
		switch (p_change) {
			case 0:
				db->set_sample_rate(p_apply ? 24.0f : 30.0f);
				return "sample_rate";
			case 1:
				db->set_bone_position_weight(p_apply ? 2.0f : 0.5f);
				return "bone_position_weight";
			case 2:
				db->set_bone_velocity_weight(p_apply ? 2.0f : 0.5f);
				return "bone_velocity_weight";
			case 3:
				db->set_trajectory_position_weight(p_apply ? 2.0f : 1.0f);
				return "trajectory_position_weight";
			case 4:
				db->set_trajectory_facing_weight(p_apply ? 2.0f : 1.5f);
				return "trajectory_facing_weight";
			case 5:
				db->set_feature_bones(p_apply ? two_bones : bones);
				return "feature_bones";
			case 6:
				db->set_trajectory_times(p_apply ? other_times : times);
				return "trajectory_times";
			case 7:
				db->set_animations(p_apply ? three_animations : animations);
				return "animations";
			case 8:
				character.tree->set_root_motion_track(NodePath(p_apply ? "Skeleton:Hips" : "Skeleton:Root"));
				return "root_motion_track";
			case 9:
				walk_fwd->set_length(p_apply ? 0.9 : 1.0);
				return "clip length";
			case 10:
				stop->set_loop_mode(p_apply ? Animation::LOOP_LINEAR : Animation::LOOP_NONE);
				return "clip loop mode";
		}
		return nullptr;
	};
	// Each change makes the database stale and a re-bake makes it match again; so does undoing it.
	for (int i = 0;; i++) {
		const char *name = change(i, true);
		if (name == nullptr) {
			break;
		}
		INFO("Changed: ", name);
		CHECK_FALSE(db->matches(character.tree));
		CHECK(db->bake(character.tree) == OK);
		CHECK(db->matches(character.tree));
		change(i, false);
		CHECK_FALSE(db->matches(character.tree));
		CHECK(db->bake(character.tree) == OK);
		CHECK(db->matches(character.tree));
	}

	// A second character has the same clip names, lengths and loop modes and the same track.
	TestCharacter second = make_character();
	CHECK(db->matches(second.tree));
}

TEST_CASE("[MotionMatching] Trajectory prediction") {
	using T = MotionMatchingTrajectory;
	CHECK(T::predict_position(Vector2(0, 2), Vector2(3, 0), 0.25f, 0.0f).is_zero_approx());
	// Already at the desired velocity: a straight line.
	CHECK(T::predict_position(Vector2(0, 1.5), Vector2(0, 1.5), 0.25f, 0.67f).is_equal_approx(Vector2(0, 1.5 * 0.67)));
	// From rest: behind the straight line, never beyond it, and monotonic in time.
	Vector2 p = T::predict_position(Vector2(), Vector2(0, 1.5), 0.25f, 0.33f);
	CHECK(p.y > 0.0f);
	CHECK(p.y < 1.5f * 0.33f);
	float previous = 0.0f;
	for (int i = 1; i <= 40; i++) {
		const float z = T::predict_position(Vector2(), Vector2(0, 1.5), 0.25f, i * 0.05f).y;
		CHECK(z > previous);
		CHECK(z < 1.5f * i * 0.05f);
		previous = z;
	}
	// The velocity has converged after many halflives: the lag is the constant 2 d / y.
	// Compare predict_position(t = 20) - predict_position(t = 19) with desired * 1.
	const Vector2 step = T::predict_position(Vector2(), Vector2(0, 1.5), 0.25f, 20.0f) - T::predict_position(Vector2(), Vector2(0, 1.5), 0.25f, 19.0f);
	CHECK(step.is_equal_approx(Vector2(0, 1.5)));
	const float y = 2.0f * (float)Math::LN2 / 0.25f;
	CHECK(T::predict_position(Vector2(), Vector2(0, 1.5), 0.25f, 20.0f).y == doctest::Approx(1.5f * 20.0f - 1.5f * 2.0f / y));

	CHECK(T::predict_angle(1.0f, 0.15f, 0.0f) == doctest::Approx(0.0f));
	CHECK(T::predict_angle(1.0f, 0.15f, 10.0f) == doctest::Approx(1.0f));
	CHECK(T::predict_angle(-1.0f, 0.15f, 0.15f) < 0.0f);
	// Monotonic from 0 towards the goal.
	CHECK(T::predict_angle(1.0f, 0.15f, 0.1f) < T::predict_angle(1.0f, 0.15f, 0.2f));
	CHECK(T::predict_angle(1.0f, 0.15f, 0.2f) < 1.0f);
	// A halflife of 0 is clamped, not a division by zero: results are finite.
	CHECK(Math::is_finite(T::predict_angle(1.0f, 0.0f, 0.5f)));
	CHECK(T::predict_angle(1.0f, 0.0f, 0.5f) == doctest::Approx(1.0f));
	const Vector2 clamped = T::predict_position(Vector2(0, 2), Vector2(3, 0), 0.0f, 0.5f);
	CHECK(Math::is_finite(clamped.x));
	CHECK(Math::is_finite(clamped.y));
	CHECK(clamped.x == doctest::Approx(1.5f).epsilon(0.001)); // The velocity converges at once: desired * t.
	CHECK(clamped.y == doctest::Approx(0.0f).epsilon(0.01));
}

static bool _all_finite(const float *p_values, int p_count) {
	bool finite = true;
	for (int i = 0; i < p_count; i++) {
		finite = finite && Math::is_finite(p_values[i]);
	}
	return finite;
}

TEST_CASE("[MotionMatching] Trajectory build") {
	using T = MotionMatchingTrajectory;
	PackedFloat32Array times;
	times.push_back(0.33f);
	times.push_back(0.67f);
	times.push_back(1.0f);
	float zero[12];
	T::build(Vector2(), Vector2(), Vector2(), 0.27f, 0.1f, times, zero);
	CHECK(_all_finite(zero, 12));
	// Zero velocity, zero desired, zero facing: positions 0, facings (0, 1).
	for (int i = 0; i < 3; i++) {
		CHECK(zero[4 * i + 0] == doctest::Approx(0.0f));
		CHECK(zero[4 * i + 1] == doctest::Approx(0.0f));
		CHECK(zero[4 * i + 2] == doctest::Approx(0.0f));
		CHECK(zero[4 * i + 3] == doctest::Approx(1.0f));
	}

	// Desired velocity (1.5, 0), no facing: turns to face the velocity.
	float turning[12];
	T::build(Vector2(), Vector2(1.5f, 0), Vector2(), 0.27f, 0.1f, times, turning);
	CHECK(_all_finite(turning, 12));
	CHECK(turning[0] > 0.0f);
	CHECK(turning[1] == doctest::Approx(0.0f)); // Desired velocity has no z.
	CHECK(turning[4 * 2 + 2] > 0.9f);
	CHECK(turning[4 * 2 + 0] > turning[0]);
	for (int i = 0; i < 3; i++) {
		CHECK(turning[4 * i + 2] * turning[4 * i + 2] + turning[4 * i + 3] * turning[4 * i + 3] == doctest::Approx(1.0f));
	}

	// Desired velocity (1.5, 0), desired facing (0, 1): every facing is (0, 1) (strafing).
	float strafing[12];
	T::build(Vector2(), Vector2(1.5f, 0), Vector2(0, 1), 0.27f, 0.1f, times, strafing);
	CHECK(_all_finite(strafing, 12));
	for (int i = 0; i < 3; i++) {
		CHECK(strafing[4 * i + 2] == doctest::Approx(0.0f));
		CHECK(strafing[4 * i + 3] == doctest::Approx(1.0f));
	}
	CHECK(strafing[8] > 0.0f);

	// Non-finite inputs give the output of zero.
	float bad[12];
	T::build(Vector2(NAN, INFINITY), Vector2(NAN, NAN), Vector2(INFINITY, NAN), 0.27f, 0.1f, times, bad);
	CHECK(_all_finite(bad, 12));
	for (int i = 0; i < 12; i++) {
		CHECK(bad[i] == doctest::Approx(zero[i]));
	}
	T::build(Vector2(), Vector2(INFINITY, NAN), Vector2(), 0.27f, 0.1f, times, bad);
	for (int i = 0; i < 12; i++) {
		CHECK(bad[i] == doctest::Approx(zero[i]));
	}
	T::build(Vector2(), Vector2(NAN, NAN), Vector2(), 0.27f, 0.1f, times, bad);
	for (int i = 0; i < 12; i++) {
		CHECK(bad[i] == doctest::Approx(zero[i]));
	}

	// A vector with one non-finite component is treated as zero as a whole.
	float half_bad[12];
	T::build(Vector2(), Vector2(NAN, 1.0f), Vector2(), 0.27f, 0.1f, times, half_bad);
	for (int i = 0; i < 12; i++) {
		CHECK(half_bad[i] == doctest::Approx(zero[i]));
	}
	T::build(Vector2(1.0f, INFINITY), Vector2(), Vector2(1.0f, NAN), 0.27f, 0.1f, times, half_bad);
	for (int i = 0; i < 12; i++) {
		CHECK(half_bad[i] == doctest::Approx(zero[i]));
	}

	// A desired facing wins over the desired velocity; a tiny velocity does not turn the character.
	float tiny[12];
	T::build(Vector2(), Vector2(0.005f, 0), Vector2(), 0.27f, 0.1f, times, tiny);
	CHECK(tiny[11] == doctest::Approx(1.0f));
	CHECK(tiny[10] == doctest::Approx(0.0f));
}

TEST_CASE("[MotionMatching] Blend stack weights") {
	Ref<MotionMatchingDatabase> db = make_table();
	Ref<AnimationNodeMotionMatchingPlayback> pb;
	pb.instantiate();
	const double blend = 0.3;

	const auto check_sum = [&]() {
		float sum = 0.0f;
		for (int i = 0; i < pb->get_entry_count(); i++) {
			const float w = pb->get_entry_weight(i, blend);
			CHECK(w >= 0.0f);
			sum += w;
		}
		CHECK(sum == doctest::Approx(1.0f));
	};

	CHECK(pb->is_empty());
	pb->push(0, "a", 0.0);
	CHECK(pb->get_entry_weight(0, blend) == doctest::Approx(1.0f));
	pb->push(1, "b", 0.0);
	CHECK(pb->get_entry_weight(1, blend) == doctest::Approx(0.0f));
	CHECK(pb->get_entry_weight(0, blend) == doctest::Approx(1.0f));
	pb->advance(0.15, *db.ptr(), blend);
	CHECK(pb->get_entry_weight(1, blend) == doctest::Approx(0.5f));
	CHECK(pb->get_entry_weight(0, blend) == doctest::Approx(0.5f));
	pb->advance(0.15, *db.ptr(), blend);
	CHECK(pb->get_entry_count() == 1); // The hidden entry is gone.
	CHECK(pb->get_current_animation() == StringName("b"));
	CHECK(pb->get_entry_weight(0, blend) == doctest::Approx(1.0f));

	// Push three more at 0.05 s intervals: the weights sum to 1 after every push and advance.
	for (int i = 0; i < 3; i++) {
		pb->push(i % 2, "c", 0.0);
		check_sum();
		pb->advance(0.05, *db.ptr(), blend);
		check_sum();
	}
	CHECK(pb->get_entry_count() == 4);

	// A fifth push while four are still fading drops the oldest.
	pb->push(0, "e", 0.0);
	CHECK(pb->get_entry_count() == 4);
	CHECK(pb->get_current_animation() == StringName("e"));
	check_sum();
	pb->advance(0.05, *db.ptr(), blend);
	check_sum();
	pb->advance(0.07, *db.ptr(), blend);
	check_sum();
	pb->advance(10.0, *db.ptr(), blend);
	CHECK(pb->get_entry_count() == 1);
	check_sum();

	// A fade completes in exactly blend_time.
	pb->reset();
	pb->push(0, "a", 0.0);
	pb->push(1, "b", 0.0);
	pb->advance(blend, *db.ptr(), blend);
	CHECK(pb->get_entry_count() == 1);
	CHECK(pb->get_current_animation() == StringName("b"));

	// Blend time 0: the newest entry has weight 1 immediately and the others go on advance.
	pb->reset();
	pb->push(0, "a", 0.0);
	pb->push(1, "b", 0.0);
	CHECK(pb->get_entry_weight(1, 0.0) == doctest::Approx(1.0f));
	CHECK(pb->get_entry_weight(0, 0.0) == doctest::Approx(0.0f));
	pb->advance(0.01, *db.ptr(), 0.0);
	CHECK(pb->get_entry_count() == 1);
	CHECK(pb->get_entry_weight(0, 0.0) == doctest::Approx(1.0f));
}

TEST_CASE("[MotionMatching] Blend stack time") {
	Ref<MotionMatchingDatabase> db = make_table();
	Ref<AnimationNodeMotionMatchingPlayback> pb;
	pb.instantiate();
	const double blend = 0.3;

	// A looping clip wraps.
	pb->push(0, "a", 0.0);
	pb->advance(5.0 / 30.0, *db.ptr(), blend);
	CHECK(pb->get_entry(0).time == doctest::Approx(1.0 / 30.0));
	CHECK(pb->get_entry(0).wrapped);
	CHECK(pb->get_entry(0).last_delta == doctest::Approx(5.0 / 30.0));
	pb->advance(1.0 / 30.0, *db.ptr(), blend);
	CHECK_FALSE(pb->get_entry(0).wrapped);

	// A clip that does not loop stops at its end.
	pb->reset();
	pb->push(1, "b", 0.0);
	pb->advance(1.0, *db.ptr(), blend);
	CHECK(pb->get_entry(0).time == doctest::Approx(3.0 / 30.0));
	CHECK(pb->get_entry(0).last_delta == doctest::Approx(3.0 / 30.0));
	CHECK_FALSE(pb->get_entry(0).wrapped);
	pb->advance(1.0, *db.ptr(), blend);
	CHECK(pb->get_entry(0).time == doctest::Approx(3.0 / 30.0));
	CHECK(pb->get_entry(0).last_delta == doctest::Approx(0.0));

	// A pushed entry has not moved.
	pb->reset();
	pb->push(0, "a", 1.0 / 30.0);
	pb->advance(0.01, *db.ptr(), blend);
	pb->push(1, "b", 0.0);
	CHECK(pb->get_entry(1).last_delta == doctest::Approx(0.0));
	CHECK_FALSE(pb->get_entry(1).wrapped);
	CHECK(pb->get_entry(1).fade_elapsed == doctest::Approx(0.0));

	// A zero delta changes no time and no fade.
	const double time_a = pb->get_entry(0).time;
	const double time_b = pb->get_entry(1).time;
	const double fade_b = pb->get_entry(1).fade_elapsed;
	const double since = pb->time_since_search;
	pb->advance(0.0, *db.ptr(), blend);
	CHECK(pb->get_entry_count() == 2);
	CHECK(pb->get_entry(0).time == time_a);
	CHECK(pb->get_entry(1).time == time_b);
	CHECK(pb->get_entry(1).fade_elapsed == fade_b);
	CHECK(pb->time_since_search == since);
	CHECK(pb->get_entry(1).last_delta == 0.0);
	CHECK(pb->get_entry_weight(1, blend) == doctest::Approx(0.0f));
	pb->advance(-1.0, *db.ptr(), blend); // A negative delta counts as zero.
	CHECK(pb->get_entry(1).time == time_b);
	CHECK(pb->get_entry(1).fade_elapsed == fade_b);
	pb->advance(INFINITY, *db.ptr(), blend); // So does an infinite one.
	CHECK(pb->get_entry_count() == 2);
	CHECK(pb->get_entry(0).time == time_a);
	CHECK(pb->get_entry(1).time == time_b);
	CHECK(pb->get_entry(1).fade_elapsed == fade_b);
	CHECK(pb->time_since_search == since);
	// A zero delta with a zero blend time removes what any advance with that blend time removes.
	pb->advance(0.0, *db.ptr(), 0.0);
	CHECK(pb->get_entry_count() == 1);

	// The search timer follows the delta.
	pb->reset();
	pb->push(0, "a", 0.0);
	pb->advance(0.125, *db.ptr(), blend);
	CHECK(pb->time_since_search == doctest::Approx(0.125));

	// A long delta on a four-entry stack leaves one entry inside its clip.
	pb->reset();
	pb->push(0, "a", 0.0);
	pb->push(1, "b", 0.0);
	pb->push(0, "c", 0.0);
	pb->push(1, "d", 0.0);
	CHECK(pb->get_entry_count() == 4);
	pb->advance(1.0, *db.ptr(), blend);
	CHECK(pb->get_entry_count() == 1);
	CHECK(pb->get_entry_weight(0, blend) == doctest::Approx(1.0f));
	CHECK(pb->get_entry(0).time >= 0.0);
	CHECK(pb->get_entry(0).time <= db->get_clip(pb->get_entry(0).clip).length);

	// An empty stack advances without trouble.
	pb->reset();
	pb->advance(1.0, *db.ptr(), blend);
	CHECK(pb->is_empty());

	// reset() clears the search state too.
	pb->push(0, "a", 0.5 / 30.0);
	pb->advance(0.01, *db.ptr(), blend);
	pb->request_search();
	pb->reset();
	CHECK(pb->is_empty());
	CHECK(pb->get_current_animation() == StringName());
	CHECK(pb->get_current_time() == 0.0);
	CHECK(pb->time_since_search == 0.0);
	CHECK_FALSE(pb->search_requested);
}

TEST_CASE("[MotionMatching] Playback is local to the scene") {
	Ref<AnimationNodeMotionMatchingPlayback> pb;
	pb.instantiate();
	CHECK(pb->is_local_to_scene());
	pb->request_search();
	CHECK(pb->search_requested);
	pb->push(0, "a", 0.25);
	CHECK(pb->get_current_time() == doctest::Approx(0.25));
}

TEST_CASE("[MotionMatching] Node defaults and parameters") {
	Ref<AnimationNodeMotionMatching> node;
	node.instantiate();
	CHECK(node->get_database().is_null());
	CHECK(node->get_blend_time() == doctest::Approx(0.3));
	CHECK(node->get_search_interval() == doctest::Approx(0.1));
	CHECK(node->get_velocity_halflife() == doctest::Approx(0.25));
	CHECK(node->get_facing_halflife() == doctest::Approx(0.15));
	CHECK(node->get_caption() == "MotionMatching");

	LocalVector<PropertyInfo> parameters;
	node->get_parameter_list(&parameters);
	bool has_playback = false;
	bool has_velocity = false;
	bool has_facing = false;
	for (const PropertyInfo &parameter : parameters) {
		if (parameter.name == "playback") {
			has_playback = true;
			CHECK(parameter.type == Variant::OBJECT);
			CHECK(parameter.hint == PROPERTY_HINT_RESOURCE_TYPE);
			CHECK(parameter.hint_string == "AnimationNodeMotionMatchingPlayback");
			CHECK(parameter.usage == (PROPERTY_USAGE_EDITOR | PROPERTY_USAGE_ALWAYS_DUPLICATE));
		} else if (parameter.name == "desired_velocity") {
			has_velocity = true;
			CHECK(parameter.type == Variant::VECTOR3);
		} else if (parameter.name == "desired_facing") {
			has_facing = true;
			CHECK(parameter.type == Variant::VECTOR3);
		}
	}
	CHECK(has_playback);
	CHECK(has_velocity);
	CHECK(has_facing);
	CHECK(node->get_parameter_default_value("desired_velocity") == Variant(Vector3()));
	CHECK(node->get_parameter_default_value("desired_facing") == Variant(Vector3()));
	// A new playback each time: trees sharing the node never share one.
	Ref<AnimationNodeMotionMatchingPlayback> first = node->get_parameter_default_value("playback");
	Ref<AnimationNodeMotionMatchingPlayback> second = node->get_parameter_default_value("playback");
	CHECK(first.is_valid());
	CHECK(second.is_valid());
	CHECK(first != second);
	CHECK(node->is_parameter_read_only("playback"));
	CHECK_FALSE(node->is_parameter_read_only("desired_velocity"));
}

// The node tests: p_node becomes the root of the character's tree, which is processed manually
// and stepped at 60 Hz. The fixture's clips are strafes (the root never turns), so the desired
// facing is +Z. Returns the tree's playback.
static Ref<AnimationNodeMotionMatchingPlayback> start_tree(AnimationTree *p_tree, const Ref<AnimationNodeMotionMatching> &p_node) {
	p_tree->set_root_animation_node(p_node);
	p_tree->set_callback_mode_process(AnimationMixer::ANIMATION_CALLBACK_MODE_PROCESS_MANUAL);
	p_tree->set_active(true);
	p_tree->set("parameters/desired_facing", Vector3(0, 0, 1));
	Ref<AnimationNodeMotionMatchingPlayback> playback = p_tree->get("parameters/playback");
	CHECK(playback.is_valid());
	return playback;
}

static Ref<AnimationNodeMotionMatching> make_node(const Ref<MotionMatchingDatabase> &p_db) {
	Ref<AnimationNodeMotionMatching> node;
	node.instantiate();
	node->set_database(p_db);
	return node;
}

static void step(AnimationTree *p_tree) {
	p_tree->advance(1.0 / 60.0);
}

static void settle(AnimationTree *p_tree, double p_seconds) {
	const int steps = (int)Math::round(p_seconds * 60.0);
	for (int i = 0; i < steps; i++) {
		step(p_tree);
	}
}

// The stack is not empty, its weights sum to 1 and every entry's time is inside its clip.
static void check_stack(const Ref<AnimationNodeMotionMatchingPlayback> &p_playback, const Ref<MotionMatchingDatabase> &p_db, double p_blend_time) {
	CHECK(p_playback->get_entry_count() >= 1);
	float sum = 0.0f;
	for (int i = 0; i < p_playback->get_entry_count(); i++) {
		sum += p_playback->get_entry_weight(i, p_blend_time);
		const AnimationNodeMotionMatchingPlayback::Entry &entry = p_playback->get_entry(i);
		CHECK(entry.time >= 0.0);
		CHECK(entry.time <= p_db->get_clip(entry.clip).length);
	}
	CHECK(sum == doctest::Approx(1.0f));
}

static bool has_error(AnimationTree *p_tree, const String &p_text) {
	const AnimationNode::InvalidInstance *invalid = p_tree->get_invalid_instances().getptr("parameters/");
	if (invalid == nullptr) {
		return false;
	}
	for (const String &error : invalid->errors) {
		if (error.contains(p_text)) {
			return true;
		}
	}
	return false;
}

TEST_CASE("[MotionMatching][SceneTree] The desired velocity selects the clip") {
	TestCharacter character = make_character();
	Ref<MotionMatchingDatabase> db = make_character_database(true);
	REQUIRE(db->bake(character.tree) == OK);
	AnimationTree *tree = character.tree;
	Ref<AnimationNodeMotionMatchingPlayback> playback = start_tree(tree, make_node(db));
	if (playback.is_null()) {
		return;
	}

	settle(tree, 1.0);
	CHECK(playback->get_current_animation() == StringName("idle"));
	tree->set("parameters/desired_velocity", Vector3(0, 0, 1.5));
	settle(tree, 1.5);
	CHECK(playback->get_current_animation() == StringName("walk_fwd"));
	tree->set("parameters/desired_velocity", Vector3(1.5, 0, 0));
	settle(tree, 1.5);
	CHECK(playback->get_current_animation() == StringName("walk_right"));
	tree->set("parameters/desired_velocity", Vector3());
	settle(tree, 2.5);
	CHECK(playback->get_current_animation() == StringName("idle"));
	CHECK(playback->get_desired_trajectory().size() == 3);
}

TEST_CASE("[MotionMatching][SceneTree] Root motion follows the desired velocity") {
	TestCharacter character = make_character();
	Ref<MotionMatchingDatabase> db = make_character_database(true);
	REQUIRE(db->bake(character.tree) == OK);
	AnimationTree *tree = character.tree;
	Ref<AnimationNodeMotionMatchingPlayback> playback = start_tree(tree, make_node(db));

	tree->set("parameters/desired_velocity", Vector3(0, 0, 1.5));
	settle(tree, 1.5);
	Vector3 sum;
	for (int i = 0; i < 60; i++) {
		step(tree);
		sum += tree->get_root_motion_position();
	}
	CHECK(sum.z == doctest::Approx(1.5).epsilon(0.05));
	CHECK(Math::abs(sum.x) < 0.05);
}

TEST_CASE("[MotionMatching][SceneTree] Search cadence and clip end") {
	TestCharacter character = make_character();
	Ref<MotionMatchingDatabase> db = make_character_database(true);
	REQUIRE(db->bake(character.tree) == OK);
	AnimationTree *tree = character.tree;
	Ref<AnimationNodeMotionMatching> node = make_node(db);
	node->set_search_interval(0.5);
	Ref<AnimationNodeMotionMatchingPlayback> playback = start_tree(tree, node);
	if (playback.is_null()) {
		return;
	}

	// The search runs at the interval, not every frame.
	tree->set("parameters/desired_velocity", Vector3(0, 0, 1.5));
	settle(tree, 1.5);
	int searches = 0;
	for (int i = 0; i < 120; i++) {
		const double before = playback->time_since_search;
		step(tree);
		if (playback->time_since_search < before) {
			searches++;
		}
	}
	CHECK(searches >= 3);
	CHECK(searches <= 5);

	// A requested search runs on the next step, whatever the timer says.
	for (int i = 0; i < 60 && playback->time_since_search != 0.0; i++) {
		step(tree);
	}
	step(tree);
	step(tree);
	CHECK(playback->time_since_search == doctest::Approx(2.0 / 60.0));
	playback->request_search();
	CHECK(playback->search_requested);
	step(tree);
	CHECK(playback->time_since_search == 0.0);
	CHECK_FALSE(playback->search_requested);

	// The end of a clip that does not loop forces a jump.
	TestCharacter second = make_character();
	Ref<MotionMatchingDatabase> stop_db = make_character_database();
	TypedArray<StringName> stop_idle;
	stop_idle.push_back(StringName("stop"));
	stop_idle.push_back(StringName("idle"));
	stop_db->set_animations(stop_idle);
	REQUIRE(stop_db->bake(second.tree) == OK);
	REQUIRE(stop_db->get_clip(0).name == StringName("stop"));
	Ref<AnimationNodeMotionMatching> stop_node = make_node(stop_db);
	Ref<AnimationNodeMotionMatchingPlayback> stop_playback = start_tree(second.tree, stop_node);
	if (stop_playback.is_null()) {
		return;
	}
	settle(second.tree, 0.1);
	const double stop_length = stop_db->get_clip(0).length;
	const double blend_time = stop_node->get_blend_time();
	stop_playback->reset();
	stop_playback->push(0, "stop", stop_length - 0.35);
	bool reached_end = false;
	for (int i = 0; i < 12; i++) {
		step(second.tree);
		for (int j = 0; j < stop_playback->get_entry_count(); j++) {
			const AnimationNodeMotionMatchingPlayback::Entry &entry = stop_playback->get_entry(j);
			CHECK(entry.time >= 0.0);
			CHECK(entry.time <= stop_db->get_clip(entry.clip).length);
			if (entry.animation == StringName("stop") && stop_length - entry.time <= blend_time) {
				// Within blend_time of the end of "stop": the newest entry has left it.
				reached_end = true;
				CHECK(stop_playback->get_current_animation() == StringName("idle"));
			}
		}
	}
	CHECK(reached_end);
	CHECK(stop_playback->get_current_animation() == StringName("idle"));
}

TEST_CASE("[MotionMatching][SceneTree] Two trees share one node and one database") {
	TestCharacter a = make_character();
	TestCharacter b = make_character();
	Ref<MotionMatchingDatabase> db = make_character_database(true);
	REQUIRE(db->bake(a.tree) == OK);
	CHECK(db->matches(b.tree));
	Ref<AnimationNodeMotionMatching> node = make_node(db);
	Ref<AnimationNodeMotionMatchingPlayback> playback_a = start_tree(a.tree, node);
	Ref<AnimationNodeMotionMatchingPlayback> playback_b = start_tree(b.tree, node);
	if (playback_a.is_null() || playback_b.is_null()) {
		return;
	}
	CHECK(playback_a != playback_b);

	a.tree->set("parameters/desired_velocity", Vector3(0, 0, 1.5));
	b.tree->set("parameters/desired_velocity", Vector3(1.5, 0, 0));
	for (int i = 0; i < 90; i++) { // 1.5 s each, interleaved.
		step(a.tree);
		step(b.tree);
	}
	CHECK(playback_a->get_current_animation() == StringName("walk_fwd"));
	CHECK(playback_b->get_current_animation() == StringName("walk_right"));
}

TEST_CASE("[MotionMatching][SceneTree] An unused node does not stop the tree") {
	// A Blend2 at amount 0 between walk_fwd (an AnimationNodeAnimation) and a motion matching
	// node that has no database, or an unbaked one.
	for (int unbaked = 0; unbaked < 2; unbaked++) {
		const char *variant = unbaked ? "Unbaked database" : "No database";
		INFO(variant);
		TestCharacter character = make_character();
		AnimationTree *tree = character.tree;
		Ref<AnimationNodeAnimation> walk;
		walk.instantiate();
		walk->set_animation("walk_fwd");
		Ref<AnimationNodeBlend2> blend;
		blend.instantiate();
		Ref<AnimationNodeBlendTree> blend_tree;
		blend_tree.instantiate();
		blend_tree->add_node("walk", walk);
		blend_tree->add_node("mm", make_node(unbaked ? make_character_database(true) : Ref<MotionMatchingDatabase>()));
		blend_tree->add_node("blend", blend);
		blend_tree->connect_node("blend", 0, "walk");
		blend_tree->connect_node("blend", 1, "mm");
		blend_tree->connect_node("output", 0, "blend");
		tree->set_root_animation_node(blend_tree);
		tree->set_callback_mode_process(AnimationMixer::ANIMATION_CALLBACK_MODE_PROCESS_MANUAL);
		tree->set_active(true);
		tree->set("parameters/blend/blend_amount", 0.0);

		bool valid = true;
		Vector3 sum;
		for (int i = 0; i < 60; i++) {
			step(tree);
			valid = valid && !tree->is_state_invalid();
			sum += tree->get_root_motion_position();
		}
		CHECK(valid);
		CHECK(sum.z == doctest::Approx(1.5).epsilon(0.05));

		// Once the node is blended in, its error stops the tree as usual.
		tree->set("parameters/blend/blend_amount", 1.0);
		step(tree);
		CHECK(tree->is_state_invalid());
	}
}

TEST_CASE("[MotionMatching][SceneTree] A playback parameter of another type is replaced") {
	// The tree keeps its parameter values when its root changes, so after a state machine root
	// is replaced by a motion matching node, `parameters/playback` still holds the state
	// machine's playback.
	TestCharacter character = make_character();
	AnimationTree *tree = character.tree;
	Ref<MotionMatchingDatabase> db = make_character_database(true);
	REQUIRE(db->bake(tree) == OK);
	Ref<AnimationNodeStateMachine> state_machine;
	state_machine.instantiate();
	tree->set_root_animation_node(state_machine);
	tree->set_callback_mode_process(AnimationMixer::ANIMATION_CALLBACK_MODE_PROCESS_MANUAL);
	Ref<AnimationNodeStateMachinePlayback> state_machine_playback = tree->get("parameters/playback");
	CHECK(state_machine_playback.is_valid());

	tree->set_root_animation_node(make_node(db));
	Ref<AnimationNodeStateMachinePlayback> kept = tree->get("parameters/playback");
	CHECK(kept.is_valid());
	tree->set_active(true);
	tree->set("parameters/desired_facing", Vector3(0, 0, 1));
	tree->set("parameters/desired_velocity", Vector3(0, 0, 1.5));
	settle(tree, 1.5);

	Ref<AnimationNodeMotionMatchingPlayback> playback = tree->get("parameters/playback");
	CHECK(playback.is_valid());
	CHECK_FALSE(tree->is_state_invalid());
	if (playback.is_valid()) {
		CHECK(playback->get_current_animation() == StringName("walk_fwd"));
	}
	CHECK(tree->get_root_motion_position().z > 0.0f);
}

TEST_CASE("[MotionMatching][SceneTree] The clip end forces one search per entry") {
	// With a trajectory time shorter than the blend time, the best frame can itself be within
	// blend_time of the end of "stop". The desired velocity is chosen so that it is.
	TestCharacter character = make_character();
	AnimationTree *tree = character.tree;
	Ref<MotionMatchingDatabase> db = make_character_database();
	TypedArray<StringName> stop_idle;
	stop_idle.push_back(StringName("stop"));
	stop_idle.push_back(StringName("idle"));
	db->set_animations(stop_idle);
	PackedFloat32Array short_times;
	short_times.push_back(0.2f);
	db->set_trajectory_times(short_times);
	REQUIRE(db->bake(tree) == OK);
	REQUIRE(db->get_clip(0).name == StringName("stop"));
	Ref<AnimationNodeMotionMatching> node = make_node(db);
	node->set_blend_time(0.3);
	// Long enough that no regular search pushes before the forced one's entry has faded in
	// (the regular searches still run: one at 0.5 s).
	node->set_search_interval(0.5);
	Ref<AnimationNodeMotionMatchingPlayback> playback = start_tree(tree, node);
	if (playback.is_null()) {
		return;
	}
	tree->set("parameters/desired_velocity", Vector3(0, 0, -0.8));
	settle(tree, 0.1);
	const double stop_length = db->get_clip(0).length;
	playback->reset();
	playback->push(0, "stop", stop_length - 0.35);

	int pushes = 0;
	bool pushed_before = false;
	bool consecutive = false;
	bool faded_in = false;
	for (int i = 0; i < 60; i++) {
		step(tree);
		if (playback->is_empty()) {
			CHECK_FALSE(playback->is_empty());
			break;
		}
		const int newest = playback->get_entry_count() - 1;
		const bool pushed = playback->get_entry(newest).fade_elapsed == 0.0; // Pushed during this step.
		consecutive = consecutive || (pushed && pushed_before);
		pushed_before = pushed;
		if (pushed) {
			pushes++;
		} else if (pushes > 0 && playback->get_entry_weight(newest, node->get_blend_time()) == doctest::Approx(1.0f)) {
			faded_in = true;
		}
	}
	CHECK(pushes >= 1);
	CHECK_FALSE(consecutive);
	CHECK(faded_in);
}

// Bakes p_db for p_character's tree and walks, then makes an edit after the bake (p_edit(true)):
// within one search interval the node stops and reports it. Undoing the edit (p_edit(false))
// plays again without a bake.
template <typename F>
static void check_edit_after_bake(TestCharacter &p_character, const Ref<MotionMatchingDatabase> &p_db, F p_edit) {
	AnimationTree *tree = p_character.tree;
	REQUIRE(p_db->bake(tree) == OK);
	Ref<AnimationNodeMotionMatching> node = make_node(p_db);
	Ref<AnimationNodeMotionMatchingPlayback> playback = start_tree(tree, node);
	if (playback.is_null()) {
		return;
	}
	tree->set("parameters/desired_velocity", Vector3(0, 0, 1.5));
	settle(tree, 1.5);
	CHECK_FALSE(tree->is_state_invalid());
	CHECK_FALSE(playback->is_empty());
	const uint32_t version = p_db->get_bake_version();

	p_edit(true);
	CHECK_FALSE(p_db->matches(tree));
	const int interval_steps = (int)Math::ceil(node->get_search_interval() * 60.0) + 1;
	for (int i = 0; i < interval_steps; i++) {
		step(tree);
	}
	CHECK(tree->is_state_invalid());
	CHECK(playback->is_empty());
	CHECK(has_error(tree, "Bake"));
	for (int i = 0; i < 10; i++) {
		step(tree);
		CHECK(tree->is_state_invalid());
		CHECK(tree->get_root_motion_position() == Vector3());
	}
	CHECK(playback->is_empty());

	p_edit(false);
	CHECK(p_db->matches(tree));
	settle(tree, 0.5);
	CHECK(p_db->get_bake_version() == version);
	CHECK_FALSE(tree->is_state_invalid());
	check_stack(playback, p_db, node->get_blend_time());
	CHECK(tree->get_root_motion_position().z > 0.0f);
}

TEST_CASE("[MotionMatching][SceneTree] Errors and restarts") {
	SUBCASE("No database") {
		TestCharacter character = make_character();
		AnimationTree *tree = character.tree;
		Ref<AnimationNodeMotionMatchingPlayback> playback = start_tree(tree, make_node(Ref<MotionMatchingDatabase>()));
		if (playback.is_null()) {
			return;
		}
		tree->set("parameters/desired_velocity", Vector3(0, 0, 1.5));
		for (int i = 0; i < 10; i++) {
			step(tree);
			CHECK(tree->get_root_motion_position() == Vector3());
		}
		CHECK(playback->is_empty());
		CHECK(tree->is_state_invalid());
		CHECK(has_error(tree, "No database"));
	}

	SUBCASE("Unbaked database") {
		TestCharacter character = make_character();
		AnimationTree *tree = character.tree;
		Ref<MotionMatchingDatabase> db = make_character_database(true);
		Ref<AnimationNodeMotionMatchingPlayback> playback = start_tree(tree, make_node(db));
		if (playback.is_null()) {
			return;
		}
		tree->set("parameters/desired_velocity", Vector3(0, 0, 1.5));
		for (int i = 0; i < 10; i++) {
			step(tree);
			CHECK(tree->get_root_motion_position() == Vector3());
		}
		CHECK(playback->is_empty());
		CHECK(tree->is_state_invalid());
		CHECK(has_error(tree, "Bake"));
	}

	SUBCASE("Baked for another tree") {
		TestCharacter first = make_character();
		TestCharacter second = make_character();
		Ref<Animation> second_walk = second.tree->get_animation("walk_fwd");
		second_walk->set_length(0.9); // The second tree's clips differ.
		Ref<MotionMatchingDatabase> db = make_character_database(true);
		REQUIRE(db->bake(first.tree) == OK);
		Ref<AnimationNodeMotionMatchingPlayback> playback = start_tree(first.tree, make_node(db));
		if (playback.is_null()) {
			return;
		}
		first.tree->set("parameters/desired_velocity", Vector3(0, 0, 1.5));
		settle(first.tree, 0.5);
		CHECK_FALSE(playback->is_empty());

		db->set_sample_rate(24.0f);
		REQUIRE(db->bake(second.tree) == OK);
		CHECK_FALSE(db->matches(first.tree));
		for (int i = 0; i < 10; i++) {
			step(first.tree);
			CHECK(first.tree->get_root_motion_position() == Vector3());
		}
		CHECK(playback->is_empty());
		CHECK(first.tree->is_state_invalid());
		CHECK(has_error(first.tree, "Bake"));
	}

	SUBCASE("The sample rate edited after the bake") {
		TestCharacter character = make_character();
		Ref<MotionMatchingDatabase> db = make_character_database(true);
		check_edit_after_bake(character, db, [&](bool p_apply) { db->set_sample_rate(p_apply ? 24.0f : 30.0f); });
	}

	SUBCASE("A clip's length edited in the tree after the bake") {
		TestCharacter character = make_character();
		Ref<MotionMatchingDatabase> db = make_character_database(true);
		Ref<Animation> walk_fwd = character.tree->get_animation("walk_fwd");
		check_edit_after_bake(character, db, [&](bool p_apply) { walk_fwd->set_length(p_apply ? 0.9 : 1.0); });
	}

	SUBCASE("Re-bake while walking") {
		TestCharacter character = make_character();
		AnimationTree *tree = character.tree;
		Ref<MotionMatchingDatabase> db = make_character_database(true);
		REQUIRE(db->bake(tree) == OK);
		Ref<AnimationNodeMotionMatching> node = make_node(db);
		Ref<AnimationNodeMotionMatchingPlayback> playback = start_tree(tree, node);
		if (playback.is_null()) {
			return;
		}
		tree->set("parameters/desired_velocity", Vector3(0, 0, 1.5));
		settle(tree, 1.5);
		REQUIRE(db->bake(tree) == OK);
		step(tree);
		CHECK(playback->get_entry_count() == 1);
		CHECK(playback->get_entry_weight(0, node->get_blend_time()) == doctest::Approx(1.0f));
		settle(tree, 0.5);
		check_stack(playback, db, node->get_blend_time());
		CHECK(tree->has_animation(playback->get_current_animation()));
		CHECK(tree->get_root_motion_position().z > 0.0f);
	}

	SUBCASE("A clip removed from the tree") {
		TestCharacter character = make_character();
		AnimationTree *tree = character.tree;
		Ref<MotionMatchingDatabase> db = make_character_database(true);
		REQUIRE(db->bake(tree) == OK);
		Ref<AnimationNodeMotionMatchingPlayback> playback = start_tree(tree, make_node(db));
		if (playback.is_null()) {
			return;
		}
		tree->set("parameters/desired_velocity", Vector3(0, 0, 1.5));
		settle(tree, 1.5);
		CHECK(playback->get_current_animation() == StringName("walk_fwd"));
		character.library->remove_animation("walk_fwd");
		step(tree);
		CHECK(tree->get_root_motion_position() == Vector3());
		step(tree);
		CHECK(tree->get_root_motion_position() == Vector3());
		CHECK(has_error(tree, "walk_fwd"));
	}

	SUBCASE("Deactivate and reactivate") {
		TestCharacter character = make_character();
		AnimationTree *tree = character.tree;
		Ref<MotionMatchingDatabase> db = make_character_database(true);
		REQUIRE(db->bake(tree) == OK);
		Ref<AnimationNodeMotionMatchingPlayback> playback = start_tree(tree, make_node(db));
		if (playback.is_null()) {
			return;
		}
		tree->set("parameters/desired_velocity", Vector3(0, 0, 1.5));
		settle(tree, 1.5);
		// Turn, so that the stack holds a transition when the tree stops.
		tree->set("parameters/desired_velocity", Vector3(1.5, 0, 0));
		for (int i = 0; i < 60 && playback->get_entry_count() < 2; i++) {
			step(tree);
		}
		CHECK(playback->get_entry_count() >= 2);
		tree->set_active(false);
		tree->set_active(true);
		step(tree);
		CHECK(playback->get_entry_count() == 1);
	}

	SUBCASE("Long, zero and negative steps and bad input") {
		TestCharacter character = make_character();
		AnimationTree *tree = character.tree;
		Ref<MotionMatchingDatabase> db = make_character_database(true);
		REQUIRE(db->bake(tree) == OK);
		Ref<AnimationNodeMotionMatching> node = make_node(db);
		Ref<AnimationNodeMotionMatchingPlayback> playback = start_tree(tree, node);
		if (playback.is_null()) {
			return;
		}
		tree->set("parameters/desired_velocity", Vector3(0, 0, 1.5));
		settle(tree, 1.5);

		tree->advance(1.0);
		check_stack(playback, db, node->get_blend_time());
		tree->advance(0.0);
		check_stack(playback, db, node->get_blend_time());

		// A negative delta counts as zero.
		settle(tree, 0.5);
		const int count = playback->get_entry_count();
		LocalVector<double> times;
		for (int i = 0; i < count; i++) {
			times.push_back(playback->get_entry(i).time);
		}
		tree->advance(-0.1);
		CHECK(playback->get_entry_count() == count);
		for (int i = 0; i < MIN(count, playback->get_entry_count()); i++) {
			CHECK(playback->get_entry(i).time == times[i]);
		}
		// So does an infinite delta: no time becomes NaN.
		tree->advance(INFINITY);
		CHECK(playback->get_entry_count() == count);
		for (int i = 0; i < MIN(count, playback->get_entry_count()); i++) {
			CHECK(playback->get_entry(i).time == times[i]);
		}
		check_stack(playback, db, node->get_blend_time());

		// Non-finite input counts as zero.
		tree->set("parameters/desired_velocity", Vector3(NAN, 0, INFINITY));
		tree->set("parameters/desired_facing", Vector3(INFINITY, 0, NAN));
		settle(tree, 0.5);
		CHECK(Math::is_finite(playback->get_last_cost()));
		CHECK(tree->has_animation(playback->get_current_animation()));
		for (const Vector3 &position : playback->get_desired_trajectory()) {
			CHECK(position.is_finite());
		}
		check_stack(playback, db, node->get_blend_time());
	}

	SUBCASE("No clip continues the pose") {
		TestCharacter character = make_character();
		AnimationTree *tree = character.tree;
		Ref<MotionMatchingDatabase> db = make_character_database();
		TypedArray<StringName> walks;
		walks.push_back(StringName("walk_fwd"));
		walks.push_back(StringName("walk_right"));
		db->set_animations(walks);
		REQUIRE(db->bake(tree) == OK);
		Ref<AnimationNodeMotionMatchingPlayback> playback = start_tree(tree, make_node(db));
		if (playback.is_null()) {
			return;
		}
		settle(tree, 1.0);
		CHECK(tree->has_animation(playback->get_current_animation()));
		CHECK(Math::is_finite(playback->get_last_cost()));
	}
}

} // namespace TestMotionMatching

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

#include "../motion_matching_database.h"

#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/math/random_pcg.h"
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
	CHECK(db->get_bone_position_weight() == doctest::Approx(1.0f));
	CHECK(db->get_bone_velocity_weight() == doctest::Approx(1.0f));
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
	db->set_baked(data);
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

} // namespace TestMotionMatching

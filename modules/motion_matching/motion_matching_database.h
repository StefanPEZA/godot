/**************************************************************************/
/*  motion_matching_database.h                                            */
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

#include "core/io/resource.h"
#include "core/templates/local_vector.h"
#include "core/variant/typed_array.h"

class AnimationMixer;

// Settings, the baked feature table and the search over it. No scene access, except that
// bake() hands the mixer to MotionMatchingBaker.
//
// Column layout of a feature row: with B = get_bone_column_count(), feature bone i has its
// position at 6 * i .. 6 * i + 2 and its velocity at 6 * i + 3 .. 6 * i + 5; trajectory time j
// has its ground position (x, z) at B + 4 * j and its facing (x, z) at B + 4 * j + 2.
class MotionMatchingDatabase : public Resource {
	GDCLASS(MotionMatchingDatabase, Resource);

public:
	struct Clip {
		StringName name;
		int first_frame = 0;
		int frame_count = 0;
		int searchable_count = 0; // Leading frames that find_best() may return.
		double length = 0.0;
		bool loop = false;
	};

	struct BakedData {
		LocalVector<float> features; // frame_count * feature_count, normalised.
		LocalVector<float> offset; // Per column mean.
		LocalVector<float> scale; // Per column weight / group standard deviation.
		LocalVector<Clip> clips;
		LocalVector<Vector2> root_velocities; // Per frame, (x, z) in the character frame.
		// The sample rate of the bake, which turns frames into times. 0 (or any value that is not a
		// positive number) stands for the sample_rate setting at the time set_baked() is called.
		float sample_rate = 0.0f;
		uint32_t fingerprint = 0;
	};

private:
	TypedArray<StringName> animations;
	PackedStringArray feature_bones;
	PackedFloat32Array trajectory_times;
	float sample_rate = 30.0f;
	float bone_position_weight = 0.5f;
	float bone_velocity_weight = 0.5f;
	float trajectory_position_weight = 1.0f;
	float trajectory_facing_weight = 1.5f;

	// The baked table is read-only between set_baked() and clear_baked(). Its row width is the
	// number of baked columns (offset.size()), not the current settings, which may have been
	// edited since the bake; the fingerprint is what detects that.
	BakedData baked;
	int baked_columns = 0;
	int frame_count = 0;
	uint32_t bake_version = 0;
	PackedStringArray bake_errors; // Of the last bake() call.

	static bool _validate(const BakedData &p_data, String &r_error);

	void _set_baked_storage(const Dictionary &p_storage);
	Dictionary _get_baked_storage() const;

protected:
	static void _bind_methods();

public:
	MotionMatchingDatabase();

	void set_animations(const TypedArray<StringName> &p_animations);
	TypedArray<StringName> get_animations() const;
	void set_feature_bones(const PackedStringArray &p_bones);
	PackedStringArray get_feature_bones() const;
	void set_trajectory_times(const PackedFloat32Array &p_times);
	PackedFloat32Array get_trajectory_times() const;
	void set_sample_rate(float p_rate);
	float get_sample_rate() const;
	void set_bone_position_weight(float p_weight);
	float get_bone_position_weight() const;
	void set_bone_velocity_weight(float p_weight);
	float get_bone_velocity_weight() const;
	void set_trajectory_position_weight(float p_weight);
	float get_trajectory_position_weight() const;
	void set_trajectory_facing_weight(float p_weight);
	float get_trajectory_facing_weight() const;

	int get_bone_column_count() const; // 6 * feature_bones.size()
	int get_feature_count() const; // Bone columns + 4 * trajectory_times.size().

	bool is_baked() const;
	// Samples the animations of p_mixer on its skeleton and replaces the baked data with the
	// result. On failure returns FAILED, keeps the previous data and lists the problems in
	// get_bake_errors(). Never call it while p_mixer is processing.
	Error bake(AnimationMixer *p_mixer);
	PackedStringArray get_bake_errors() const; // Of the last bake() call; empty after a success.
	// True when baked and the fingerprint of the bake equals the one computed now for p_mixer.
	bool matches(const AnimationMixer *p_mixer) const;

	// Replaces the baked data, increments the bake version, emits `changed` and returns true.
	// Data whose sizes are inconsistent is rejected (an error is printed), the previous data is
	// kept and false is returned. root_velocities may be empty, in which case every frame
	// reports a zero velocity.
	bool set_baked(const BakedData &p_data);
	void clear_baked();
	uint32_t get_bake_version() const;
	uint32_t get_fingerprint() const;

	int get_frame_count() const;
	int get_clip_count() const;
	const Clip &get_clip(int p_clip) const;
	int get_frame_clip(int p_frame) const; // -1 when out of range.
	// Frames and times convert at the sample rate of the bake, not the current setting.
	double get_frame_time(int p_frame) const; // (p_frame - first_frame) / baked sample rate
	int get_frame_at(int p_clip, double p_time) const; // Nearest sample; wraps a looping clip, clamps others.
	Vector2 get_frame_root_velocity(int p_frame) const;
	const float *get_frame_row(int p_frame) const; // Normalised. nullptr when out of range.
	PackedFloat32Array get_frame_features(int p_frame) const; // De-normalised (bound to script).
	// Columns of a baked row: the size of a query. 0 when not baked. It is the get_feature_count()
	// of the bake, which differs from the current one when the settings were edited since.
	int get_baked_column_count() const;
	// In place, one float per baked column; columns before p_first_column are left as they are.
	void normalize_query(float *r_query, int p_first_column = 0) const;
	// p_query is normalised, one float per baked column. Returns the lowest frame among the
	// searchable ones with the least squared distance over the columns from p_first_column on,
	// or -1 when not baked, when no frame is searchable (possible only with data given to
	// set_baked()) or when p_query is null; r_cost is then untouched.
	int find_best(const float *p_query, int p_first_column, float *r_cost = nullptr) const;
};

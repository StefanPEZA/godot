/**************************************************************************/
/*  motion_matching_database.cpp                                          */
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

#include "motion_matching_database.h"

#include "motion_matching_baker.h"

#include "core/object/class_db.h"
#include "scene/animation/animation_mixer.h"

bool MotionMatchingDatabase::_validate(const BakedData &p_data, String &r_error) {
	const int64_t columns = p_data.offset.size();
	if ((int64_t)p_data.scale.size() != columns) {
		r_error = "offset and scale have different sizes.";
		return false;
	}
	if (p_data.clips.is_empty()) {
		if (!p_data.features.is_empty() || !p_data.root_velocities.is_empty()) {
			r_error = "there are no clips but there are frames.";
			return false;
		}
		return true;
	}
	if (columns < 1) {
		r_error = "there are no feature columns.";
		return false;
	}
	int64_t frames = 0;
	for (const Clip &clip : p_data.clips) {
		if (clip.first_frame != frames) {
			r_error = "clips are not contiguous and in order.";
			return false;
		}
		if (clip.frame_count < 1) {
			r_error = "a clip has no frames.";
			return false;
		}
		if (clip.searchable_count < 0 || clip.searchable_count > clip.frame_count) {
			r_error = "a clip has an invalid searchable frame count.";
			return false;
		}
		frames += clip.frame_count;
		if (frames * columns > INT32_MAX) {
			r_error = "the feature table is too large.";
			return false;
		}
	}
	if ((int64_t)p_data.features.size() != frames * columns) {
		r_error = "the feature table size does not match the clips and columns.";
		return false;
	}
	if (!p_data.root_velocities.is_empty() && (int64_t)p_data.root_velocities.size() != frames) {
		r_error = "there is not one root velocity per frame.";
		return false;
	}
	return true;
}

void MotionMatchingDatabase::set_animations(const TypedArray<StringName> &p_animations) {
	animations = p_animations;
	emit_changed();
}

TypedArray<StringName> MotionMatchingDatabase::get_animations() const {
	return animations;
}

void MotionMatchingDatabase::set_feature_bones(const PackedStringArray &p_bones) {
	feature_bones = p_bones;
	emit_changed();
}

PackedStringArray MotionMatchingDatabase::get_feature_bones() const {
	return feature_bones;
}

void MotionMatchingDatabase::set_trajectory_times(const PackedFloat32Array &p_times) {
	trajectory_times = p_times;
	emit_changed();
}

PackedFloat32Array MotionMatchingDatabase::get_trajectory_times() const {
	return trajectory_times;
}

void MotionMatchingDatabase::set_sample_rate(float p_rate) {
	sample_rate = p_rate;
	emit_changed();
}

float MotionMatchingDatabase::get_sample_rate() const {
	return sample_rate;
}

void MotionMatchingDatabase::set_bone_position_weight(float p_weight) {
	bone_position_weight = p_weight;
	emit_changed();
}

float MotionMatchingDatabase::get_bone_position_weight() const {
	return bone_position_weight;
}

void MotionMatchingDatabase::set_bone_velocity_weight(float p_weight) {
	bone_velocity_weight = p_weight;
	emit_changed();
}

float MotionMatchingDatabase::get_bone_velocity_weight() const {
	return bone_velocity_weight;
}

void MotionMatchingDatabase::set_trajectory_position_weight(float p_weight) {
	trajectory_position_weight = p_weight;
	emit_changed();
}

float MotionMatchingDatabase::get_trajectory_position_weight() const {
	return trajectory_position_weight;
}

void MotionMatchingDatabase::set_trajectory_facing_weight(float p_weight) {
	trajectory_facing_weight = p_weight;
	emit_changed();
}

float MotionMatchingDatabase::get_trajectory_facing_weight() const {
	return trajectory_facing_weight;
}

int MotionMatchingDatabase::get_bone_column_count() const {
	return 6 * feature_bones.size();
}

int MotionMatchingDatabase::get_feature_count() const {
	return get_bone_column_count() + 4 * trajectory_times.size();
}

bool MotionMatchingDatabase::is_baked() const {
	return frame_count > 0;
}

bool MotionMatchingDatabase::set_baked(const BakedData &p_data) {
	String error;
	ERR_FAIL_COND_V_MSG(!_validate(p_data, error), false, vformat("Invalid motion matching bake data: %s", error));

	baked = p_data;
	if (!(baked.sample_rate > 0.0f) || !Math::is_finite(baked.sample_rate)) {
		baked.sample_rate = sample_rate;
	}
	baked_columns = baked.clips.is_empty() ? 0 : (int)baked.offset.size();
	frame_count = 0;
	for (const Clip &clip : baked.clips) {
		frame_count += clip.frame_count;
	}
	bake_version++;
	emit_changed();
	return true;
}

void MotionMatchingDatabase::clear_baked() {
	baked = BakedData();
	baked_columns = 0;
	frame_count = 0;
	bake_version++;
	emit_changed();
}

Error MotionMatchingDatabase::bake(AnimationMixer *p_mixer) {
	// Cleared first, so that a listener of `changed` emitted by set_baked() sees no stale errors.
	bake_errors.clear();
	BakedData data;
	Error error = MotionMatchingBaker::bake(*this, p_mixer, data, bake_errors);
	if (error == OK && !set_baked(data)) {
		bake_errors.push_back("The baked data was inconsistent and was not stored.");
		error = FAILED;
	}
	if (error != OK) {
		ERR_PRINT(vformat("Motion matching bake failed, the previous data is kept:\n%s", String("\n").join(bake_errors)));
		return FAILED;
	}
	return OK;
}

PackedStringArray MotionMatchingDatabase::get_bake_errors() const {
	return bake_errors;
}

bool MotionMatchingDatabase::matches(const AnimationMixer *p_mixer) const {
	return p_mixer != nullptr && is_baked() && baked.fingerprint == MotionMatchingBaker::compute_fingerprint(*this, p_mixer);
}

uint32_t MotionMatchingDatabase::get_bake_version() const {
	return bake_version;
}

uint32_t MotionMatchingDatabase::get_fingerprint() const {
	return baked.fingerprint;
}

int MotionMatchingDatabase::get_frame_count() const {
	return frame_count;
}

int MotionMatchingDatabase::get_clip_count() const {
	return baked.clips.size();
}

const MotionMatchingDatabase::Clip &MotionMatchingDatabase::get_clip(int p_clip) const {
	static const Clip empty_clip;
	ERR_FAIL_INDEX_V(p_clip, (int)baked.clips.size(), empty_clip);
	return baked.clips[p_clip];
}

int MotionMatchingDatabase::get_frame_clip(int p_frame) const {
	if (p_frame < 0 || p_frame >= frame_count) {
		return -1;
	}
	// Clips are contiguous and in frame order.
	for (uint32_t i = 0; i < baked.clips.size(); i++) {
		const Clip &clip = baked.clips[i];
		if (p_frame < clip.first_frame + clip.frame_count) {
			return i;
		}
	}
	return -1;
}

double MotionMatchingDatabase::get_frame_time(int p_frame) const {
	const int clip = get_frame_clip(p_frame);
	if (clip < 0 || !(baked.sample_rate > 0.0f) || !Math::is_finite(baked.sample_rate)) {
		return 0.0;
	}
	return (p_frame - baked.clips[clip].first_frame) / (double)baked.sample_rate;
}

int MotionMatchingDatabase::get_frame_at(int p_clip, double p_time) const {
	ERR_FAIL_INDEX_V(p_clip, (int)baked.clips.size(), -1);
	const Clip &clip = baked.clips[p_clip];
	if (!Math::is_finite(p_time) || !(baked.sample_rate > 0.0f) || !Math::is_finite(baked.sample_rate)) {
		return clip.first_frame;
	}
	double sample = Math::round(p_time * (double)baked.sample_rate);
	if (clip.loop) {
		sample = Math::fposmod(sample, (double)clip.frame_count);
	} else {
		sample = CLAMP(sample, 0.0, (double)(clip.frame_count - 1));
	}
	return clip.first_frame + CLAMP((int)sample, 0, clip.frame_count - 1);
}

Vector2 MotionMatchingDatabase::get_frame_root_velocity(int p_frame) const {
	if (p_frame < 0 || (uint32_t)p_frame >= baked.root_velocities.size()) {
		return Vector2();
	}
	return baked.root_velocities[p_frame];
}

const float *MotionMatchingDatabase::get_frame_row(int p_frame) const {
	ERR_FAIL_INDEX_V(p_frame, frame_count, nullptr);
	return baked.features.ptr() + (int64_t)p_frame * baked_columns;
}

PackedFloat32Array MotionMatchingDatabase::get_frame_features(int p_frame) const {
	PackedFloat32Array features;
	if (p_frame < 0 || p_frame >= frame_count) {
		return features;
	}
	features.resize(baked_columns);
	const float *row = get_frame_row(p_frame);
	float *out = features.ptrw();
	for (int c = 0; c < baked_columns; c++) {
		const float scale = baked.scale[c];
		// A column with no weight carries no information: it de-normalises to its mean.
		out[c] = scale != 0.0f ? row[c] / scale + baked.offset[c] : baked.offset[c];
	}
	return features;
}

int MotionMatchingDatabase::get_baked_column_count() const {
	return baked_columns;
}

void MotionMatchingDatabase::normalize_query(float *r_query, int p_first_column) const {
	for (int c = MAX(p_first_column, 0); c < baked_columns; c++) {
		r_query[c] = (r_query[c] - baked.offset[c]) * baked.scale[c];
	}
}

int MotionMatchingDatabase::find_best(const float *p_query, int p_first_column, float *r_cost) const {
	if (frame_count == 0 || baked_columns == 0 || p_query == nullptr) {
		return -1;
	}
	const int columns = baked_columns;
	const int first_column = CLAMP(p_first_column, 0, columns);
	const float *rows = baked.features.ptr();

	int best_frame = -1;
	float best_cost = 0.0f;
	for (const Clip &clip : baked.clips) {
		for (int i = 0; i < clip.searchable_count; i++) {
			const int frame = clip.first_frame + i;
			const float *row = rows + (int64_t)frame * columns;
			float sum = 0.0f;
			bool abandoned = false;
			int c = first_column;
			while (c < columns) {
				// The early exit is checked once per block of columns, not once per column.
				const int block_end = MIN(c + 8, columns);
				for (; c < block_end; c++) {
					const float d = row[c] - p_query[c];
					sum += d * d;
				}
				// A tie keeps the earlier (lower) frame, so a row that is not below the best
				// can be abandoned. The first row is always kept, even for a NaN query.
				if (best_frame != -1 && sum >= best_cost) {
					abandoned = true;
					break;
				}
			}
			if (abandoned) {
				continue;
			}
			if (best_frame == -1 || sum < best_cost) {
				best_frame = frame;
				best_cost = sum;
			}
		}
	}
	if (best_frame != -1 && r_cost != nullptr) {
		*r_cost = best_cost;
	}
	return best_frame;
}

void MotionMatchingDatabase::_set_baked_storage(const Dictionary &p_storage) {
	const PackedStringArray names = p_storage.get("clip_names", PackedStringArray());
	const PackedInt32Array first_frames = p_storage.get("clip_first_frames", PackedInt32Array());
	const PackedInt32Array frame_counts = p_storage.get("clip_frame_counts", PackedInt32Array());
	const PackedInt32Array searchable_counts = p_storage.get("clip_searchable_counts", PackedInt32Array());
	const PackedFloat64Array lengths = p_storage.get("clip_lengths", PackedFloat64Array());
	const PackedByteArray loops = p_storage.get("clip_loops", PackedByteArray());

	const int clip_count = names.size();
	if (clip_count == 0) {
		clear_baked();
		return;
	}
	ERR_FAIL_COND_MSG(first_frames.size() != clip_count || frame_counts.size() != clip_count ||
					searchable_counts.size() != clip_count || lengths.size() != clip_count || loops.size() != clip_count,
			"Invalid motion matching bake data: the clip arrays have different sizes.");

	BakedData data;
	for (int i = 0; i < clip_count; i++) {
		Clip clip;
		clip.name = names[i];
		clip.first_frame = first_frames[i];
		clip.frame_count = frame_counts[i];
		clip.searchable_count = searchable_counts[i];
		clip.length = lengths[i];
		clip.loop = loops[i] != 0;
		data.clips.push_back(clip);
	}
	const PackedFloat32Array features = p_storage.get("features", PackedFloat32Array());
	const PackedFloat32Array offset = p_storage.get("offset", PackedFloat32Array());
	const PackedFloat32Array scale = p_storage.get("scale", PackedFloat32Array());
	const PackedVector2Array root_velocities = p_storage.get("root_velocities", PackedVector2Array());
	data.features = features.span();
	data.offset = offset.span();
	data.scale = scale.span();
	data.root_velocities = root_velocities.span();
	// Missing in data saved before the rate was stored: set_baked() then uses the setting, which
	// is loaded before this property.
	data.sample_rate = (float)(double)p_storage.get("sample_rate", 0.0);
	data.fingerprint = (uint32_t)(int64_t)p_storage.get("fingerprint", 0);
	set_baked(data);
}

Dictionary MotionMatchingDatabase::_get_baked_storage() const {
	Dictionary storage;
	if (!is_baked()) {
		return storage;
	}
	PackedFloat32Array features;
	features.resize(baked.features.size());
	memcpy(features.ptrw(), baked.features.ptr(), baked.features.size() * sizeof(float));
	PackedFloat32Array offset;
	offset.resize(baked.offset.size());
	memcpy(offset.ptrw(), baked.offset.ptr(), baked.offset.size() * sizeof(float));
	PackedFloat32Array scale;
	scale.resize(baked.scale.size());
	memcpy(scale.ptrw(), baked.scale.ptr(), baked.scale.size() * sizeof(float));
	PackedVector2Array root_velocities;
	root_velocities.resize(baked.root_velocities.size());
	for (uint32_t i = 0; i < baked.root_velocities.size(); i++) {
		root_velocities.write[i] = baked.root_velocities[i];
	}

	PackedStringArray names;
	PackedInt32Array first_frames;
	PackedInt32Array frame_counts;
	PackedInt32Array searchable_counts;
	PackedFloat64Array lengths;
	PackedByteArray loops;
	for (const Clip &clip : baked.clips) {
		names.push_back(clip.name);
		first_frames.push_back(clip.first_frame);
		frame_counts.push_back(clip.frame_count);
		searchable_counts.push_back(clip.searchable_count);
		lengths.push_back(clip.length);
		loops.push_back(clip.loop ? 1 : 0);
	}

	storage["features"] = features;
	storage["offset"] = offset;
	storage["scale"] = scale;
	storage["root_velocities"] = root_velocities;
	storage["clip_names"] = names;
	storage["clip_first_frames"] = first_frames;
	storage["clip_frame_counts"] = frame_counts;
	storage["clip_searchable_counts"] = searchable_counts;
	storage["clip_lengths"] = lengths;
	storage["clip_loops"] = loops;
	storage["sample_rate"] = baked.sample_rate;
	storage["fingerprint"] = (int64_t)baked.fingerprint;
	return storage;
}

void MotionMatchingDatabase::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_animations", "animations"), &MotionMatchingDatabase::set_animations);
	ClassDB::bind_method(D_METHOD("get_animations"), &MotionMatchingDatabase::get_animations);
	ClassDB::bind_method(D_METHOD("set_feature_bones", "bones"), &MotionMatchingDatabase::set_feature_bones);
	ClassDB::bind_method(D_METHOD("get_feature_bones"), &MotionMatchingDatabase::get_feature_bones);
	ClassDB::bind_method(D_METHOD("set_trajectory_times", "times"), &MotionMatchingDatabase::set_trajectory_times);
	ClassDB::bind_method(D_METHOD("get_trajectory_times"), &MotionMatchingDatabase::get_trajectory_times);
	ClassDB::bind_method(D_METHOD("set_sample_rate", "rate"), &MotionMatchingDatabase::set_sample_rate);
	ClassDB::bind_method(D_METHOD("get_sample_rate"), &MotionMatchingDatabase::get_sample_rate);
	ClassDB::bind_method(D_METHOD("set_bone_position_weight", "weight"), &MotionMatchingDatabase::set_bone_position_weight);
	ClassDB::bind_method(D_METHOD("get_bone_position_weight"), &MotionMatchingDatabase::get_bone_position_weight);
	ClassDB::bind_method(D_METHOD("set_bone_velocity_weight", "weight"), &MotionMatchingDatabase::set_bone_velocity_weight);
	ClassDB::bind_method(D_METHOD("get_bone_velocity_weight"), &MotionMatchingDatabase::get_bone_velocity_weight);
	ClassDB::bind_method(D_METHOD("set_trajectory_position_weight", "weight"), &MotionMatchingDatabase::set_trajectory_position_weight);
	ClassDB::bind_method(D_METHOD("get_trajectory_position_weight"), &MotionMatchingDatabase::get_trajectory_position_weight);
	ClassDB::bind_method(D_METHOD("set_trajectory_facing_weight", "weight"), &MotionMatchingDatabase::set_trajectory_facing_weight);
	ClassDB::bind_method(D_METHOD("get_trajectory_facing_weight"), &MotionMatchingDatabase::get_trajectory_facing_weight);

	ClassDB::bind_method(D_METHOD("get_bone_column_count"), &MotionMatchingDatabase::get_bone_column_count);
	ClassDB::bind_method(D_METHOD("get_feature_count"), &MotionMatchingDatabase::get_feature_count);
	ClassDB::bind_method(D_METHOD("bake", "mixer"), &MotionMatchingDatabase::bake);
	ClassDB::bind_method(D_METHOD("get_bake_errors"), &MotionMatchingDatabase::get_bake_errors);
	ClassDB::bind_method(D_METHOD("matches", "mixer"), &MotionMatchingDatabase::matches);
	ClassDB::bind_method(D_METHOD("is_baked"), &MotionMatchingDatabase::is_baked);
	ClassDB::bind_method(D_METHOD("clear_baked"), &MotionMatchingDatabase::clear_baked);
	ClassDB::bind_method(D_METHOD("get_bake_version"), &MotionMatchingDatabase::get_bake_version);
	ClassDB::bind_method(D_METHOD("get_fingerprint"), &MotionMatchingDatabase::get_fingerprint);
	ClassDB::bind_method(D_METHOD("get_frame_count"), &MotionMatchingDatabase::get_frame_count);
	ClassDB::bind_method(D_METHOD("get_clip_count"), &MotionMatchingDatabase::get_clip_count);
	ClassDB::bind_method(D_METHOD("get_frame_clip", "frame"), &MotionMatchingDatabase::get_frame_clip);
	ClassDB::bind_method(D_METHOD("get_frame_time", "frame"), &MotionMatchingDatabase::get_frame_time);
	ClassDB::bind_method(D_METHOD("get_frame_at", "clip", "time"), &MotionMatchingDatabase::get_frame_at);
	ClassDB::bind_method(D_METHOD("get_frame_root_velocity", "frame"), &MotionMatchingDatabase::get_frame_root_velocity);
	ClassDB::bind_method(D_METHOD("get_frame_features", "frame"), &MotionMatchingDatabase::get_frame_features);

	ClassDB::bind_method(D_METHOD("_set_baked_storage", "storage"), &MotionMatchingDatabase::_set_baked_storage);
	ClassDB::bind_method(D_METHOD("_get_baked_storage"), &MotionMatchingDatabase::_get_baked_storage);

	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "animations", PROPERTY_HINT_ARRAY_TYPE, "StringName"), "set_animations", "get_animations");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "feature_bones"), "set_feature_bones", "get_feature_bones");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "trajectory_times"), "set_trajectory_times", "get_trajectory_times");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sample_rate", PROPERTY_HINT_RANGE, "1,240,0.1,or_greater,suffix:Hz"), "set_sample_rate", "get_sample_rate");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "bone_position_weight", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater"), "set_bone_position_weight", "get_bone_position_weight");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "bone_velocity_weight", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater"), "set_bone_velocity_weight", "get_bone_velocity_weight");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "trajectory_position_weight", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater"), "set_trajectory_position_weight", "get_trajectory_position_weight");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "trajectory_facing_weight", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater"), "set_trajectory_facing_weight", "get_trajectory_facing_weight");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_baked", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "_set_baked_storage", "_get_baked_storage");
}

MotionMatchingDatabase::MotionMatchingDatabase() {
	trajectory_times.push_back(0.33f);
	trajectory_times.push_back(0.67f);
	trajectory_times.push_back(1.0f);
}

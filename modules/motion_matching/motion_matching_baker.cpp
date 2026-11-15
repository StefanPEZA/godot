/**************************************************************************/
/*  motion_matching_baker.cpp                                             */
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

#include "motion_matching_baker.h"

#include "core/templates/hashfuncs.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/animation/animation_mixer.h"
#include "scene/resources/animation.h"

namespace {

// Frame times are compared with clip boundaries with this tolerance, in seconds.
constexpr double TIME_EPSILON = 1e-6;
// Below this, a facing direction has no direction and a group standard deviation counts as 1.
constexpr real_t SMALL_LENGTH = 1e-5;

struct BoneTracks {
	int position = -1;
	int rotation = -1;
	int scale = -1;
};

// Samples one clip on the skeleton's rest pose and hierarchy.
class ClipSampler {
	const Skeleton3D *skeleton = nullptr;
	const Animation *animation = nullptr;
	LocalVector<BoneTracks> tracks; // Per skeleton bone.
	int root_bone = -1;
	double length = 0.0;
	bool loop = false;
	Transform3D root_end; // R(length).
	Transform3D cycle; // D = R(length) * R(0)^-1, the root's displacement over one loop.

	Transform3D _local_transform(int p_bone, double p_time) const {
		const BoneTracks &bone_tracks = tracks[p_bone];
		const Transform3D rest = skeleton->get_bone_rest(p_bone);
		if (bone_tracks.position < 0 && bone_tracks.rotation < 0 && bone_tracks.scale < 0) {
			return rest;
		}
		Vector3 position = rest.origin;
		Quaternion rotation = rest.basis.get_rotation_quaternion();
		Vector3 scale = rest.basis.get_scale();
		if (bone_tracks.position >= 0) {
			animation->try_position_track_interpolate(bone_tracks.position, p_time, &position);
		}
		if (bone_tracks.rotation >= 0) {
			animation->try_rotation_track_interpolate(bone_tracks.rotation, p_time, &rotation);
		}
		if (bone_tracks.scale >= 0) {
			animation->try_scale_track_interpolate(bone_tracks.scale, p_time, &scale);
		}
		return Transform3D(Basis(rotation, scale), position);
	}

	// The product of the local transforms from the bone's topmost ancestor down to the bone.
	Transform3D _model_transform(int p_bone, double p_time) const {
		Transform3D transform = _local_transform(p_bone, p_time);
		for (int parent = skeleton->get_bone_parent(p_bone); parent >= 0; parent = skeleton->get_bone_parent(parent)) {
			transform = _local_transform(parent, p_time) * transform;
		}
		return transform;
	}

	// The track of p_path and p_type, or -1 when there is none or it is disabled: the mixer skips
	// disabled tracks, so the bone then keeps its rest, as it does when playing.
	int _find_enabled_track(const NodePath &p_path, Animation::TrackType p_type) const {
		const int track = animation->find_track(p_path, p_type);
		return track >= 0 && animation->track_is_enabled(track) ? track : -1;
	}

	// A time inside the clip: wrapped in a looping clip, clamped in another.
	double _clip_time(double p_time) const {
		if (loop) {
			return p_time >= length || p_time < 0.0 ? Math::fposmod(p_time, length) : p_time;
		}
		return CLAMP(p_time, 0.0, length);
	}

public:
	ClipSampler(const Skeleton3D *p_skeleton, const Animation *p_animation, const NodePath &p_skeleton_path, int p_root_bone) :
			skeleton(p_skeleton), animation(p_animation), root_bone(p_root_bone) {
		length = animation->get_length();
		loop = animation->get_loop_mode() == Animation::LOOP_LINEAR;
		const int bone_count = skeleton->get_bone_count();
		tracks.resize(bone_count);
		Vector<StringName> names;
		for (int i = 0; i < p_skeleton_path.get_name_count(); i++) {
			names.push_back(p_skeleton_path.get_name(i));
		}
		for (int bone = 0; bone < bone_count; bone++) {
			Vector<StringName> subnames;
			subnames.push_back(skeleton->get_bone_name(bone));
			const NodePath path(names, subnames, p_skeleton_path.is_absolute());
			tracks[bone].position = _find_enabled_track(path, Animation::TYPE_POSITION_3D);
			tracks[bone].rotation = _find_enabled_track(path, Animation::TYPE_ROTATION_3D);
			tracks[bone].scale = _find_enabled_track(path, Animation::TYPE_SCALE_3D);
		}
		root_end = _model_transform(root_bone, length);
		cycle = root_end * _model_transform(root_bone, 0.0).affine_inverse();
	}

	// R(t): the root bone's model transform. Past the end of a looping clip it continues with the
	// displacement of whole loops, R(t) = D^k * R(t - k * length); past the end of another clip it
	// holds R(length).
	Transform3D root(double p_time) const {
		if (p_time <= length) {
			return _model_transform(root_bone, MAX(p_time, 0.0));
		}
		if (!loop) {
			return root_end;
		}
		const double loops = Math::floor(p_time / length);
		Transform3D transform = _model_transform(root_bone, CLAMP(p_time - loops * length, 0.0, length));
		// D^k by squaring, so a long trajectory time over a short loop stays cheap.
		Transform3D power = cycle;
		Transform3D cycles;
		for (uint64_t k = (uint64_t)loops; k > 0; k >>= 1) {
			if (k & 1) {
				cycles = cycles * power;
			}
			power = power * power;
		}
		return cycles * transform;
	}

	// p(t): the bone's position in the root's frame at the same time.
	Vector3 bone_position(int p_bone, double p_time) const {
		const double time = _clip_time(p_time);
		return _model_transform(root_bone, time).affine_inverse().xform(_model_transform(p_bone, time).origin);
	}
};

} // namespace

Error MotionMatchingBaker::bake(const MotionMatchingDatabase &p_database, AnimationMixer *p_mixer, MotionMatchingDatabase::BakedData &r_data, PackedStringArray &r_errors) {
	r_data = MotionMatchingDatabase::BakedData();
	r_errors.clear();
	if (p_mixer == nullptr) {
		r_errors.push_back("No AnimationMixer was given to bake from.");
		return FAILED;
	}

	const TypedArray<StringName> animation_names = p_database.get_animations();
	const PackedStringArray feature_bones = p_database.get_feature_bones();
	const PackedFloat32Array trajectory_times = p_database.get_trajectory_times();
	const float sample_rate = p_database.get_sample_rate();

	// Settings.
	if (animation_names.is_empty()) {
		r_errors.push_back("There are no animations to bake.");
	}
	if (feature_bones.is_empty()) {
		r_errors.push_back("There are no feature bones.");
	}
	if (trajectory_times.is_empty()) {
		r_errors.push_back("There are no trajectory times.");
	}
	double max_trajectory_time = 0.0;
	for (const float time : trajectory_times) {
		if (!(time > 0.0f) || !Math::is_finite(time)) {
			r_errors.push_back(vformat("The trajectory time %s is not a positive number of seconds.", String::num(time)));
		} else {
			max_trajectory_time = MAX(max_trajectory_time, (double)time);
		}
	}
	const bool sample_rate_valid = sample_rate > 0.0f && Math::is_finite(sample_rate);
	if (!sample_rate_valid) {
		r_errors.push_back(vformat("The sample rate %s is not a positive number of frames per second.", String::num(sample_rate)));
	}

	// The skeleton and the root bone, through the mixer's root motion track.
	const NodePath root_motion_track = p_mixer->get_root_motion_track();
	Skeleton3D *skeleton = nullptr;
	int root_bone = -1;
	NodePath skeleton_path;
	if (root_motion_track.is_empty()) {
		r_errors.push_back("The AnimationMixer has no root_motion_track: set it to the root bone of a Skeleton3D, such as \"Skeleton3D:Root\".");
	} else {
		Vector<StringName> names;
		for (int i = 0; i < root_motion_track.get_name_count(); i++) {
			names.push_back(root_motion_track.get_name(i));
		}
		skeleton_path = NodePath(names, root_motion_track.is_absolute());
		const Node *mixer_root = p_mixer->get_node_or_null(p_mixer->get_root_node());
		if (mixer_root != nullptr && root_motion_track.get_subname_count() == 1 && !names.is_empty()) {
			skeleton = Object::cast_to<Skeleton3D>(mixer_root->get_node_or_null(skeleton_path));
		}
		if (skeleton != nullptr) {
			root_bone = skeleton->find_bone(root_motion_track.get_subname(0));
		}
		if (root_bone < 0) {
			r_errors.push_back(vformat("The root_motion_track \"%s\" does not point at a bone of a Skeleton3D.", String(root_motion_track)));
			skeleton = nullptr;
		}
	}

	LocalVector<int> bones;
	if (skeleton != nullptr) {
		for (const String &name : feature_bones) {
			const int bone = skeleton->find_bone(name);
			if (bone < 0) {
				r_errors.push_back(vformat("The feature bone \"%s\" is not a bone of the Skeleton3D \"%s\".", name, skeleton->get_name()));
			}
			bones.push_back(bone);
		}
	}

	LocalVector<Ref<Animation>> animations;
	for (int i = 0; i < animation_names.size(); i++) {
		const StringName name = animation_names[i];
		const Ref<Animation> animation = p_mixer->get_animation_or_null(name);
		if (animation.is_null()) {
			r_errors.push_back(vformat("The animation \"%s\" is not in the AnimationMixer.", name));
		} else if (sample_rate_valid && animation->get_length() * sample_rate < 1.0) {
			r_errors.push_back(vformat("The animation \"%s\" is shorter than two samples: %s s at %s Hz.", name, String::num(animation->get_length()), String::num(sample_rate)));
		}
		animations.push_back(animation);
	}
	if (!r_errors.is_empty()) {
		return FAILED;
	}

	// Clips and frames.
	const double dt = 1.0 / sample_rate;
	const int bone_columns = 6 * (int)bones.size();
	const int columns = bone_columns + 4 * trajectory_times.size();
	int64_t frame_count = 0;
	int64_t searchable_count = 0;
	for (uint32_t i = 0; i < animations.size(); i++) {
		const Ref<Animation> &animation = animations[i];
		MotionMatchingDatabase::Clip clip;
		clip.name = animation_names[i];
		clip.length = animation->get_length();
		clip.loop = animation->get_loop_mode() == Animation::LOOP_LINEAR;
		const double samples = clip.length * sample_rate;
		if ((frame_count + samples + 1.0) * columns > (double)INT32_MAX) {
			r_errors.push_back(vformat("The feature table would be too large: the animation \"%s\" brings it past %d values.", clip.name, INT32_MAX));
			r_data = MotionMatchingDatabase::BakedData();
			return FAILED;
		}
		if (clip.loop) {
			clip.frame_count = MAX(1, (int)Math::round(samples));
			clip.searchable_count = clip.frame_count;
		} else {
			clip.frame_count = (int)Math::floor(samples + TIME_EPSILON) + 1;
			for (int f = 0; f < clip.frame_count && f * dt <= clip.length - max_trajectory_time + TIME_EPSILON; f++) {
				clip.searchable_count++;
			}
		}
		clip.first_frame = (int)frame_count;
		frame_count += clip.frame_count;
		searchable_count += clip.searchable_count;
		r_data.clips.push_back(clip);
	}
	if (searchable_count == 0) {
		r_errors.push_back(vformat("No frame is searchable: no animation loops and none lasts as long as the longest trajectory time, %s s.", String::num(max_trajectory_time)));
		r_data = MotionMatchingDatabase::BakedData();
		return FAILED;
	}

	// Raw features: bone positions and velocities in the root's frame, then the trajectory.
	r_data.features.resize(frame_count * columns);
	r_data.root_velocities.resize(frame_count);
	for (uint32_t c = 0; c < animations.size(); c++) {
		const MotionMatchingDatabase::Clip &clip = r_data.clips[c];
		const ClipSampler sampler(skeleton, animations[c].ptr(), skeleton_path, root_bone);
		for (int f = 0; f < clip.frame_count; f++) {
			const int frame = clip.first_frame + f;
			const double time = clip.loop ? f * dt : MIN(f * dt, clip.length);
			float *row = r_data.features.ptr() + (int64_t)frame * columns;

			for (uint32_t b = 0; b < bones.size(); b++) {
				const Vector3 position = sampler.bone_position(bones[b], time);
				Vector3 velocity;
				if (!clip.loop && f == clip.frame_count - 1) {
					velocity = (position - sampler.bone_position(bones[b], time - dt)) / dt;
				} else {
					velocity = (sampler.bone_position(bones[b], time + dt) - position) / dt;
				}
				for (int axis = 0; axis < 3; axis++) {
					row[6 * b + axis] = position[axis];
					row[6 * b + 3 + axis] = velocity[axis];
				}
			}

			const Transform3D root_inverse = sampler.root(time).affine_inverse();
			for (int j = 0; j < trajectory_times.size(); j++) {
				const Transform3D future = root_inverse * sampler.root(time + trajectory_times[j]);
				Vector2 facing(future.basis.get_column(2).x, future.basis.get_column(2).z);
				const real_t facing_length = facing.length();
				facing = facing_length < SMALL_LENGTH ? Vector2(0, 1) : facing / facing_length;
				float *trajectory = row + bone_columns + 4 * j;
				trajectory[0] = future.origin.x;
				trajectory[1] = future.origin.z;
				trajectory[2] = facing.x;
				trajectory[3] = facing.y;
			}

			const Vector3 step = (root_inverse * sampler.root(time + dt)).origin;
			r_data.root_velocities[frame] = Vector2(step.x, step.z) / dt;
		}
	}

	// Normalisation: subtract each column's mean, then scale each group of columns by its weight
	// over its standard deviation, so the search is a plain squared distance.
	LocalVector<double> variance;
	variance.resize(columns);
	r_data.offset.resize(columns);
	r_data.scale.resize(columns);
	for (int column = 0; column < columns; column++) {
		double sum = 0.0;
		for (int64_t frame = 0; frame < frame_count; frame++) {
			sum += r_data.features[frame * columns + column];
		}
		const double mean = sum / frame_count;
		double squares = 0.0;
		for (int64_t frame = 0; frame < frame_count; frame++) {
			const double d = r_data.features[frame * columns + column] - mean;
			squares += d * d;
		}
		r_data.offset[column] = (float)mean;
		variance[column] = squares / frame_count;
	}
	auto scale_group = [&](int p_first_column, int p_size, float p_weight) {
		double variance_sum = 0.0;
		for (int i = 0; i < p_size; i++) {
			variance_sum += variance[p_first_column + i];
		}
		double deviation = Math::sqrt(variance_sum / p_size);
		if (deviation < SMALL_LENGTH) {
			deviation = 1.0;
		}
		for (int i = 0; i < p_size; i++) {
			r_data.scale[p_first_column + i] = (float)(p_weight / deviation);
		}
	};
	for (int b = 0; b < (int)bones.size(); b++) {
		scale_group(6 * b, 3, p_database.get_bone_position_weight());
		scale_group(6 * b + 3, 3, p_database.get_bone_velocity_weight());
	}
	for (int j = 0; j < trajectory_times.size(); j++) {
		scale_group(bone_columns + 4 * j, 2, p_database.get_trajectory_position_weight());
		scale_group(bone_columns + 4 * j + 2, 2, p_database.get_trajectory_facing_weight());
	}
	for (int64_t frame = 0; frame < frame_count; frame++) {
		float *row = r_data.features.ptr() + frame * columns;
		for (int column = 0; column < columns; column++) {
			row[column] = (row[column] - r_data.offset[column]) * r_data.scale[column];
		}
	}

	r_data.sample_rate = sample_rate;
	r_data.fingerprint = compute_fingerprint(p_database, p_mixer);
	return OK;
}

uint32_t MotionMatchingBaker::compute_fingerprint(const MotionMatchingDatabase &p_database, const AnimationMixer *p_mixer) {
	uint32_t hash = hash_murmur3_one_float(p_database.get_sample_rate());
	hash = hash_murmur3_one_float(p_database.get_bone_position_weight(), hash);
	hash = hash_murmur3_one_float(p_database.get_bone_velocity_weight(), hash);
	hash = hash_murmur3_one_float(p_database.get_trajectory_position_weight(), hash);
	hash = hash_murmur3_one_float(p_database.get_trajectory_facing_weight(), hash);

	// Each list is preceded by its size, so that moving a value from one list to the next changes the hash.
	const PackedStringArray feature_bones = p_database.get_feature_bones();
	hash = hash_murmur3_one_32(feature_bones.size(), hash);
	for (const String &bone : feature_bones) {
		hash = hash_murmur3_one_32(bone.hash(), hash);
	}
	const PackedFloat32Array trajectory_times = p_database.get_trajectory_times();
	hash = hash_murmur3_one_32(trajectory_times.size(), hash);
	for (const float time : trajectory_times) {
		hash = hash_murmur3_one_float(time, hash);
	}

	const String root_motion_track = p_mixer != nullptr ? String(p_mixer->get_root_motion_track()) : String();
	hash = hash_murmur3_one_32(root_motion_track.hash(), hash);

	const TypedArray<StringName> animations = p_database.get_animations();
	hash = hash_murmur3_one_32(animations.size(), hash);
	for (int i = 0; i < animations.size(); i++) {
		const StringName name = animations[i];
		hash = hash_murmur3_one_32(String(name).hash(), hash);
		const Ref<Animation> animation = p_mixer != nullptr ? p_mixer->get_animation_or_null(name) : Ref<Animation>();
		if (animation.is_valid()) {
			hash = hash_murmur3_one_double(animation->get_length(), hash);
			hash = hash_murmur3_one_32(animation->get_loop_mode(), hash);
		} else {
			hash = hash_murmur3_one_32(UINT32_MAX, hash); // A missing clip.
		}
	}
	return hash_fmix32(hash);
}

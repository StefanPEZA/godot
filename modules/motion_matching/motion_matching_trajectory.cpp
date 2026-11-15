/**************************************************************************/
/*  motion_matching_trajectory.cpp                                        */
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

#include "motion_matching_trajectory.h"

#include "core/math/math_funcs.h"

// The damping y of a critically damped spring with the given halflife.
static float _damping(float p_halflife) {
	return 2.0f * (float)Math::LN2 / MAX(p_halflife, 1e-4f);
}

// A vector with any non-finite component is treated as zero as a whole.
static Vector2 _finite(const Vector2 &p_vector) {
	return p_vector.is_finite() ? p_vector : Vector2();
}

Vector2 MotionMatchingTrajectory::predict_position(const Vector2 &p_velocity, const Vector2 &p_desired_velocity, float p_halflife, float p_time) {
	const float y = _damping(p_halflife);
	const float e = Math::exp(-y * p_time);
	const Vector2 d = p_velocity - p_desired_velocity;
	return p_desired_velocity * p_time + d * ((2.0f / y) * (1.0f - e) - p_time * e);
}

float MotionMatchingTrajectory::predict_angle(float p_goal_angle, float p_halflife, float p_time) {
	const float y = _damping(p_halflife);
	return p_goal_angle * (1.0f - (1.0f + y * p_time) * Math::exp(-y * p_time));
}

void MotionMatchingTrajectory::build(const Vector2 &p_velocity, const Vector2 &p_desired_velocity, const Vector2 &p_desired_facing, float p_velocity_halflife, float p_facing_halflife, const PackedFloat32Array &p_times, float *r_out) {
	const Vector2 velocity = _finite(p_velocity);
	const Vector2 desired_velocity = _finite(p_desired_velocity);
	const Vector2 desired_facing = _finite(p_desired_facing);

	float goal_angle = 0.0f;
	if (desired_facing.length() > 1e-4f) {
		goal_angle = Math::atan2(desired_facing.x, desired_facing.y);
	} else if (desired_velocity.length() > 0.01f) {
		goal_angle = Math::atan2(desired_velocity.x, desired_velocity.y);
	}

	for (int i = 0; i < p_times.size(); i++) {
		const float t = p_times[i];
		const Vector2 position = predict_position(velocity, desired_velocity, p_velocity_halflife, t);
		const float angle = predict_angle(goal_angle, p_facing_halflife, t);
		r_out[4 * i + 0] = position.x;
		r_out[4 * i + 1] = position.y;
		r_out[4 * i + 2] = Math::sin(angle);
		r_out[4 * i + 3] = Math::cos(angle);
	}
}

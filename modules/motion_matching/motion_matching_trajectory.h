/**************************************************************************/
/*  motion_matching_trajectory.h                                          */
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

#include "core/math/vector2.h"
#include "core/variant/variant.h"

// Predicts where a character will be after given times, from its current velocity and the
// velocity and facing the player asks for. Pure maths; vectors are (x, z) of the character frame.
class MotionMatchingTrajectory {
public:
	// Displacement after p_time of a point moving at p_velocity whose velocity is pulled to p_desired_velocity.
	static Vector2 predict_position(const Vector2 &p_velocity, const Vector2 &p_desired_velocity, float p_halflife, float p_time);
	// Angle after p_time when turning from 0 towards p_goal_angle.
	static float predict_angle(float p_goal_angle, float p_halflife, float p_time);
	// Writes 4 floats per time (position x, z, facing x, z) in the character frame. Vectors are (x, z).
	static void build(const Vector2 &p_velocity, const Vector2 &p_desired_velocity, const Vector2 &p_desired_facing, float p_velocity_halflife, float p_facing_halflife, const PackedFloat32Array &p_times, float *r_out);
};

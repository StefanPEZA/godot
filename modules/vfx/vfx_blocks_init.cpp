/**************************************************************************/
/*  vfx_blocks_init.cpp                                                   */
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

#include "vfx_blocks_init.h"

#include "vfx_block_utils.h"
#include "vfx_compiler.h"
#include "vfx_emitter.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

using VFXBlockUtils::declare;
using VFXBlockUtils::float_literal;
using VFXBlockUtils::hide_unless_bound;
using VFXBlockUtils::random_between;
using VFXBlockUtils::random_float;
using VFXBlockUtils::sample_gradient;
using VFXBlockUtils::to_emission_space;
using VFXBlockUtils::unit_vector;

// VFXBlockPositionShape

void VFXBlockPositionShape::set_shape(Shape p_shape) {
	ERR_FAIL_INDEX(p_shape, SHAPE_CONE + 1);
	if (shape == p_shape) {
		return;
	}
	shape = p_shape;
	notify_property_list_changed();
	emit_changed();
}

VFXBlockPositionShape::Shape VFXBlockPositionShape::get_shape() const {
	return shape;
}

void VFXBlockPositionShape::set_radius(double p_radius) {
	if (radius == p_radius) {
		return;
	}
	radius = p_radius;
	emit_changed();
}

double VFXBlockPositionShape::get_radius() const {
	return radius;
}

void VFXBlockPositionShape::set_inner_radius(double p_inner_radius) {
	if (inner_radius == p_inner_radius) {
		return;
	}
	inner_radius = p_inner_radius;
	emit_changed();
}

double VFXBlockPositionShape::get_inner_radius() const {
	return inner_radius;
}

void VFXBlockPositionShape::set_extents(const Vector3 &p_extents) {
	if (extents == p_extents) {
		return;
	}
	extents = p_extents;
	emit_changed();
}

Vector3 VFXBlockPositionShape::get_extents() const {
	return extents;
}

void VFXBlockPositionShape::set_height(double p_height) {
	if (height == p_height) {
		return;
	}
	height = p_height;
	emit_changed();
}

double VFXBlockPositionShape::get_height() const {
	return height;
}

void VFXBlockPositionShape::set_angle_degrees(double p_angle_degrees) {
	if (angle_degrees == p_angle_degrees) {
		return;
	}
	angle_degrees = p_angle_degrees;
	emit_changed();
}

double VFXBlockPositionShape::get_angle_degrees() const {
	return angle_degrees;
}

void VFXBlockPositionShape::set_surface_only(bool p_surface_only) {
	if (surface_only == p_surface_only) {
		return;
	}
	surface_only = p_surface_only;
	notify_property_list_changed();
	emit_changed();
}

bool VFXBlockPositionShape::is_surface_only() const {
	return surface_only;
}

void VFXBlockPositionShape::_validate_property(PropertyInfo &p_property) const {
	const bool round = shape == SHAPE_SPHERE || shape == SHAPE_RING;
	if (p_property.name == "radius") {
		hide_unless_bound(this, p_property, round || shape == SHAPE_CONE);
	} else if (p_property.name == "inner_radius") {
		hide_unless_bound(this, p_property, round && !surface_only);
	} else if (p_property.name == "extents") {
		hide_unless_bound(this, p_property, shape == SHAPE_BOX);
	} else if (p_property.name == "height" || p_property.name == "angle_degrees") {
		hide_unless_bound(this, p_property, shape == SHAPE_CONE);
	} else if (p_property.name == "surface_only") {
		hide_unless_bound(this, p_property, shape != SHAPE_POINT);
	}
}

String VFXBlockPositionShape::get_block_name() const {
	return "Position Shape";
}

uint32_t VFXBlockPositionShape::get_supported_stages() const {
	return STAGE_INIT;
}

void VFXBlockPositionShape::generate(VFXCodeBuilder &p_builder, Stage p_stage) const {
	String offset;
	switch (shape) {
		case SHAPE_POINT: {
			return;
		} break;
		case SHAPE_SPHERE: {
			// Uniform direction: z uniform in [-1, 1] and the angle around the axis uniform.
			// Uniform volume: the distance is the cube root of a uniform value between the cubes
			// of the radii, which makes the density of the ball constant.
			const String r = declare(p_builder, "float", "radius", "max(" + p_builder.value(this, "radius") + ", 0.0)");
			const String direction = unit_vector(p_builder);
			String distance = r;
			if (!surface_only) {
				const String inner = declare(p_builder, "float", "inner", "clamp(" + p_builder.value(this, "inner_radius") + ", 0.0, " + r + ")");
				const String u = random_float(p_builder);
				distance = declare(p_builder, "float", "dist", "pow(max(mix(" + inner + " * " + inner + " * " + inner + ", " + r + " * " + r + " * " + r + ", " + u + "), 0.0), 1.0 / 3.0)");
			}
			offset = direction + " * " + distance;
		} break;
		case SHAPE_BOX: {
			const String e = declare(p_builder, "vec3", "extents", "max(" + p_builder.value(this, "extents") + ", vec3(0.0))");
			const String ux = random_float(p_builder);
			const String uy = random_float(p_builder);
			const String uz = random_float(p_builder);
			const String p = declare(p_builder, "vec3", "point", "(vec3(" + ux + ", " + uy + ", " + uz + ") * 2.0 - 1.0) * " + e);
			if (surface_only) {
				// Pick a face with a probability proportional to its area (a pair of opposite
				// faces share the weight of one) and a side, then flatten the point onto it.
				const String wx = declare(p_builder, "float", "area_x", e + ".y * " + e + ".z");
				const String wy = declare(p_builder, "float", "area_y", e + ".x * " + e + ".z");
				const String wz = declare(p_builder, "float", "area_z", e + ".x * " + e + ".y");
				const String pick = declare(p_builder, "float", "pick", random_float(p_builder) + " * (" + wx + " + " + wy + " + " + wz + ")");
				const String side = declare(p_builder, "float", "side", "step(0.5, " + random_float(p_builder) + ") * 2.0 - 1.0");
				p_builder.line("if (" + pick + " < " + wx + ") {\n\t" + p + ".x = " + side + " * " + e + ".x;\n} else if (" + pick + " < " + wx + " + " + wy + ") {\n\t" + p + ".y = " + side + " * " + e + ".y;\n} else {\n\t" + p + ".z = " + side + " * " + e + ".z;\n}");
			}
			offset = p;
		} break;
		case SHAPE_RING: {
			// A circle in the XZ plane. A uniform annulus takes the square root of a uniform value
			// between the squares of the radii.
			const String r = declare(p_builder, "float", "radius", "max(" + p_builder.value(this, "radius") + ", 0.0)");
			const String phi = declare(p_builder, "float", "phi", random_float(p_builder) + " * TAU");
			String distance = r;
			if (!surface_only) {
				const String inner = declare(p_builder, "float", "inner", "clamp(" + p_builder.value(this, "inner_radius") + ", 0.0, " + r + ")");
				const String u = random_float(p_builder);
				distance = declare(p_builder, "float", "dist", "sqrt(max(mix(" + inner + " * " + inner + ", " + r + " * " + r + ", " + u + "), 0.0))");
			}
			offset = "vec3(cos(" + phi + "), 0.0, sin(" + phi + ")) * " + distance;
		} break;
		case SHAPE_CONE: {
			// A frustum along +Y: the radius at height h is r0 + k * h with k = tan(angle). Its
			// volume is uniform when the radius at the sampled height is the cube root of a uniform
			// value between the cubes of the end radii, and its side wall is uniform when it is the
			// square root of a uniform value between the squares. The height follows from the radius.
			const String r0 = declare(p_builder, "float", "radius", "max(" + p_builder.value(this, "radius") + ", 0.0)");
			const String h = declare(p_builder, "float", "height", "max(" + p_builder.value(this, "height") + ", 0.0)");
			const String k = declare(p_builder, "float", "slope", "tan(radians(clamp(" + p_builder.value(this, "angle_degrees") + ", 0.0, 89.0)))");
			const String r1 = declare(p_builder, "float", "top", r0 + " + " + k + " * " + h);
			const String u = random_float(p_builder);
			const String phi = declare(p_builder, "float", "phi", random_float(p_builder) + " * TAU");
			String radius_at;
			if (surface_only) {
				radius_at = declare(p_builder, "float", "wall", "sqrt(max(mix(" + r0 + " * " + r0 + ", " + r1 + " * " + r1 + ", " + u + "), 0.0))");
			} else {
				radius_at = declare(p_builder, "float", "wall", "pow(max(mix(" + r0 + " * " + r0 + " * " + r0 + ", " + r1 + " * " + r1 + " * " + r1 + ", " + u + "), 0.0), 1.0 / 3.0)");
			}
			// A cylinder (no slope) spreads the height evenly instead.
			const String y = declare(p_builder, "float", "y", "clamp(" + k + " > 0.0001 ? (" + radius_at + " - " + r0 + ") / " + k + " : " + u + " * " + h + ", 0.0, " + h + ")");
			String in_disc = radius_at;
			if (!surface_only) {
				in_disc = declare(p_builder, "float", "disc", radius_at + " * sqrt(" + random_float(p_builder) + ")");
			}
			offset = "vec3(" + in_disc + " * cos(" + phi + "), " + y + ", " + in_disc + " * sin(" + phi + "))";
		} break;
	}
	p_builder.line("TRANSFORM[3].xyz += " + to_emission_space(offset) + ";");
}

void VFXBlockPositionShape::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_shape", "shape"), &VFXBlockPositionShape::set_shape);
	ClassDB::bind_method(D_METHOD("get_shape"), &VFXBlockPositionShape::get_shape);
	ClassDB::bind_method(D_METHOD("set_radius", "radius"), &VFXBlockPositionShape::set_radius);
	ClassDB::bind_method(D_METHOD("get_radius"), &VFXBlockPositionShape::get_radius);
	ClassDB::bind_method(D_METHOD("set_inner_radius", "inner_radius"), &VFXBlockPositionShape::set_inner_radius);
	ClassDB::bind_method(D_METHOD("get_inner_radius"), &VFXBlockPositionShape::get_inner_radius);
	ClassDB::bind_method(D_METHOD("set_extents", "extents"), &VFXBlockPositionShape::set_extents);
	ClassDB::bind_method(D_METHOD("get_extents"), &VFXBlockPositionShape::get_extents);
	ClassDB::bind_method(D_METHOD("set_height", "height"), &VFXBlockPositionShape::set_height);
	ClassDB::bind_method(D_METHOD("get_height"), &VFXBlockPositionShape::get_height);
	ClassDB::bind_method(D_METHOD("set_angle_degrees", "angle_degrees"), &VFXBlockPositionShape::set_angle_degrees);
	ClassDB::bind_method(D_METHOD("get_angle_degrees"), &VFXBlockPositionShape::get_angle_degrees);
	ClassDB::bind_method(D_METHOD("set_surface_only", "surface_only"), &VFXBlockPositionShape::set_surface_only);
	ClassDB::bind_method(D_METHOD("is_surface_only"), &VFXBlockPositionShape::is_surface_only);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "shape", PROPERTY_HINT_ENUM, "Point,Sphere,Box,Ring,Cone"), "set_shape", "get_shape");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "radius", PROPERTY_HINT_RANGE, "0,100,0.01,or_greater,suffix:m"), "set_radius", "get_radius");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "inner_radius", PROPERTY_HINT_RANGE, "0,100,0.01,or_greater,suffix:m"), "set_inner_radius", "get_inner_radius");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "extents", PROPERTY_HINT_RANGE, "0,100,0.01,or_greater,suffix:m"), "set_extents", "get_extents");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "height", PROPERTY_HINT_RANGE, "0,100,0.01,or_greater,suffix:m"), "set_height", "get_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "angle_degrees", PROPERTY_HINT_RANGE, "0,89,0.1,suffix:deg"), "set_angle_degrees", "get_angle_degrees");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "surface_only"), "set_surface_only", "is_surface_only");

	BIND_ENUM_CONSTANT(SHAPE_POINT);
	BIND_ENUM_CONSTANT(SHAPE_SPHERE);
	BIND_ENUM_CONSTANT(SHAPE_BOX);
	BIND_ENUM_CONSTANT(SHAPE_RING);
	BIND_ENUM_CONSTANT(SHAPE_CONE);
}

// VFXBlockVelocity

void VFXBlockVelocity::set_mode(Mode p_mode) {
	ERR_FAIL_INDEX(p_mode, MODE_RADIAL + 1);
	if (mode == p_mode) {
		return;
	}
	mode = p_mode;
	notify_property_list_changed();
	emit_changed();
}

VFXBlockVelocity::Mode VFXBlockVelocity::get_mode() const {
	return mode;
}

void VFXBlockVelocity::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "direction") {
		hide_unless_bound(this, p_property, mode != MODE_RADIAL);
	} else if (p_property.name == "spread_degrees") {
		hide_unless_bound(this, p_property, mode == MODE_CONE);
	}
}

void VFXBlockVelocity::set_direction(const Vector3 &p_direction) {
	if (direction == p_direction) {
		return;
	}
	direction = p_direction;
	emit_changed();
}

Vector3 VFXBlockVelocity::get_direction() const {
	return direction;
}

void VFXBlockVelocity::set_spread_degrees(double p_spread_degrees) {
	if (spread_degrees == p_spread_degrees) {
		return;
	}
	spread_degrees = p_spread_degrees;
	emit_changed();
}

double VFXBlockVelocity::get_spread_degrees() const {
	return spread_degrees;
}

void VFXBlockVelocity::set_speed_min(double p_speed_min) {
	if (speed_min == p_speed_min) {
		return;
	}
	speed_min = p_speed_min;
	emit_changed();
}

double VFXBlockVelocity::get_speed_min() const {
	return speed_min;
}

void VFXBlockVelocity::set_speed_max(double p_speed_max) {
	if (speed_max == p_speed_max) {
		return;
	}
	speed_max = p_speed_max;
	emit_changed();
}

double VFXBlockVelocity::get_speed_max() const {
	return speed_max;
}

String VFXBlockVelocity::get_block_name() const {
	return "Velocity";
}

uint32_t VFXBlockVelocity::get_supported_stages() const {
	return STAGE_INIT;
}

void VFXBlockVelocity::generate(VFXCodeBuilder &p_builder, Stage p_stage) const {
	// The random numbers are always drawn, so the sequence of the block does not depend on the
	// data (a radial particle on the origin, say).
	const String u_speed = random_float(p_builder);
	const String u_a = random_float(p_builder);
	const String u_b = random_float(p_builder);
	const String min_value = p_builder.value(this, "speed_min");
	const String max_value = p_builder.value(this, "speed_max");
	const String speed = declare(p_builder, "float", "speed", random_between(min_value, max_value, u_speed));

	if (mode == MODE_RADIAL) {
		// Away from the emission origin; a uniformly random direction if the particle is on it.
		// The offset (made by the Position blocks before this one) is taken back into emitter
		// space, and the direction is carried out again like that of the other modes, so the
		// node's scale scales the speed the same way. A basis of scale 0 has no inverse: it leaves
		// no offset (and makes every velocity 0 anyway).
		const String basis = declare(p_builder, "mat3", "basis", "mat3(EMISSION_TRANSFORM)");
		const String determinant = declare(p_builder, "float", "determinant", "determinant(" + basis + ")");
		const String away = declare(p_builder, "vec3", "away", "abs(" + determinant + ") > 1e-30 ? inverse(" + basis + ") * (TRANSFORM[3].xyz - EMISSION_TRANSFORM[3].xyz) : vec3(0.0)");
		const String away_length = declare(p_builder, "float", "away_length", "length(" + away + ")");
		const String dir = declare(p_builder, "vec3", "dir", unit_vector(p_builder, u_a, u_b));
		p_builder.line("if (" + away_length + " > 0.0001) {\n\t" + dir + " = " + away + " / " + away_length + ";\n}");
		p_builder.line("VELOCITY = " + to_emission_space(dir + " * " + speed) + ";");
		return;
	}

	// A zero direction falls back to +Y.
	const String dir = declare(p_builder, "vec3", "dir", p_builder.value(this, "direction"));
	const String dir_length = declare(p_builder, "float", "dir_length", "length(" + dir + ")");
	p_builder.line("if (" + dir_length + " > 0.0001) {\n\t" + dir + " /= " + dir_length + ";\n} else {\n\t" + dir + " = vec3(0.0, 1.0, 0.0);\n}");

	String result = dir;
	if (mode == MODE_CONE) {
		// Uniform on the cap of the unit sphere within the spread angle: cos(theta) is uniform
		// between cos(spread) and 1, the angle around the direction is uniform.
		const String spread = declare(p_builder, "float", "spread", "radians(clamp(" + p_builder.value(this, "spread_degrees") + ", 0.0, 180.0))");
		const String cos_theta = declare(p_builder, "float", "cos_theta", "mix(cos(" + spread + "), 1.0, " + u_a + ")");
		const String sin_theta = declare(p_builder, "float", "sin_theta", "sqrt(max(1.0 - " + cos_theta + " * " + cos_theta + ", 0.0))");
		const String phi = declare(p_builder, "float", "phi", u_b + " * TAU");
		const String helper = declare(p_builder, "vec3", "helper", "vec3(0.0, 1.0, 0.0)");
		p_builder.line("if (abs(" + dir + ".y) > 0.99) {\n\t" + helper + " = vec3(1.0, 0.0, 0.0);\n}");
		const String tangent = declare(p_builder, "vec3", "tangent", "normalize(cross(" + helper + ", " + dir + "))");
		const String bitangent = declare(p_builder, "vec3", "bitangent", "cross(" + dir + ", " + tangent + ")");
		result = declare(p_builder, "vec3", "cone_dir", dir + " * " + cos_theta + " + (" + tangent + " * cos(" + phi + ") + " + bitangent + " * sin(" + phi + ")) * " + sin_theta);
	}
	p_builder.line("VELOCITY = " + to_emission_space(result + " * " + speed) + ";");
}

void VFXBlockVelocity::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_mode", "mode"), &VFXBlockVelocity::set_mode);
	ClassDB::bind_method(D_METHOD("get_mode"), &VFXBlockVelocity::get_mode);
	ClassDB::bind_method(D_METHOD("set_direction", "direction"), &VFXBlockVelocity::set_direction);
	ClassDB::bind_method(D_METHOD("get_direction"), &VFXBlockVelocity::get_direction);
	ClassDB::bind_method(D_METHOD("set_spread_degrees", "spread_degrees"), &VFXBlockVelocity::set_spread_degrees);
	ClassDB::bind_method(D_METHOD("get_spread_degrees"), &VFXBlockVelocity::get_spread_degrees);
	ClassDB::bind_method(D_METHOD("set_speed_min", "speed_min"), &VFXBlockVelocity::set_speed_min);
	ClassDB::bind_method(D_METHOD("get_speed_min"), &VFXBlockVelocity::get_speed_min);
	ClassDB::bind_method(D_METHOD("set_speed_max", "speed_max"), &VFXBlockVelocity::set_speed_max);
	ClassDB::bind_method(D_METHOD("get_speed_max"), &VFXBlockVelocity::get_speed_max);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "mode", PROPERTY_HINT_ENUM, "Direction,Cone,Radial"), "set_mode", "get_mode");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "direction"), "set_direction", "get_direction");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "spread_degrees", PROPERTY_HINT_RANGE, "0,180,0.1,suffix:deg"), "set_spread_degrees", "get_spread_degrees");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed_min", PROPERTY_HINT_RANGE, "-100,100,0.01,or_less,or_greater,suffix:m/s"), "set_speed_min", "get_speed_min");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed_max", PROPERTY_HINT_RANGE, "-100,100,0.01,or_less,or_greater,suffix:m/s"), "set_speed_max", "get_speed_max");

	BIND_ENUM_CONSTANT(MODE_DIRECTION);
	BIND_ENUM_CONSTANT(MODE_CONE);
	BIND_ENUM_CONSTANT(MODE_RADIAL);
}

// VFXBlockLifetime

void VFXBlockLifetime::set_min(double p_min) {
	if (min == p_min) {
		return;
	}
	min = p_min;
	emit_changed();
}

double VFXBlockLifetime::get_min() const {
	return min;
}

void VFXBlockLifetime::set_max(double p_max) {
	if (max == p_max) {
		return;
	}
	max = p_max;
	emit_changed();
}

double VFXBlockLifetime::get_max() const {
	return max;
}

String VFXBlockLifetime::get_block_name() const {
	return "Lifetime";
}

uint32_t VFXBlockLifetime::get_supported_stages() const {
	return STAGE_INIT;
}

void VFXBlockLifetime::generate(VFXCodeBuilder &p_builder, Stage p_stage) const {
	const String u = random_float(p_builder);
	const String min_value = p_builder.value(this, "min");
	const String max_value = p_builder.value(this, "max");
	String lifetime = "max(" + random_between(min_value, max_value, u) + ", 0.01)";
	// The engine recycles a particle when the emitter's lifetime is over, so a longer one would
	// only be cut short.
	const VFXEmitter *emitter = p_builder.get_emitter();
	if (emitter) {
		lifetime = "min(" + lifetime + ", " + float_literal(emitter->get_lifetime()) + ")";
	}
	p_builder.line(p_builder.attribute("lifetime") + " = " + lifetime + ";");
}

void VFXBlockLifetime::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_min", "min"), &VFXBlockLifetime::set_min);
	ClassDB::bind_method(D_METHOD("get_min"), &VFXBlockLifetime::get_min);
	ClassDB::bind_method(D_METHOD("set_max", "max"), &VFXBlockLifetime::set_max);
	ClassDB::bind_method(D_METHOD("get_max"), &VFXBlockLifetime::get_max);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min", PROPERTY_HINT_RANGE, "0.01,600,0.01,or_greater,suffix:s"), "set_min", "get_min");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max", PROPERTY_HINT_RANGE, "0.01,600,0.01,or_greater,suffix:s"), "set_max", "get_max");
}

// VFXBlockSize

void VFXBlockSize::set_min(double p_min) {
	if (min == p_min) {
		return;
	}
	min = p_min;
	emit_changed();
}

double VFXBlockSize::get_min() const {
	return min;
}

void VFXBlockSize::set_max(double p_max) {
	if (max == p_max) {
		return;
	}
	max = p_max;
	emit_changed();
}

double VFXBlockSize::get_max() const {
	return max;
}

String VFXBlockSize::get_block_name() const {
	return "Size";
}

uint32_t VFXBlockSize::get_supported_stages() const {
	return STAGE_INIT;
}

void VFXBlockSize::generate(VFXCodeBuilder &p_builder, Stage p_stage) const {
	const String u = random_float(p_builder);
	const String min_value = p_builder.value(this, "min");
	const String max_value = p_builder.value(this, "max");
	p_builder.line(p_builder.attribute("size") + " = " + random_between(min_value, max_value, u) + ";");
}

void VFXBlockSize::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_min", "min"), &VFXBlockSize::set_min);
	ClassDB::bind_method(D_METHOD("get_min"), &VFXBlockSize::get_min);
	ClassDB::bind_method(D_METHOD("set_max", "max"), &VFXBlockSize::set_max);
	ClassDB::bind_method(D_METHOD("get_max"), &VFXBlockSize::get_max);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min", PROPERTY_HINT_RANGE, "0,100,0.01,or_greater"), "set_min", "get_min");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max", PROPERTY_HINT_RANGE, "0,100,0.01,or_greater"), "set_max", "get_max");
}

// VFXBlockColor

void VFXBlockColor::_gradient_changed() {
	emit_changed();
}

void VFXBlockColor::set_color(const Color &p_color) {
	if (color == p_color) {
		return;
	}
	color = p_color;
	emit_changed();
}

Color VFXBlockColor::get_color() const {
	return color;
}

void VFXBlockColor::set_gradient(const Ref<Gradient> &p_gradient) {
	if (gradient == p_gradient) {
		return;
	}
	const bool had_gradient = gradient.is_valid();
	if (gradient.is_valid()) {
		gradient->disconnect_changed(callable_mp(this, &VFXBlockColor::_gradient_changed));
	}
	gradient = p_gradient;
	if (gradient.is_valid()) {
		gradient->connect_changed(callable_mp(this, &VFXBlockColor::_gradient_changed));
	}
	// The texture follows later edits of the gradient on its own.
	gradient_texture->set_gradient(gradient);
	if (gradient.is_valid() != had_gradient) {
		// `color` is shown only without a gradient.
		notify_property_list_changed();
	}
	emit_changed();
}

void VFXBlockColor::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "color") {
		// A gradient (or a bound one) replaces the colour.
		hide_unless_bound(this, p_property, gradient.is_null() && get_binding("gradient") == StringName());
	}
}

Ref<Gradient> VFXBlockColor::get_gradient() const {
	return gradient;
}

Ref<GradientTexture1D> VFXBlockColor::get_gradient_texture() const {
	return gradient_texture;
}

String VFXBlockColor::get_block_name() const {
	return "Color";
}

uint32_t VFXBlockColor::get_supported_stages() const {
	return STAGE_INIT;
}

void VFXBlockColor::generate(VFXCodeBuilder &p_builder, Stage p_stage) const {
	if (gradient.is_null() && get_binding("gradient") == StringName()) {
		p_builder.line("COLOR = " + p_builder.value(this, "color") + ";");
		return;
	}
	const String u = random_float(p_builder);
	const String sampler = p_builder.texture(this, "gradient", gradient_texture);
	const String sample = sample_gradient(p_builder, sampler, u);
	p_builder.line("COLOR = " + sample + ";");
}

void VFXBlockColor::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_color", "color"), &VFXBlockColor::set_color);
	ClassDB::bind_method(D_METHOD("get_color"), &VFXBlockColor::get_color);
	ClassDB::bind_method(D_METHOD("set_gradient", "gradient"), &VFXBlockColor::set_gradient);
	ClassDB::bind_method(D_METHOD("get_gradient"), &VFXBlockColor::get_gradient);

	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "color"), "set_color", "get_color");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "gradient", PROPERTY_HINT_RESOURCE_TYPE, "Gradient"), "set_gradient", "get_gradient");
}

VFXBlockColor::VFXBlockColor() {
	gradient_texture = VFXBlockUtils::make_gradient_texture();
}

// VFXBlockRotation

void VFXBlockRotation::set_angle_min_degrees(double p_angle_min_degrees) {
	if (angle_min_degrees == p_angle_min_degrees) {
		return;
	}
	angle_min_degrees = p_angle_min_degrees;
	emit_changed();
}

double VFXBlockRotation::get_angle_min_degrees() const {
	return angle_min_degrees;
}

void VFXBlockRotation::set_angle_max_degrees(double p_angle_max_degrees) {
	if (angle_max_degrees == p_angle_max_degrees) {
		return;
	}
	angle_max_degrees = p_angle_max_degrees;
	emit_changed();
}

double VFXBlockRotation::get_angle_max_degrees() const {
	return angle_max_degrees;
}

void VFXBlockRotation::set_angular_velocity_min_degrees(double p_angular_velocity_min_degrees) {
	if (angular_velocity_min_degrees == p_angular_velocity_min_degrees) {
		return;
	}
	angular_velocity_min_degrees = p_angular_velocity_min_degrees;
	emit_changed();
}

double VFXBlockRotation::get_angular_velocity_min_degrees() const {
	return angular_velocity_min_degrees;
}

void VFXBlockRotation::set_angular_velocity_max_degrees(double p_angular_velocity_max_degrees) {
	if (angular_velocity_max_degrees == p_angular_velocity_max_degrees) {
		return;
	}
	angular_velocity_max_degrees = p_angular_velocity_max_degrees;
	emit_changed();
}

double VFXBlockRotation::get_angular_velocity_max_degrees() const {
	return angular_velocity_max_degrees;
}

String VFXBlockRotation::get_block_name() const {
	return "Rotation";
}

uint32_t VFXBlockRotation::get_supported_stages() const {
	return STAGE_INIT;
}

void VFXBlockRotation::generate(VFXCodeBuilder &p_builder, Stage p_stage) const {
	p_builder.declare_attribute("angular_velocity", Variant::FLOAT);
	const String u_angle = random_float(p_builder);
	const String u_velocity = random_float(p_builder);
	const String angle_min = p_builder.value(this, "angle_min_degrees");
	const String angle_max = p_builder.value(this, "angle_max_degrees");
	p_builder.line(p_builder.attribute("angle") + " = radians(" + random_between(angle_min, angle_max, u_angle) + ");");
	const String velocity_min = p_builder.value(this, "angular_velocity_min_degrees");
	const String velocity_max = p_builder.value(this, "angular_velocity_max_degrees");
	p_builder.line(p_builder.attribute("angular_velocity") + " = radians(" + random_between(velocity_min, velocity_max, u_velocity) + ");");
}

void VFXBlockRotation::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_angle_min_degrees", "angle_min_degrees"), &VFXBlockRotation::set_angle_min_degrees);
	ClassDB::bind_method(D_METHOD("get_angle_min_degrees"), &VFXBlockRotation::get_angle_min_degrees);
	ClassDB::bind_method(D_METHOD("set_angle_max_degrees", "angle_max_degrees"), &VFXBlockRotation::set_angle_max_degrees);
	ClassDB::bind_method(D_METHOD("get_angle_max_degrees"), &VFXBlockRotation::get_angle_max_degrees);
	ClassDB::bind_method(D_METHOD("set_angular_velocity_min_degrees", "angular_velocity_min_degrees"), &VFXBlockRotation::set_angular_velocity_min_degrees);
	ClassDB::bind_method(D_METHOD("get_angular_velocity_min_degrees"), &VFXBlockRotation::get_angular_velocity_min_degrees);
	ClassDB::bind_method(D_METHOD("set_angular_velocity_max_degrees", "angular_velocity_max_degrees"), &VFXBlockRotation::set_angular_velocity_max_degrees);
	ClassDB::bind_method(D_METHOD("get_angular_velocity_max_degrees"), &VFXBlockRotation::get_angular_velocity_max_degrees);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "angle_min_degrees", PROPERTY_HINT_RANGE, "-360,360,0.1,or_less,or_greater,suffix:deg"), "set_angle_min_degrees", "get_angle_min_degrees");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "angle_max_degrees", PROPERTY_HINT_RANGE, "-360,360,0.1,or_less,or_greater,suffix:deg"), "set_angle_max_degrees", "get_angle_max_degrees");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "angular_velocity_min_degrees", PROPERTY_HINT_RANGE, "-720,720,0.1,or_less,or_greater,suffix:deg/s"), "set_angular_velocity_min_degrees", "get_angular_velocity_min_degrees");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "angular_velocity_max_degrees", PROPERTY_HINT_RANGE, "-720,720,0.1,or_less,or_greater,suffix:deg/s"), "set_angular_velocity_max_degrees", "get_angular_velocity_max_degrees");
}

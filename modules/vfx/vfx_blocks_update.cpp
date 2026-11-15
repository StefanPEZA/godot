/**************************************************************************/
/*  vfx_blocks_update.cpp                                                 */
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

#include "vfx_blocks_update.h"

#include "vfx_block_utils.h"
#include "vfx_compiler.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

using VFXBlockUtils::declare;
using VFXBlockUtils::point_to_emission_space;
using VFXBlockUtils::sample_gradient;

namespace {

// Value noise in [-1, 1], smoothly interpolated between hashed lattice points. Uses vfx_hash()
// of the compiler's prologue.
const char *const NOISE_FUNCTIONS =
		"float vfx_noise_corner(ivec3 p_cell) {\n"
		"\tuint h = vfx_hash(uint(p_cell.x) * uint(1973) + uint(p_cell.y) * uint(9277) + uint(p_cell.z) * uint(26699) + uint(13));\n"
		"\treturn float(h % uint(16777216)) / 16777216.0;\n"
		"}\n"
		"\n"
		"float vfx_noise(vec3 p_position) {\n"
		"\tivec3 cell = ivec3(floor(p_position));\n"
		"\tvec3 f = fract(p_position);\n"
		"\tf = f * f * (3.0 - 2.0 * f);\n"
		"\tfloat x00 = mix(vfx_noise_corner(cell), vfx_noise_corner(cell + ivec3(1, 0, 0)), f.x);\n"
		"\tfloat x10 = mix(vfx_noise_corner(cell + ivec3(0, 1, 0)), vfx_noise_corner(cell + ivec3(1, 1, 0)), f.x);\n"
		"\tfloat x01 = mix(vfx_noise_corner(cell + ivec3(0, 0, 1)), vfx_noise_corner(cell + ivec3(1, 0, 1)), f.x);\n"
		"\tfloat x11 = mix(vfx_noise_corner(cell + ivec3(0, 1, 1)), vfx_noise_corner(cell + ivec3(1, 1, 1)), f.x);\n"
		"\treturn mix(mix(x00, x10, f.y), mix(x01, x11, f.y), f.z) * 2.0 - 1.0;\n"
		"}\n";

} // namespace

// VFXBlockForce

void VFXBlockForce::set_force(const Vector3 &p_force) {
	if (force == p_force) {
		return;
	}
	force = p_force;
	emit_changed();
}

Vector3 VFXBlockForce::get_force() const {
	return force;
}

String VFXBlockForce::get_block_name() const {
	return "Force";
}

uint32_t VFXBlockForce::get_supported_stages() const {
	return STAGE_UPDATE;
}

void VFXBlockForce::generate(VFXCodeBuilder &p_builder, Stage p_stage) const {
	p_builder.line(p_builder.attribute("velocity") + " += " + p_builder.value(this, "force") + " * DELTA;");
}

void VFXBlockForce::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_force", "force"), &VFXBlockForce::set_force);
	ClassDB::bind_method(D_METHOD("get_force"), &VFXBlockForce::get_force);

	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "force", PROPERTY_HINT_RANGE, "-100,100,0.01,or_less,or_greater,suffix:m/s"), "set_force", "get_force");
}

// VFXBlockDrag

void VFXBlockDrag::set_coefficient(double p_coefficient) {
	if (coefficient == p_coefficient) {
		return;
	}
	coefficient = p_coefficient;
	emit_changed();
}

double VFXBlockDrag::get_coefficient() const {
	return coefficient;
}

String VFXBlockDrag::get_block_name() const {
	return "Drag";
}

uint32_t VFXBlockDrag::get_supported_stages() const {
	return STAGE_UPDATE;
}

void VFXBlockDrag::generate(VFXCodeBuilder &p_builder, Stage p_stage) const {
	const String velocity = p_builder.attribute("velocity");
	p_builder.line(velocity + " *= exp(-max(" + p_builder.value(this, "coefficient") + ", 0.0) * DELTA);");
}

void VFXBlockDrag::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_coefficient", "coefficient"), &VFXBlockDrag::set_coefficient);
	ClassDB::bind_method(D_METHOD("get_coefficient"), &VFXBlockDrag::get_coefficient);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "coefficient", PROPERTY_HINT_RANGE, "0,20,0.01,or_greater"), "set_coefficient", "get_coefficient");
}

// VFXBlockTurbulence

void VFXBlockTurbulence::set_strength(double p_strength) {
	if (strength == p_strength) {
		return;
	}
	strength = p_strength;
	emit_changed();
}

double VFXBlockTurbulence::get_strength() const {
	return strength;
}

void VFXBlockTurbulence::set_frequency(double p_frequency) {
	if (frequency == p_frequency) {
		return;
	}
	frequency = p_frequency;
	emit_changed();
}

double VFXBlockTurbulence::get_frequency() const {
	return frequency;
}

void VFXBlockTurbulence::set_scroll_speed(double p_scroll_speed) {
	if (scroll_speed == p_scroll_speed) {
		return;
	}
	scroll_speed = p_scroll_speed;
	emit_changed();
}

double VFXBlockTurbulence::get_scroll_speed() const {
	return scroll_speed;
}

String VFXBlockTurbulence::get_block_name() const {
	return "Turbulence";
}

uint32_t VFXBlockTurbulence::get_supported_stages() const {
	return STAGE_UPDATE;
}

void VFXBlockTurbulence::generate(VFXCodeBuilder &p_builder, Stage p_stage) const {
	p_builder.add_function("vfx_noise", NOISE_FUNCTIONS);
	// The field drifts along a fixed diagonal so it does not slide along a lattice axis.
	const String frequency_value = p_builder.value(this, "frequency");
	const String scroll_value = p_builder.value(this, "scroll_speed");
	const String field = declare(p_builder, "vec3", "field", p_builder.attribute("position") + " * " + frequency_value + " + vec3(1.0, 0.7, 0.4) * (TIME * " + scroll_value + ")");
	const String noise = declare(p_builder, "vec3", "noise", "vec3(vfx_noise(" + field + "), vfx_noise(" + field + " + vec3(31.416, 47.853, 12.793)), vfx_noise(" + field + " + vec3(93.17, 17.4, 61.3)))");
	p_builder.line(p_builder.attribute("velocity") + " += " + noise + " * " + p_builder.value(this, "strength") + " * DELTA;");
}

void VFXBlockTurbulence::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_strength", "strength"), &VFXBlockTurbulence::set_strength);
	ClassDB::bind_method(D_METHOD("get_strength"), &VFXBlockTurbulence::get_strength);
	ClassDB::bind_method(D_METHOD("set_frequency", "frequency"), &VFXBlockTurbulence::set_frequency);
	ClassDB::bind_method(D_METHOD("get_frequency"), &VFXBlockTurbulence::get_frequency);
	ClassDB::bind_method(D_METHOD("set_scroll_speed", "scroll_speed"), &VFXBlockTurbulence::set_scroll_speed);
	ClassDB::bind_method(D_METHOD("get_scroll_speed"), &VFXBlockTurbulence::get_scroll_speed);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "strength", PROPERTY_HINT_RANGE, "0,100,0.01,or_greater,suffix:m/s"), "set_strength", "get_strength");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "frequency", PROPERTY_HINT_RANGE, "0.001,20,0.001,or_greater"), "set_frequency", "get_frequency");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "scroll_speed", PROPERTY_HINT_RANGE, "-20,20,0.01,or_less,or_greater"), "set_scroll_speed", "get_scroll_speed");
}

// VFXBlockAttract

void VFXBlockAttract::set_target(const Vector3 &p_target) {
	if (target == p_target) {
		return;
	}
	target = p_target;
	emit_changed();
}

Vector3 VFXBlockAttract::get_target() const {
	return target;
}

void VFXBlockAttract::set_strength(double p_strength) {
	if (strength == p_strength) {
		return;
	}
	strength = p_strength;
	emit_changed();
}

double VFXBlockAttract::get_strength() const {
	return strength;
}

void VFXBlockAttract::set_kill_radius(double p_kill_radius) {
	if (kill_radius == p_kill_radius) {
		return;
	}
	kill_radius = p_kill_radius;
	emit_changed();
}

double VFXBlockAttract::get_kill_radius() const {
	return kill_radius;
}

String VFXBlockAttract::get_block_name() const {
	return "Attract";
}

uint32_t VFXBlockAttract::get_supported_stages() const {
	return STAGE_UPDATE;
}

void VFXBlockAttract::generate(VFXCodeBuilder &p_builder, Stage p_stage) const {
	const String point = declare(p_builder, "vec3", "target", point_to_emission_space(p_builder.value(this, "target")));
	const String to_target = declare(p_builder, "vec3", "to_target", point + " - " + p_builder.attribute("position"));
	const String distance = declare(p_builder, "float", "distance", "length(" + to_target + ")");
	// The pull fades out over the last 0.0001 units instead of flipping direction at the target.
	p_builder.line(p_builder.attribute("velocity") + " += " + to_target + " / max(" + distance + ", 0.0001) * " + p_builder.value(this, "strength") + " * DELTA;");
	// A radius of 0 kills nothing; a bound radius is only known to the shader.
	if (kill_radius > 0.0 || get_binding("kill_radius") != StringName()) {
		p_builder.line("if (" + distance + " <= " + p_builder.value(this, "kill_radius") + ") {");
		p_builder.line("\tACTIVE = false;");
		p_builder.line("}");
	}
}

void VFXBlockAttract::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_target", "target"), &VFXBlockAttract::set_target);
	ClassDB::bind_method(D_METHOD("get_target"), &VFXBlockAttract::get_target);
	ClassDB::bind_method(D_METHOD("set_strength", "strength"), &VFXBlockAttract::set_strength);
	ClassDB::bind_method(D_METHOD("get_strength"), &VFXBlockAttract::get_strength);
	ClassDB::bind_method(D_METHOD("set_kill_radius", "kill_radius"), &VFXBlockAttract::set_kill_radius);
	ClassDB::bind_method(D_METHOD("get_kill_radius"), &VFXBlockAttract::get_kill_radius);

	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "target", PROPERTY_HINT_NONE, "suffix:m"), "set_target", "get_target");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "strength", PROPERTY_HINT_RANGE, "-100,100,0.01,or_less,or_greater,suffix:m/s"), "set_strength", "get_strength");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "kill_radius", PROPERTY_HINT_RANGE, "0,100,0.01,or_greater,suffix:m"), "set_kill_radius", "get_kill_radius");
}

// VFXBlockColorOverLife

void VFXBlockColorOverLife::_gradient_changed() {
	emit_changed();
}

void VFXBlockColorOverLife::set_gradient(const Ref<Gradient> &p_gradient) {
	if (gradient == p_gradient) {
		return;
	}
	if (gradient.is_valid()) {
		gradient->disconnect_changed(callable_mp(this, &VFXBlockColorOverLife::_gradient_changed));
	}
	gradient = p_gradient;
	if (gradient.is_valid()) {
		gradient->connect_changed(callable_mp(this, &VFXBlockColorOverLife::_gradient_changed));
	}
	// The texture follows later edits of the gradient on its own.
	gradient_texture->set_gradient(gradient);
	emit_changed();
}

Ref<Gradient> VFXBlockColorOverLife::get_gradient() const {
	return gradient;
}

Ref<GradientTexture1D> VFXBlockColorOverLife::get_gradient_texture() const {
	return gradient_texture;
}

String VFXBlockColorOverLife::get_block_name() const {
	return "Color Over Life";
}

uint32_t VFXBlockColorOverLife::get_supported_stages() const {
	return STAGE_UPDATE;
}

void VFXBlockColorOverLife::generate(VFXCodeBuilder &p_builder, Stage p_stage) const {
	if (gradient.is_null() && get_binding("gradient") == StringName()) {
		return;
	}
	// The compiler copies `color` into base_color at the end of start().
	p_builder.declare_attribute("base_color", Variant::VECTOR4);
	const String sampler = p_builder.texture(this, "gradient", gradient_texture);
	const String life = declare(p_builder, "float", "life", "clamp(" + p_builder.attribute("age") + ", 0.0, 1.0)");
	const String sample = sample_gradient(p_builder, sampler, life);
	p_builder.line(p_builder.attribute("color") + " = " + p_builder.attribute("base_color") + " * " + sample + ";");
}

void VFXBlockColorOverLife::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_gradient", "gradient"), &VFXBlockColorOverLife::set_gradient);
	ClassDB::bind_method(D_METHOD("get_gradient"), &VFXBlockColorOverLife::get_gradient);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "gradient", PROPERTY_HINT_RESOURCE_TYPE, "Gradient"), "set_gradient", "get_gradient");
}

VFXBlockColorOverLife::VFXBlockColorOverLife() {
	gradient_texture = VFXBlockUtils::make_gradient_texture();
}

// VFXBlockSizeOverLife

void VFXBlockSizeOverLife::_curve_changed() {
	emit_changed();
}

void VFXBlockSizeOverLife::set_curve(const Ref<Curve> &p_curve) {
	if (curve == p_curve) {
		return;
	}
	if (curve.is_valid()) {
		curve->disconnect_changed(callable_mp(this, &VFXBlockSizeOverLife::_curve_changed));
	}
	curve = p_curve;
	if (curve.is_valid()) {
		curve->connect_changed(callable_mp(this, &VFXBlockSizeOverLife::_curve_changed));
	}
	// The texture follows later edits of the curve on its own.
	curve_texture->set_curve(curve);
	emit_changed();
}

Ref<Curve> VFXBlockSizeOverLife::get_curve() const {
	return curve;
}

Ref<CurveTexture> VFXBlockSizeOverLife::get_curve_texture() const {
	return curve_texture;
}

String VFXBlockSizeOverLife::get_block_name() const {
	return "Size Over Life";
}

uint32_t VFXBlockSizeOverLife::get_supported_stages() const {
	return STAGE_UPDATE;
}

void VFXBlockSizeOverLife::generate(VFXCodeBuilder &p_builder, Stage p_stage) const {
	if (curve.is_null() && get_binding("curve") == StringName()) {
		return;
	}
	// The compiler copies `size` into base_size at the end of start().
	p_builder.declare_attribute("base_size", Variant::FLOAT);
	const String sampler = p_builder.texture(this, "curve", curve_texture);
	const String life = declare(p_builder, "float", "life", "clamp(" + p_builder.attribute("age") + ", 0.0, 1.0)");
	p_builder.line(p_builder.attribute("size") + " = " + p_builder.attribute("base_size") + " * texture(" + sampler + ", vec2(" + life + ", 0.0)).r;");
}

void VFXBlockSizeOverLife::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_curve", "curve"), &VFXBlockSizeOverLife::set_curve);
	ClassDB::bind_method(D_METHOD("get_curve"), &VFXBlockSizeOverLife::get_curve);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "curve", PROPERTY_HINT_RESOURCE_TYPE, "Curve"), "set_curve", "get_curve");
}

VFXBlockSizeOverLife::VFXBlockSizeOverLife() {
	curve_texture.instantiate();
	// One float per texel is all the sampler reads.
	curve_texture->set_texture_mode(CurveTexture::TEXTURE_MODE_RED);
}

// VFXBlockAngularVelocity

String VFXBlockAngularVelocity::get_block_name() const {
	return "Angular Velocity";
}

uint32_t VFXBlockAngularVelocity::get_supported_stages() const {
	return STAGE_UPDATE;
}

void VFXBlockAngularVelocity::generate(VFXCodeBuilder &p_builder, Stage p_stage) const {
	p_builder.declare_attribute("angular_velocity", Variant::FLOAT);
	p_builder.line(p_builder.attribute("angle") + " += " + p_builder.attribute("angular_velocity") + " * DELTA;");
}

void VFXBlockAngularVelocity::_bind_methods() {
}

// VFXBlockOrientAlongVelocity

String VFXBlockOrientAlongVelocity::get_block_name() const {
	return "Orient Along Velocity";
}

uint32_t VFXBlockOrientAlongVelocity::get_supported_stages() const {
	return STAGE_UPDATE;
}

void VFXBlockOrientAlongVelocity::generate(VFXCodeBuilder &p_builder, Stage p_stage) const {
	const String velocity = p_builder.attribute("velocity");
	const String speed = declare(p_builder, "float", "speed", "length(" + velocity + ")");
	const String y_axis = p_builder.local("vec3", "y_axis");
	const String x_axis = p_builder.local("vec3", "x_axis");
	// The previous x axis is the roll reference: the frame before keeps the turn continuous. When
	// it is (nearly) parallel to the velocity, the previous z axis, then a fixed axis, take over.
	const String x_prev = declare(p_builder, "vec3", "x_prev", "TRANSFORM[0].xyz / max(length(TRANSFORM[0].xyz), 0.000001)");
	const String z_prev = declare(p_builder, "vec3", "z_prev", "TRANSFORM[2].xyz / max(length(TRANSFORM[2].xyz), 0.000001)");
	const String helper = p_builder.local("vec3", "helper");
	p_builder.line("if (" + speed + " > 0.001) {");
	p_builder.line("\t" + y_axis + " = " + velocity + " / " + speed + ";");
	p_builder.line("\t" + x_axis + " = " + x_prev + " - " + y_axis + " * dot(" + x_prev + ", " + y_axis + ");");
	p_builder.line("\tif (dot(" + x_axis + ", " + x_axis + ") < 0.0001) {");
	p_builder.line("\t\t" + x_axis + " = " + z_prev + " - " + y_axis + " * dot(" + z_prev + ", " + y_axis + ");");
	p_builder.line("\t}");
	p_builder.line("\tif (dot(" + x_axis + ", " + x_axis + ") < 0.0001) {");
	p_builder.line("\t\t" + helper + " = vec3(0.0, 0.0, 1.0);");
	p_builder.line("\t\tif (abs(" + y_axis + ".z) > 0.99) {");
	p_builder.line("\t\t\t" + helper + " = vec3(1.0, 0.0, 0.0);");
	p_builder.line("\t\t}");
	p_builder.line("\t\t" + x_axis + " = cross(" + y_axis + ", " + helper + ");");
	p_builder.line("\t}");
	p_builder.line("\t" + x_axis + " = normalize(" + x_axis + ");");
	p_builder.line("\tTRANSFORM[0].xyz = " + x_axis + ";");
	p_builder.line("\tTRANSFORM[1].xyz = " + y_axis + ";");
	p_builder.line("\tTRANSFORM[2].xyz = cross(" + x_axis + ", " + y_axis + ");");
	p_builder.line("}");
}

void VFXBlockOrientAlongVelocity::_bind_methods() {
}

// VFXBlockCollide

void VFXBlockCollide::set_response(Response p_response) {
	ERR_FAIL_INDEX(p_response, RESPONSE_KILL + 1);
	if (response == p_response) {
		return;
	}
	response = p_response;
	notify_property_list_changed();
	emit_changed();
}

VFXBlockCollide::Response VFXBlockCollide::get_response() const {
	return response;
}

void VFXBlockCollide::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "bounce") {
		VFXBlockUtils::hide_unless_bound(this, p_property, response == RESPONSE_BOUNCE);
	} else if (p_property.name == "friction") {
		VFXBlockUtils::hide_unless_bound(this, p_property, response != RESPONSE_KILL);
	}
}

void VFXBlockCollide::set_bounce(double p_bounce) {
	if (bounce == p_bounce) {
		return;
	}
	bounce = p_bounce;
	emit_changed();
}

double VFXBlockCollide::get_bounce() const {
	return bounce;
}

void VFXBlockCollide::set_friction(double p_friction) {
	if (friction == p_friction) {
		return;
	}
	friction = p_friction;
	emit_changed();
}

double VFXBlockCollide::get_friction() const {
	return friction;
}

String VFXBlockCollide::get_block_name() const {
	return "Collide";
}

uint32_t VFXBlockCollide::get_supported_stages() const {
	return STAGE_UPDATE;
}

void VFXBlockCollide::generate(VFXCodeBuilder &p_builder, Stage p_stage) const {
	if (response == RESPONSE_KILL) {
		// The on-collision event is written after the update blocks and does not look at ACTIVE.
		p_builder.line("if (COLLIDED) {");
		p_builder.line("\tACTIVE = false;");
		p_builder.line("}");
		return;
	}

	// Modeled on ParticleProcessMaterial's rigid collision: push the particle out of the
	// collider, drop the normal component of its velocity, and bounce it back only when the
	// impact is fast enough (so a particle that has come to rest slides instead of jittering).
	const String velocity = p_builder.attribute("velocity");
	const String friction_value = declare(p_builder, "float", "friction", "clamp(" + p_builder.value(this, "friction") + ", 0.0, 1.0)");
	String bounce_value;
	if (response == RESPONSE_BOUNCE) {
		bounce_value = declare(p_builder, "float", "bounce", "clamp(" + p_builder.value(this, "bounce") + ", 0.0, 1.0)");
	}
	p_builder.line("if (COLLIDED) {");
	p_builder.line("\tfloat vfx_response = dot(COLLISION_NORMAL, " + velocity + ");");
	p_builder.line("\t" + p_builder.attribute("position") + " += COLLISION_NORMAL * COLLISION_DEPTH;");
	p_builder.line("\tvec3 vfx_tangent = " + velocity + " - COLLISION_NORMAL * vfx_response;");
	// Friction acts across the surface only, which keeps friction and bounce independent.
	p_builder.line("\t" + velocity + " = mix(vfx_tangent, vec3(0.0), " + friction_value + ");");
	if (response == RESPONSE_BOUNCE) {
		p_builder.line("\t" + velocity + " -= COLLISION_NORMAL * vfx_response * (" + bounce_value + " * step(2.0 / (1.0 + " + bounce_value + "), abs(vfx_response)));");
	}
	p_builder.line("}");
}

void VFXBlockCollide::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_response", "response"), &VFXBlockCollide::set_response);
	ClassDB::bind_method(D_METHOD("get_response"), &VFXBlockCollide::get_response);
	ClassDB::bind_method(D_METHOD("set_bounce", "bounce"), &VFXBlockCollide::set_bounce);
	ClassDB::bind_method(D_METHOD("get_bounce"), &VFXBlockCollide::get_bounce);
	ClassDB::bind_method(D_METHOD("set_friction", "friction"), &VFXBlockCollide::set_friction);
	ClassDB::bind_method(D_METHOD("get_friction"), &VFXBlockCollide::get_friction);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "response", PROPERTY_HINT_ENUM, "Bounce,Slide,Kill"), "set_response", "get_response");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "bounce", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_bounce", "get_bounce");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "friction", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_friction", "get_friction");

	BIND_ENUM_CONSTANT(RESPONSE_BOUNCE);
	BIND_ENUM_CONSTANT(RESPONSE_SLIDE);
	BIND_ENUM_CONSTANT(RESPONSE_KILL);
}

// VFXBlockSetAttribute

Variant::Type VFXBlockSetAttribute::_variant_type(Type p_type) {
	switch (p_type) {
		case TYPE_VECTOR2:
			return Variant::VECTOR2;
		case TYPE_VECTOR3:
			return Variant::VECTOR3;
		case TYPE_VECTOR4:
			return Variant::VECTOR4;
		default:
			return Variant::FLOAT;
	}
}

int VFXBlockSetAttribute::_component_count(Type p_type) {
	switch (p_type) {
		case TYPE_VECTOR2:
			return 2;
		case TYPE_VECTOR3:
			return 3;
		case TYPE_VECTOR4:
			return 4;
		default:
			return 1;
	}
}

void VFXBlockSetAttribute::_components_of(const Variant &p_value, double r_components[4]) {
	double *c = r_components;
	c[0] = c[1] = c[2] = c[3] = 0.0;
	switch (p_value.get_type()) {
		case Variant::BOOL:
		case Variant::INT:
		case Variant::FLOAT:
			c[0] = p_value;
			break;
		case Variant::VECTOR2: {
			const Vector2 v = p_value;
			c[0] = v.x;
			c[1] = v.y;
		} break;
		case Variant::VECTOR3: {
			const Vector3 v = p_value;
			c[0] = v.x;
			c[1] = v.y;
			c[2] = v.z;
		} break;
		case Variant::VECTOR4: {
			const Vector4 v = p_value;
			c[0] = v.x;
			c[1] = v.y;
			c[2] = v.z;
			c[3] = v.w;
		} break;
		case Variant::COLOR: {
			const Color v = p_value;
			c[0] = v.r;
			c[1] = v.g;
			c[2] = v.b;
			c[3] = v.a;
		} break;
		default:
			break;
	}
}

void VFXBlockSetAttribute::set_attribute_name(const StringName &p_attribute_name) {
	if (attribute_name == p_attribute_name) {
		return;
	}
	attribute_name = p_attribute_name;
	emit_changed();
}

StringName VFXBlockSetAttribute::get_attribute_name() const {
	return attribute_name;
}

void VFXBlockSetAttribute::set_type(Type p_type) {
	ERR_FAIL_INDEX(p_type, TYPE_VECTOR4 + 1);
	if (type == p_type) {
		return;
	}
	// The components stay as they are: `value` shows more or fewer of them.
	type = p_type;
	// `value` changes its type with it.
	notify_property_list_changed();
	emit_changed();
}

VFXBlockSetAttribute::Type VFXBlockSetAttribute::get_type() const {
	return type;
}

void VFXBlockSetAttribute::set_value(const Variant &p_value) {
	// Only the components the type shows: those it hides are kept for a change of type back.
	double incoming[4];
	_components_of(p_value, incoming);
	bool same = true;
	for (int i = 0; i < _component_count(type); i++) {
		same = same && components[i] == incoming[i];
	}
	if (same) {
		return;
	}
	for (int i = 0; i < _component_count(type); i++) {
		components[i] = incoming[i];
	}
	emit_changed();
}

Variant VFXBlockSetAttribute::get_value() const {
	const double *c = components;
	switch (type) {
		case TYPE_VECTOR2:
			return Vector2(c[0], c[1]);
		case TYPE_VECTOR3:
			return Vector3(c[0], c[1], c[2]);
		case TYPE_VECTOR4:
			return Vector4(c[0], c[1], c[2], c[3]);
		default:
			return c[0];
	}
}

String VFXBlockSetAttribute::get_block_name() const {
	return "Set Attribute";
}

uint32_t VFXBlockSetAttribute::get_supported_stages() const {
	return STAGE_INIT | STAGE_UPDATE;
}

void VFXBlockSetAttribute::generate(VFXCodeBuilder &p_builder, Stage p_stage) const {
	if (attribute_name == StringName()) {
		p_builder.error("An attribute needs a name.");
		return;
	}
	if (attribute_name == StringName("base_color") || attribute_name == StringName("base_size") || attribute_name == StringName(VFXCodeBuilder::WAS_COLLIDING)) {
		p_builder.error(vformat("The attribute name %s is reserved.", attribute_name));
		return;
	}
	p_builder.declare_attribute(attribute_name, _variant_type(type));
	p_builder.line(p_builder.attribute(attribute_name) + " = " + p_builder.value(this, "value") + ";");
}

void VFXBlockSetAttribute::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "value") {
		p_property.type = _variant_type(type);
	}
}

void VFXBlockSetAttribute::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_attribute_name", "attribute_name"), &VFXBlockSetAttribute::set_attribute_name);
	ClassDB::bind_method(D_METHOD("get_attribute_name"), &VFXBlockSetAttribute::get_attribute_name);
	ClassDB::bind_method(D_METHOD("set_type", "type"), &VFXBlockSetAttribute::set_type);
	ClassDB::bind_method(D_METHOD("get_type"), &VFXBlockSetAttribute::get_type);
	ClassDB::bind_method(D_METHOD("set_value", "value"), &VFXBlockSetAttribute::set_value);
	ClassDB::bind_method(D_METHOD("get_value"), &VFXBlockSetAttribute::get_value);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "attribute_name"), "set_attribute_name", "get_attribute_name");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "type", PROPERTY_HINT_ENUM, "Float,Vector2,Vector3,Vector4"), "set_type", "get_type");
	// The type is that of `type` (see _validate_property()).
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "value"), "set_value", "get_value");

	BIND_ENUM_CONSTANT(TYPE_FLOAT);
	BIND_ENUM_CONSTANT(TYPE_VECTOR2);
	BIND_ENUM_CONSTANT(TYPE_VECTOR3);
	BIND_ENUM_CONSTANT(TYPE_VECTOR4);
}

// VFXBlockCustomCode

void VFXBlockCustomCode::set_code(const String &p_code) {
	if (code == p_code) {
		return;
	}
	code = p_code;
	emit_changed();
}

String VFXBlockCustomCode::get_code() const {
	return code;
}

String VFXBlockCustomCode::get_block_name() const {
	return "Custom Code";
}

uint32_t VFXBlockCustomCode::get_supported_stages() const {
	return STAGE_INIT | STAGE_UPDATE;
}

void VFXBlockCustomCode::generate(VFXCodeBuilder &p_builder, Stage p_stage) const {
	p_builder.user_code(code);
}

void VFXBlockCustomCode::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_code", "code"), &VFXBlockCustomCode::set_code);
	ClassDB::bind_method(D_METHOD("get_code"), &VFXBlockCustomCode::get_code);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "code", PROPERTY_HINT_MULTILINE_TEXT), "set_code", "get_code");
}

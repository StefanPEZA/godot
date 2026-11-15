/**************************************************************************/
/*  vfx_block_utils.cpp                                                   */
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

#include "vfx_block_utils.h"

#include "vfx_block.h"
#include "vfx_compiler.h"

#include "core/math/math_funcs.h"

namespace VFXBlockUtils {

String float_literal(double p_value) {
	if (!Math::is_finite(p_value)) {
		return "0.0";
	}
	if (Math::abs(p_value) >= 1e9) {
		return String::num(p_value, 1);
	}
	return String::num_real(float(p_value), true);
}

String declare(VFXCodeBuilder &p_builder, const char *p_type, const char *p_hint, const String &p_expression) {
	const String name = p_builder.local(p_type, p_hint);
	p_builder.line(name + " = " + p_expression + ";");
	return name;
}

String random_float(VFXCodeBuilder &p_builder) {
	return declare(p_builder, "float", "rand", p_builder.random());
}

String to_emission_space(const String &p_vector) {
	return "(EMISSION_TRANSFORM * vec4(" + p_vector + ", 0.0)).xyz";
}

String point_to_emission_space(const String &p_point) {
	return "(EMISSION_TRANSFORM * vec4(" + p_point + ", 1.0)).xyz";
}

String random_between(const String &p_min, const String &p_max, const String &p_random) {
	return "mix(" + p_min + ", " + p_max + ", " + p_random + ")";
}

String unit_vector(VFXCodeBuilder &p_builder, const String &p_u_height, const String &p_u_angle) {
	const String u_height = p_u_height.is_empty() ? random_float(p_builder) : p_u_height;
	const String z = declare(p_builder, "float", "z", u_height + " * 2.0 - 1.0");
	const String u_angle = p_u_angle.is_empty() ? random_float(p_builder) : p_u_angle;
	const String phi = declare(p_builder, "float", "phi", u_angle + " * TAU");
	const String s = declare(p_builder, "float", "s", "sqrt(max(1.0 - " + z + " * " + z + ", 0.0))");
	return "vec3(" + s + " * cos(" + phi + "), " + z + ", " + s + " * sin(" + phi + "))";
}

String sample_gradient(VFXCodeBuilder &p_builder, const String &p_sampler, const String &p_coordinate) {
	const String sample = declare(p_builder, "vec4", "sample", "texture(" + p_sampler + ", vec2(" + p_coordinate + ", 0.0))");
	// The gradient texture holds the colours as they look in the editor (sRGB), above 1 too. A
	// component below 0 takes the linear part; pow() never sees it (it would give NaN, which mix()
	// does not discard).
	p_builder.line(sample + ".rgb = mix(" + sample + ".rgb * (1.0 / 12.92), pow((max(" + sample + ".rgb, vec3(0.0)) + vec3(0.055)) * (1.0 / 1.055), vec3(2.4)), step(vec3(0.04045), " + sample + ".rgb));");
	return sample;
}

void hide_unless_bound(const VFXBlock *p_block, PropertyInfo &p_property, bool p_used) {
	if (!p_used && p_block->get_binding(p_property.name) == StringName()) {
		p_property.usage &= ~PROPERTY_USAGE_EDITOR;
	}
}

Ref<GradientTexture1D> make_gradient_texture() {
	Ref<GradientTexture1D> texture;
	texture.instantiate();
	texture->set_use_hdr(true);
	return texture;
}

} // namespace VFXBlockUtils

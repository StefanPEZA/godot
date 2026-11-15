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

String sample_gradient(VFXCodeBuilder &p_builder, const String &p_sampler, const String &p_coordinate) {
	const String sample = declare(p_builder, "vec4", "sample", "texture(" + p_sampler + ", vec2(" + p_coordinate + ", 0.0))");
	// The gradient texture holds the colours as they look in the editor (sRGB).
	p_builder.line(sample + ".rgb = mix(" + sample + ".rgb * (1.0 / 12.92), pow((" + sample + ".rgb + vec3(0.055)) * (1.0 / 1.055), vec3(2.4)), step(vec3(0.04045), " + sample + ".rgb));");
	return sample;
}

} // namespace VFXBlockUtils

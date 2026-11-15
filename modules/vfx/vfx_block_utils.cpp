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

// Uses vfx_hash() of the compiler's prologue.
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

String noise_vector(const String &p_field) {
	return "vec3(vfx_noise(" + p_field + "), vfx_noise(" + p_field + " + vec3(31.416, 47.853, 12.793)), vfx_noise(" + p_field + " + vec3(93.17, 17.4, 61.3)))";
}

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
	if (!p_used && p_block->get_binding(p_property.name) == StringName() && !p_block->is_linked(p_property.name)) {
		p_property.usage &= ~PROPERTY_USAGE_EDITOR;
	}
}

bool is_name(const Variant &p_value) {
	const Variant::Type type = p_value.get_type();
	return type == Variant::STRING || type == Variant::STRING_NAME;
}

// An entry of a links Dictionary: a name mapped to [operator id >= 1, output port name].
static bool parse_link(const Variant &p_key, const Variant &p_value, StringName &r_name, int &r_operator, StringName &r_output) {
	if (!is_name(p_key) || p_value.get_type() != Variant::ARRAY) {
		return false;
	}
	const Array pair = p_value;
	if (pair.size() != 2 || pair[0].get_type() != Variant::INT || !is_name(pair[1])) {
		return false;
	}
	r_name = p_key;
	r_operator = pair[0];
	r_output = pair[1];
	return r_name != StringName() && r_operator >= 1 && r_output != StringName();
}

static Array make_link(int p_operator, const StringName &p_output) {
	Array link;
	link.push_back(p_operator);
	link.push_back(p_output);
	return link;
}

bool set_link(Dictionary &r_links, const StringName &p_name, int p_operator, const StringName &p_output) {
	ERR_FAIL_COND_V_MSG(p_name == StringName(), false, "The name of a link cannot be empty.");
	ERR_FAIL_COND_V_MSG(p_operator < 1, false, "An operator id is at least 1.");
	ERR_FAIL_COND_V_MSG(p_output == StringName(), false, "The output port name cannot be empty.");
	int operator_id = 0;
	StringName output;
	if (get_link(r_links, p_name, operator_id, output) && operator_id == p_operator && output == p_output) {
		return false;
	}
	r_links[p_name] = make_link(p_operator, p_output);
	return true;
}

bool get_link(const Dictionary &p_links, const StringName &p_name, int &r_operator, StringName &r_output) {
	const Variant *value = p_links.getptr(p_name);
	if (!value) {
		return false;
	}
	StringName name;
	return parse_link(String(p_name), *value, name, r_operator, r_output);
}

bool replace_links(Dictionary &r_links, const Dictionary &p_links, const char *p_kind) {
	const Array old_names = r_links.keys();
	r_links.clear();
	for (const KeyValue<Variant, Variant> &entry : p_links) {
		StringName name;
		int operator_id = 0;
		StringName output;
		ERR_CONTINUE_MSG(!parse_link(entry.key, entry.value, name, operator_id, output), vformat("A link must map a %s name to [operator id, output port name] with an id of at least 1.", p_kind));
		r_links[name] = make_link(operator_id, output);
	}
	bool same_names = old_names.size() == r_links.size();
	for (int i = 0; same_names && i < old_names.size(); i++) {
		same_names = r_links.has(old_names[i]);
	}
	return !same_names;
}

Ref<GradientTexture1D> make_gradient_texture() {
	Ref<GradientTexture1D> texture;
	texture.instantiate();
	texture->set_use_hdr(true);
	return texture;
}

} // namespace VFXBlockUtils

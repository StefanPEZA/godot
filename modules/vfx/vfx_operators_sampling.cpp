/**************************************************************************/
/*  vfx_operators_sampling.cpp                                            */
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

#include "vfx_operators_sampling.h"

#include "vfx_block_utils.h"
#include "vfx_compiler.h"
#include "vfx_operators_input.h"
#include "vfx_system.h"

#include "core/object/class_db.h"

namespace {

VFXOperator::Port make_port(const StringName &p_name, VFXOperator::PortType p_type, real_t p_default = 0.0, bool p_required = false) {
	VFXOperator::Port port;
	port.name = p_name;
	port.type = p_type;
	port.required = p_required;
	port.default_value = Vector4(p_default, p_default, p_default, p_default);
	return port;
}

// The sampler to read: the uniform of the parameter if the operator names one, else the texture
// the operator owns. Returns "" after reporting why there is none.
String get_sampler(VFXCodeBuilder &p_builder, const StringName &p_parameter_name, VFXSystem::ParameterType p_type, bool p_has_own, const Ref<Texture2D> &p_own_texture, const char *p_missing_message) {
	if (p_parameter_name != StringName()) {
		const VFXSystem *system = p_builder.get_system();
		const int index = system ? system->find_parameter(p_parameter_name) : -1;
		if (index != -1 && system->get_parameter_type(index) != p_type) {
			p_builder.error(vformat("Parameter %s is a %s, not a %s.", p_parameter_name, VFXOperatorParameter::get_parameter_type_name(system->get_parameter_type(index)), VFXOperatorParameter::get_parameter_type_name(p_type)));
			return String();
		}
		// A missing parameter is reported by the builder.
		return p_builder.parameter_uniform(p_parameter_name);
	}
	if (!p_has_own) {
		p_builder.error(p_missing_message);
		return String();
	}
	return p_builder.texture_uniform(p_own_texture, true);
}

} // namespace

// VFXOperatorSampleCurve

void VFXOperatorSampleCurve::set_curve(const Ref<Curve> &p_curve) {
	if (curve == p_curve) {
		return;
	}
	const bool structural = curve.is_null() != p_curve.is_null();
	curve = p_curve;
	// The texture follows later edits of the curve on its own.
	curve_texture->set_curve(curve);
	if (structural) {
		emit_changed();
	}
}

Ref<Curve> VFXOperatorSampleCurve::get_curve() const {
	return curve;
}

Ref<CurveTexture> VFXOperatorSampleCurve::get_curve_texture() const {
	return curve_texture;
}

void VFXOperatorSampleCurve::set_parameter_name(const StringName &p_parameter_name) {
	if (parameter_name == p_parameter_name) {
		return;
	}
	parameter_name = p_parameter_name;
	emit_changed();
}

StringName VFXOperatorSampleCurve::get_parameter_name() const {
	return parameter_name;
}

String VFXOperatorSampleCurve::get_operator_name() const {
	return "Sample Curve";
}

void VFXOperatorSampleCurve::get_input_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("t", PORT_FLOAT));
}

void VFXOperatorSampleCurve::get_output_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("value", PORT_FLOAT));
}

void VFXOperatorSampleCurve::generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const {
	const String sampler = get_sampler(p_builder, parameter_name, VFXSystem::PARAM_CURVE, curve.is_valid(), curve_texture, "No curve.");
	if (sampler.is_empty()) {
		r_outputs.push_back("0.0");
		return;
	}
	r_outputs.push_back("texture(" + sampler + ", vec2(" + p_inputs[0] + ", 0.0)).r");
}

bool VFXOperatorSampleCurve::rename_parameter(const StringName &p_from, const StringName &p_to) {
	if (parameter_name != p_from) {
		return false;
	}
	parameter_name = p_to;
	emit_changed();
	return true;
}

void VFXOperatorSampleCurve::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_curve", "curve"), &VFXOperatorSampleCurve::set_curve);
	ClassDB::bind_method(D_METHOD("get_curve"), &VFXOperatorSampleCurve::get_curve);
	ClassDB::bind_method(D_METHOD("set_parameter_name", "parameter_name"), &VFXOperatorSampleCurve::set_parameter_name);
	ClassDB::bind_method(D_METHOD("get_parameter_name"), &VFXOperatorSampleCurve::get_parameter_name);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "curve", PROPERTY_HINT_RESOURCE_TYPE, "Curve"), "set_curve", "get_curve");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "parameter_name"), "set_parameter_name", "get_parameter_name");
}

VFXOperatorSampleCurve::VFXOperatorSampleCurve() {
	curve_texture.instantiate();
	// One float per texel is all the sampler reads.
	curve_texture->set_texture_mode(CurveTexture::TEXTURE_MODE_RED);
}

// VFXOperatorSampleGradient

void VFXOperatorSampleGradient::set_gradient(const Ref<Gradient> &p_gradient) {
	if (gradient == p_gradient) {
		return;
	}
	const bool structural = gradient.is_null() != p_gradient.is_null();
	gradient = p_gradient;
	// The texture follows later edits of the gradient on its own.
	gradient_texture->set_gradient(gradient);
	if (structural) {
		emit_changed();
	}
}

Ref<Gradient> VFXOperatorSampleGradient::get_gradient() const {
	return gradient;
}

Ref<GradientTexture1D> VFXOperatorSampleGradient::get_gradient_texture() const {
	return gradient_texture;
}

void VFXOperatorSampleGradient::set_parameter_name(const StringName &p_parameter_name) {
	if (parameter_name == p_parameter_name) {
		return;
	}
	parameter_name = p_parameter_name;
	emit_changed();
}

StringName VFXOperatorSampleGradient::get_parameter_name() const {
	return parameter_name;
}

String VFXOperatorSampleGradient::get_operator_name() const {
	return "Sample Gradient";
}

void VFXOperatorSampleGradient::get_input_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("t", PORT_FLOAT));
}

void VFXOperatorSampleGradient::get_output_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("color", PORT_COLOR));
}

void VFXOperatorSampleGradient::generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const {
	const String sampler = get_sampler(p_builder, parameter_name, VFXSystem::PARAM_GRADIENT, gradient.is_valid(), gradient_texture, "No gradient.");
	if (sampler.is_empty()) {
		r_outputs.push_back("vec4(0.0)");
		return;
	}
	r_outputs.push_back(VFXBlockUtils::sample_gradient(p_builder, sampler, p_inputs[0]));
}

bool VFXOperatorSampleGradient::rename_parameter(const StringName &p_from, const StringName &p_to) {
	if (parameter_name != p_from) {
		return false;
	}
	parameter_name = p_to;
	emit_changed();
	return true;
}

void VFXOperatorSampleGradient::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_gradient", "gradient"), &VFXOperatorSampleGradient::set_gradient);
	ClassDB::bind_method(D_METHOD("get_gradient"), &VFXOperatorSampleGradient::get_gradient);
	ClassDB::bind_method(D_METHOD("set_parameter_name", "parameter_name"), &VFXOperatorSampleGradient::set_parameter_name);
	ClassDB::bind_method(D_METHOD("get_parameter_name"), &VFXOperatorSampleGradient::get_parameter_name);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "gradient", PROPERTY_HINT_RESOURCE_TYPE, "Gradient"), "set_gradient", "get_gradient");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "parameter_name"), "set_parameter_name", "get_parameter_name");
}

VFXOperatorSampleGradient::VFXOperatorSampleGradient() {
	gradient_texture = VFXBlockUtils::make_gradient_texture();
}

// VFXOperatorNoise

void VFXOperatorNoise::set_vector(bool p_vector) {
	if (vector == p_vector) {
		return;
	}
	vector = p_vector;
	emit_changed();
}

bool VFXOperatorNoise::is_vector() const {
	return vector;
}

String VFXOperatorNoise::get_operator_name() const {
	return "Noise";
}

void VFXOperatorNoise::get_input_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("position", PORT_VECTOR3, 0.0, true));
	r_ports.push_back(make_port("frequency", PORT_FLOAT, 1.0));
	r_ports.push_back(make_port("offset", PORT_VECTOR3));
}

void VFXOperatorNoise::get_output_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("value", vector ? PORT_VECTOR3 : PORT_FLOAT));
}

void VFXOperatorNoise::generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const {
	p_builder.add_function("vfx_noise", VFXBlockUtils::NOISE_FUNCTIONS);
	// A local: the vector noise reads the field three times.
	const String field = VFXBlockUtils::declare(p_builder, "vec3", "field", p_inputs[0] + " * " + p_inputs[1] + " + " + p_inputs[2]);
	r_outputs.push_back(vector ? VFXBlockUtils::noise_vector(field) : "vfx_noise(" + field + ")");
}

void VFXOperatorNoise::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_vector", "vector"), &VFXOperatorNoise::set_vector);
	ClassDB::bind_method(D_METHOD("is_vector"), &VFXOperatorNoise::is_vector);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "vector"), "set_vector", "is_vector");
}

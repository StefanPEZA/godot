/**************************************************************************/
/*  vfx_operators_input.cpp                                               */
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

#include "vfx_operators_input.h"

#include "vfx_block.h"
#include "vfx_compiler.h"

#include "core/object/class_db.h"

namespace {

// The port types a custom attribute can have: it is stored as a float or a vector.
constexpr const char *ATTRIBUTE_TYPE_HINT = "Float,Vector2,Vector3,Vector4";

String zero_literal(VFXOperator::PortType p_type) {
	return p_type == VFXOperator::PORT_FLOAT ? String("0.0") : VFXOperator::get_glsl_type(p_type) + "(0.0)";
}

Variant::Type variant_type(VFXOperator::PortType p_type) {
	switch (p_type) {
		case VFXOperator::PORT_VECTOR2:
			return Variant::VECTOR2;
		case VFXOperator::PORT_VECTOR3:
			return Variant::VECTOR3;
		case VFXOperator::PORT_VECTOR4:
		case VFXOperator::PORT_COLOR:
			return Variant::VECTOR4;
		default:
			return Variant::FLOAT;
	}
}

} // namespace

// VFXOperatorConstant

String VFXOperatorConstant::get_operator_name() const {
	return "Constant";
}

String VFXOperatorConstant::get_operator_category() const {
	return "Inputs";
}

void VFXOperatorConstant::get_input_ports(LocalVector<Port> &r_ports) const {
	Port port = make_port("value", type);
	port.linkable = false;
	r_ports.push_back(port);
}

void VFXOperatorConstant::get_output_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("value", type));
}

void VFXOperatorConstant::generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const {
	r_outputs.push_back(p_inputs[0]);
}

// VFXOperatorParameter

String VFXOperatorParameter::get_parameter_type_name(VFXSystem::ParameterType p_type) {
	switch (p_type) {
		case VFXSystem::PARAM_FLOAT:
			return "Float";
		case VFXSystem::PARAM_INT:
			return "Int";
		case VFXSystem::PARAM_BOOL:
			return "Bool";
		case VFXSystem::PARAM_VECTOR2:
			return "Vector2";
		case VFXSystem::PARAM_VECTOR3:
			return "Vector3";
		case VFXSystem::PARAM_COLOR:
			return "Color";
		case VFXSystem::PARAM_TEXTURE:
			return "Texture";
		case VFXSystem::PARAM_CURVE:
			return "Curve";
		case VFXSystem::PARAM_GRADIENT:
			return "Gradient";
	}
	return String();
}

bool VFXOperatorParameter::can_read_type(VFXSystem::ParameterType p_type) {
	switch (p_type) {
		case VFXSystem::PARAM_FLOAT:
		case VFXSystem::PARAM_INT:
		case VFXSystem::PARAM_VECTOR2:
		case VFXSystem::PARAM_VECTOR3:
		case VFXSystem::PARAM_COLOR:
			return true;
		default:
			return false;
	}
}

VFXOperator::PortType VFXOperatorParameter::_port_type(VFXSystem::ParameterType p_type) {
	switch (p_type) {
		case VFXSystem::PARAM_VECTOR2:
			return PORT_VECTOR2;
		case VFXSystem::PARAM_VECTOR3:
			return PORT_VECTOR3;
		case VFXSystem::PARAM_COLOR:
			return PORT_COLOR;
		default:
			return PORT_FLOAT;
	}
}

void VFXOperatorParameter::set_parameter_name(const StringName &p_parameter_name) {
	if (parameter_name == p_parameter_name) {
		return;
	}
	parameter_name = p_parameter_name;
	emit_changed();
}

StringName VFXOperatorParameter::get_parameter_name() const {
	return parameter_name;
}

void VFXOperatorParameter::set_parameter_type(VFXSystem::ParameterType p_type) {
	ERR_FAIL_INDEX(p_type, VFXSystem::PARAM_GRADIENT + 1);
	if (parameter_type == p_type) {
		return;
	}
	parameter_type = p_type;
	emit_changed();
}

VFXSystem::ParameterType VFXOperatorParameter::get_parameter_type() const {
	return parameter_type;
}

String VFXOperatorParameter::get_operator_name() const {
	return "Parameter";
}

String VFXOperatorParameter::get_operator_category() const {
	return "Inputs";
}

void VFXOperatorParameter::get_input_ports(LocalVector<Port> &r_ports) const {
}

void VFXOperatorParameter::get_output_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("value", _port_type(parameter_type)));
}

void VFXOperatorParameter::generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const {
	const PortType port_type = _port_type(parameter_type);
	const VFXSystem *system = p_builder.get_system();
	const int index = system ? system->find_parameter(parameter_name) : -1;
	if (index == -1) {
		p_builder.error(vformat("Missing parameter %s.", parameter_name));
		r_outputs.push_back(zero_literal(port_type));
		return;
	}
	const VFXSystem::ParameterType actual = system->get_parameter_type(index);
	if (!can_read_type(actual)) {
		p_builder.error(vformat("Parameter %s cannot be read by an operator.", parameter_name));
		r_outputs.push_back(zero_literal(port_type));
		return;
	}
	if (actual != parameter_type) {
		p_builder.error(vformat("Parameter %s is a %s, not a %s.", parameter_name, get_parameter_type_name(actual), get_parameter_type_name(parameter_type)));
		r_outputs.push_back(zero_literal(port_type));
		return;
	}
	const String uniform = p_builder.parameter_uniform(parameter_name);
	r_outputs.push_back(actual == VFXSystem::PARAM_INT ? "float(" + uniform + ")" : uniform);
}

bool VFXOperatorParameter::rename_parameter(const StringName &p_from, const StringName &p_to) {
	if (!_rename_parameter_name(parameter_name, p_from, p_to)) {
		return false;
	}
	emit_changed();
	return true;
}

void VFXOperatorParameter::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_parameter_name", "parameter_name"), &VFXOperatorParameter::set_parameter_name);
	ClassDB::bind_method(D_METHOD("get_parameter_name"), &VFXOperatorParameter::get_parameter_name);
	ClassDB::bind_method(D_METHOD("set_parameter_type", "parameter_type"), &VFXOperatorParameter::set_parameter_type);
	ClassDB::bind_method(D_METHOD("get_parameter_type"), &VFXOperatorParameter::get_parameter_type);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "parameter_name"), "set_parameter_name", "get_parameter_name");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "parameter_type", PROPERTY_HINT_ENUM, "Float,Int,Bool,Vector2,Vector3,Color,Texture,Curve,Gradient"), "set_parameter_type", "get_parameter_type");
}

// VFXOperatorAttribute

VFXOperator::PortType VFXOperatorAttribute::_output_type() const {
	switch (attribute) {
		case ATTRIBUTE_POSITION:
		case ATTRIBUTE_VELOCITY:
			return PORT_VECTOR3;
		case ATTRIBUTE_COLOR:
			return PORT_COLOR;
		case ATTRIBUTE_CUSTOM:
			return custom_type;
		default:
			return PORT_FLOAT;
	}
}

void VFXOperatorAttribute::set_attribute(Attribute p_attribute) {
	ERR_FAIL_INDEX(p_attribute, ATTRIBUTE_CUSTOM + 1);
	if (attribute == p_attribute) {
		return;
	}
	attribute = p_attribute;
	// The custom settings show only for a custom attribute.
	notify_property_list_changed();
	emit_changed();
}

VFXOperatorAttribute::Attribute VFXOperatorAttribute::get_attribute() const {
	return attribute;
}

void VFXOperatorAttribute::set_custom_name(const StringName &p_custom_name) {
	if (custom_name == p_custom_name) {
		return;
	}
	custom_name = p_custom_name;
	emit_changed();
}

StringName VFXOperatorAttribute::get_custom_name() const {
	return custom_name;
}

void VFXOperatorAttribute::set_custom_type(PortType p_type) {
	ERR_FAIL_INDEX(p_type, PORT_COLOR);
	if (custom_type == p_type) {
		return;
	}
	custom_type = p_type;
	emit_changed();
}

VFXOperator::PortType VFXOperatorAttribute::get_custom_type() const {
	return custom_type;
}

String VFXOperatorAttribute::get_operator_name() const {
	return "Attribute";
}

String VFXOperatorAttribute::get_operator_category() const {
	return "Inputs";
}

void VFXOperatorAttribute::get_input_ports(LocalVector<Port> &r_ports) const {
}

void VFXOperatorAttribute::get_output_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("value", _output_type()));
}

void VFXOperatorAttribute::generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const {
	String value;
	switch (attribute) {
		case ATTRIBUTE_POSITION:
			value = p_builder.attribute("position");
			break;
		case ATTRIBUTE_VELOCITY:
			value = p_builder.attribute("velocity");
			break;
		case ATTRIBUTE_COLOR:
			value = p_builder.attribute("color");
			break;
		case ATTRIBUTE_SIZE:
			value = p_builder.attribute("size");
			break;
		case ATTRIBUTE_ANGLE:
			value = p_builder.attribute("angle");
			break;
		case ATTRIBUTE_AGE:
			// The stored age is a fraction of the lifetime.
			value = "(" + p_builder.attribute("age") + " * " + p_builder.attribute("lifetime") + ")";
			break;
		case ATTRIBUTE_AGE_FRACTION:
			value = p_builder.attribute("age");
			break;
		case ATTRIBUTE_LIFETIME:
			value = p_builder.attribute("lifetime");
			break;
		case ATTRIBUTE_CUSTOM: {
			if (custom_name == StringName()) {
				p_builder.error("An attribute needs a name.");
			} else if (custom_name == StringName("base_color") || custom_name == StringName("base_size") || custom_name == StringName(VFXCodeBuilder::WAS_COLLIDING)) {
				p_builder.error(vformat("Attribute %s is reserved.", custom_name));
			} else {
				p_builder.declare_attribute(custom_name, variant_type(custom_type));
				// A name that cannot be declared (a fixed one of another type) is reported above.
				if (p_builder.has_attribute(custom_name)) {
					value = p_builder.attribute(custom_name);
				}
			}
		} break;
	}
	r_outputs.push_back(value.is_empty() ? zero_literal(_output_type()) : value);
}

void VFXOperatorAttribute::_validate_property(PropertyInfo &p_property) const {
	if ((p_property.name == "custom_name" || p_property.name == "custom_type") && attribute != ATTRIBUTE_CUSTOM) {
		p_property.usage &= ~PROPERTY_USAGE_EDITOR;
	}
}

void VFXOperatorAttribute::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_attribute", "attribute"), &VFXOperatorAttribute::set_attribute);
	ClassDB::bind_method(D_METHOD("get_attribute"), &VFXOperatorAttribute::get_attribute);
	ClassDB::bind_method(D_METHOD("set_custom_name", "custom_name"), &VFXOperatorAttribute::set_custom_name);
	ClassDB::bind_method(D_METHOD("get_custom_name"), &VFXOperatorAttribute::get_custom_name);
	ClassDB::bind_method(D_METHOD("set_custom_type", "custom_type"), &VFXOperatorAttribute::set_custom_type);
	ClassDB::bind_method(D_METHOD("get_custom_type"), &VFXOperatorAttribute::get_custom_type);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "attribute", PROPERTY_HINT_ENUM, "Position,Velocity,Color,Size,Angle,Age,Age Fraction,Lifetime,Custom"), "set_attribute", "get_attribute");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "custom_name"), "set_custom_name", "get_custom_name");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "custom_type", PROPERTY_HINT_ENUM, ATTRIBUTE_TYPE_HINT), "set_custom_type", "get_custom_type");

	BIND_ENUM_CONSTANT(ATTRIBUTE_POSITION);
	BIND_ENUM_CONSTANT(ATTRIBUTE_VELOCITY);
	BIND_ENUM_CONSTANT(ATTRIBUTE_COLOR);
	BIND_ENUM_CONSTANT(ATTRIBUTE_SIZE);
	BIND_ENUM_CONSTANT(ATTRIBUTE_ANGLE);
	BIND_ENUM_CONSTANT(ATTRIBUTE_AGE);
	BIND_ENUM_CONSTANT(ATTRIBUTE_AGE_FRACTION);
	BIND_ENUM_CONSTANT(ATTRIBUTE_LIFETIME);
	BIND_ENUM_CONSTANT(ATTRIBUTE_CUSTOM);
}

// VFXOperatorCollision

String VFXOperatorCollision::get_operator_name() const {
	return "Collision";
}

String VFXOperatorCollision::get_operator_category() const {
	return "Inputs";
}

void VFXOperatorCollision::get_input_ports(LocalVector<Port> &r_ports) const {
}

void VFXOperatorCollision::get_output_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("collided", PORT_FLOAT));
	r_ports.push_back(make_port("normal", PORT_VECTOR3));
	r_ports.push_back(make_port("depth", PORT_FLOAT));
}

uint32_t VFXOperatorCollision::get_supported_stages() const {
	return VFXBlock::STAGE_UPDATE;
}

void VFXOperatorCollision::generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const {
	r_outputs.push_back("(COLLIDED ? 1.0 : 0.0)");
	r_outputs.push_back("COLLISION_NORMAL");
	r_outputs.push_back("COLLISION_DEPTH");
}

// VFXOperatorTime

String VFXOperatorTime::get_operator_name() const {
	return "Time";
}

String VFXOperatorTime::get_operator_category() const {
	return "Inputs";
}

void VFXOperatorTime::get_input_ports(LocalVector<Port> &r_ports) const {
}

void VFXOperatorTime::get_output_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("time", PORT_FLOAT));
	r_ports.push_back(make_port("delta", PORT_FLOAT));
}

void VFXOperatorTime::generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const {
	r_outputs.push_back("TIME");
	r_outputs.push_back("DELTA");
}

// VFXOperatorRandom

String VFXOperatorRandom::get_operator_name() const {
	return "Random";
}

String VFXOperatorRandom::get_operator_category() const {
	return "Inputs";
}

void VFXOperatorRandom::get_input_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("min", type, 0.0));
	r_ports.push_back(make_port("max", type, 1.0));
}

void VFXOperatorRandom::get_output_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("value", type));
}

void VFXOperatorRandom::generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const {
	int components = 1;
	switch (type) {
		case PORT_FLOAT:
			break;
		case PORT_VECTOR2:
			components = 2;
			break;
		case PORT_VECTOR3:
			components = 3;
			break;
		case PORT_VECTOR4:
		case PORT_COLOR:
			components = 4;
			break;
	}
	r_outputs.push_back("mix(" + p_inputs[0] + ", " + p_inputs[1] + ", " + p_builder.particle_random(components) + ")");
}

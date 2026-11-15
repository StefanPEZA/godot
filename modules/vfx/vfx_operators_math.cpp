/**************************************************************************/
/*  vfx_operators_math.cpp                                                */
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

#include "vfx_operators_math.h"

#include "vfx_compiler.h"

#include "core/object/class_db.h"

namespace {

// The port types of a vector: the values are those of PortType.
constexpr const char *VECTOR_SIZE_HINT = "Vector2:1,Vector3:2,Vector4:3";

String zero_literal(VFXOperator::PortType p_type) {
	return p_type == VFXOperator::PORT_FLOAT ? String("0.0") : VFXOperator::get_glsl_type(p_type) + "(0.0)";
}

// `p_type(p_literal)`: a literal of the type of the port, a scalar broadcast for a vector.
String typed_literal(VFXOperator::PortType p_type, const String &p_literal) {
	return VFXOperator::get_glsl_type(p_type) + "(" + p_literal + ")";
}

int component_count(VFXOperator::PortType p_type) {
	switch (p_type) {
		case VFXOperator::PORT_FLOAT:
			return 1;
		case VFXOperator::PORT_VECTOR2:
			return 2;
		case VFXOperator::PORT_VECTOR3:
			return 3;
		case VFXOperator::PORT_VECTOR4:
		case VFXOperator::PORT_COLOR:
			return 4;
	}
	return 1;
}

constexpr const char *COMPONENTS = "xyzw";

} // namespace

// VFXOperatorBinary

namespace {

struct BinaryOperation {
	const char *name;
	// `$a` and `$b` stand for the inputs.
	const char *expression;
};

const BinaryOperation BINARY_OPERATIONS[] = {
	{ "Add", "($a + $b)" },
	{ "Subtract", "($a - $b)" },
	{ "Multiply", "($a * $b)" },
	{ "Divide", "($a / $b)" },
	{ "Min", "min($a, $b)" },
	{ "Max", "max($a, $b)" },
	{ "Power", "pow($a, $b)" },
	{ "Modulo", "mod($a, $b)" },
	{ "Step", "step($a, $b)" },
};

} // namespace

void VFXOperatorBinary::set_operation(Operation p_operation) {
	ERR_FAIL_INDEX(p_operation, OPERATION_STEP + 1);
	if (operation == p_operation) {
		return;
	}
	operation = p_operation;
	// The name of the operator follows the operation.
	notify_property_list_changed();
	emit_changed();
}

VFXOperatorBinary::Operation VFXOperatorBinary::get_operation() const {
	return operation;
}

String VFXOperatorBinary::get_operator_name() const {
	return BINARY_OPERATIONS[operation].name;
}

String VFXOperatorBinary::get_operator_category() const {
	return "Math";
}

void VFXOperatorBinary::get_input_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("a", type, 0.0));
	r_ports.push_back(make_port("b", type, 1.0));
}

void VFXOperatorBinary::get_output_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("result", type));
}

void VFXOperatorBinary::generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const {
	r_outputs.push_back(String(BINARY_OPERATIONS[operation].expression).replace("$a", p_inputs[0]).replace("$b", p_inputs[1]));
}

void VFXOperatorBinary::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_operation", "operation"), &VFXOperatorBinary::set_operation);
	ClassDB::bind_method(D_METHOD("get_operation"), &VFXOperatorBinary::get_operation);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "operation", PROPERTY_HINT_ENUM, "Add,Subtract,Multiply,Divide,Min,Max,Power,Modulo,Step"), "set_operation", "get_operation");

	BIND_ENUM_CONSTANT(OPERATION_ADD);
	BIND_ENUM_CONSTANT(OPERATION_SUBTRACT);
	BIND_ENUM_CONSTANT(OPERATION_MULTIPLY);
	BIND_ENUM_CONSTANT(OPERATION_DIVIDE);
	BIND_ENUM_CONSTANT(OPERATION_MIN);
	BIND_ENUM_CONSTANT(OPERATION_MAX);
	BIND_ENUM_CONSTANT(OPERATION_POWER);
	BIND_ENUM_CONSTANT(OPERATION_MODULO);
	BIND_ENUM_CONSTANT(OPERATION_STEP);
}

// VFXOperatorUnary

namespace {

struct UnaryOperation {
	const char *name;
	// `$x` stands for the input.
	const char *expression;
};

const UnaryOperation UNARY_OPERATIONS[] = {
	{ "Negate", "(-$x)" },
	{ "Abs", "abs($x)" },
	{ "One Minus", "(1.0 - $x)" },
	{ "Saturate", "clamp($x, 0.0, 1.0)" },
	{ "Floor", "floor($x)" },
	{ "Ceil", "ceil($x)" },
	{ "Round", "round($x)" },
	{ "Fract", "fract($x)" },
	{ "Sign", "sign($x)" },
	{ "Sqrt", "sqrt($x)" },
	{ "Exp", "exp($x)" },
	{ "Log", "log($x)" },
	{ "Sin", "sin($x)" },
	{ "Cos", "cos($x)" },
	{ "Tan", "tan($x)" },
};

} // namespace

void VFXOperatorUnary::set_operation(Operation p_operation) {
	ERR_FAIL_INDEX(p_operation, OPERATION_TAN + 1);
	if (operation == p_operation) {
		return;
	}
	operation = p_operation;
	// The name of the operator follows the operation.
	notify_property_list_changed();
	emit_changed();
}

VFXOperatorUnary::Operation VFXOperatorUnary::get_operation() const {
	return operation;
}

String VFXOperatorUnary::get_operator_name() const {
	return UNARY_OPERATIONS[operation].name;
}

String VFXOperatorUnary::get_operator_category() const {
	return "Math";
}

void VFXOperatorUnary::get_input_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("x", type, 0.0, true));
}

void VFXOperatorUnary::get_output_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("result", type));
}

void VFXOperatorUnary::generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const {
	r_outputs.push_back(String(UNARY_OPERATIONS[operation].expression).replace("$x", p_inputs[0]));
}

void VFXOperatorUnary::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_operation", "operation"), &VFXOperatorUnary::set_operation);
	ClassDB::bind_method(D_METHOD("get_operation"), &VFXOperatorUnary::get_operation);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "operation", PROPERTY_HINT_ENUM, "Negate,Abs,One Minus,Saturate,Floor,Ceil,Round,Fract,Sign,Sqrt,Exp,Log,Sin,Cos,Tan"), "set_operation", "get_operation");

	BIND_ENUM_CONSTANT(OPERATION_NEGATE);
	BIND_ENUM_CONSTANT(OPERATION_ABS);
	BIND_ENUM_CONSTANT(OPERATION_ONE_MINUS);
	BIND_ENUM_CONSTANT(OPERATION_SATURATE);
	BIND_ENUM_CONSTANT(OPERATION_FLOOR);
	BIND_ENUM_CONSTANT(OPERATION_CEIL);
	BIND_ENUM_CONSTANT(OPERATION_ROUND);
	BIND_ENUM_CONSTANT(OPERATION_FRACT);
	BIND_ENUM_CONSTANT(OPERATION_SIGN);
	BIND_ENUM_CONSTANT(OPERATION_SQRT);
	BIND_ENUM_CONSTANT(OPERATION_EXP);
	BIND_ENUM_CONSTANT(OPERATION_LOG);
	BIND_ENUM_CONSTANT(OPERATION_SIN);
	BIND_ENUM_CONSTANT(OPERATION_COS);
	BIND_ENUM_CONSTANT(OPERATION_TAN);
}

// VFXOperatorMix

String VFXOperatorMix::get_operator_name() const {
	return "Mix";
}

String VFXOperatorMix::get_operator_category() const {
	return "Math";
}

void VFXOperatorMix::get_input_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("a", type, 0.0));
	r_ports.push_back(make_port("b", type, 1.0));
	r_ports.push_back(make_port("t", type, 0.5));
}

void VFXOperatorMix::get_output_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("result", type));
}

void VFXOperatorMix::generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const {
	r_outputs.push_back("mix(" + p_inputs[0] + ", " + p_inputs[1] + ", " + p_inputs[2] + ")");
}

// VFXOperatorClamp

String VFXOperatorClamp::get_operator_name() const {
	return "Clamp";
}

String VFXOperatorClamp::get_operator_category() const {
	return "Math";
}

void VFXOperatorClamp::get_input_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("x", type, 0.0, true));
	r_ports.push_back(make_port("min", type, 0.0));
	r_ports.push_back(make_port("max", type, 1.0));
}

void VFXOperatorClamp::get_output_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("result", type));
}

void VFXOperatorClamp::generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const {
	r_outputs.push_back("clamp(" + p_inputs[0] + ", " + p_inputs[1] + ", " + p_inputs[2] + ")");
}

// VFXOperatorSmoothstep

String VFXOperatorSmoothstep::get_operator_name() const {
	return "Smoothstep";
}

String VFXOperatorSmoothstep::get_operator_category() const {
	return "Math";
}

void VFXOperatorSmoothstep::get_input_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("edge0", type, 0.0));
	r_ports.push_back(make_port("edge1", type, 1.0));
	r_ports.push_back(make_port("x", type, 0.0, true));
}

void VFXOperatorSmoothstep::get_output_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("result", type));
}

void VFXOperatorSmoothstep::generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const {
	r_outputs.push_back("smoothstep(" + p_inputs[0] + ", " + p_inputs[1] + ", " + p_inputs[2] + ")");
}

// VFXOperatorRemap

String VFXOperatorRemap::get_operator_name() const {
	return "Remap";
}

String VFXOperatorRemap::get_operator_category() const {
	return "Math";
}

void VFXOperatorRemap::get_input_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("x", type, 0.0, true));
	r_ports.push_back(make_port("in_min", type, 0.0));
	r_ports.push_back(make_port("in_max", type, 1.0));
	r_ports.push_back(make_port("out_min", type, 0.0));
	r_ports.push_back(make_port("out_max", type, 1.0));
}

void VFXOperatorRemap::get_output_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("result", type));
}

void VFXOperatorRemap::generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const {
	const String &x = p_inputs[0];
	const String &in_min = p_inputs[1];
	const String &in_max = p_inputs[2];
	const String &out_min = p_inputs[3];
	const String &out_max = p_inputs[4];
	const String glsl_type = get_glsl_type(type);

	// z is 1 where the input range is empty, which turns the division into 0 / 1 and the result
	// into out_min.
	const String d = p_builder.local(glsl_type, "remap_d");
	p_builder.line(d + " = " + in_max + " - " + in_min + ";");
	const String z = p_builder.local(glsl_type, "remap_z");
	p_builder.line(z + " = step(abs(" + d + "), " + typed_literal(type, "1e-12") + ");");
	r_outputs.push_back("mix(" + out_min + ", " + out_max + ", (" + x + " - " + in_min + ") / (" + d + " + " + z + ") * (" + typed_literal(type, "1.0") + " - " + z + "))");
}

// VFXOperatorVector

VFXOperator::PortType VFXOperatorVector::_vector_type() const {
	return operation == OPERATION_CROSS ? PORT_VECTOR3 : size;
}

void VFXOperatorVector::set_operation(Operation p_operation) {
	ERR_FAIL_INDEX(p_operation, OPERATION_NORMALIZE + 1);
	if (operation == p_operation) {
		return;
	}
	operation = p_operation;
	// The ports and the name of the operator follow the operation, and `size` shows only for the
	// operations it matters to.
	notify_property_list_changed();
	emit_changed();
}

VFXOperatorVector::Operation VFXOperatorVector::get_operation() const {
	return operation;
}

void VFXOperatorVector::set_size(PortType p_size) {
	ERR_FAIL_COND(p_size < PORT_VECTOR2 || p_size > PORT_VECTOR4);
	if (size == p_size) {
		return;
	}
	size = p_size;
	notify_property_list_changed();
	emit_changed();
}

VFXOperator::PortType VFXOperatorVector::get_size() const {
	return size;
}

String VFXOperatorVector::get_operator_name() const {
	switch (operation) {
		case OPERATION_LENGTH:
			return "Length";
		case OPERATION_DISTANCE:
			return "Distance";
		case OPERATION_DOT:
			return "Dot";
		case OPERATION_CROSS:
			return "Cross";
		case OPERATION_NORMALIZE:
			return "Normalize";
	}
	return String();
}

String VFXOperatorVector::get_operator_category() const {
	return "Vector";
}

void VFXOperatorVector::get_input_ports(LocalVector<Port> &r_ports) const {
	const PortType vector_type = _vector_type();
	r_ports.push_back(make_port("a", vector_type, 0.0, true));
	if (operation == OPERATION_DISTANCE || operation == OPERATION_DOT || operation == OPERATION_CROSS) {
		r_ports.push_back(make_port("b", vector_type, 0.0));
	}
}

void VFXOperatorVector::get_output_ports(LocalVector<Port> &r_ports) const {
	switch (operation) {
		case OPERATION_LENGTH:
		case OPERATION_DISTANCE:
		case OPERATION_DOT:
			r_ports.push_back(make_port("result", PORT_FLOAT));
			break;
		case OPERATION_CROSS:
		case OPERATION_NORMALIZE:
			r_ports.push_back(make_port("result", _vector_type()));
			break;
	}
}

void VFXOperatorVector::generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const {
	switch (operation) {
		case OPERATION_LENGTH:
			r_outputs.push_back("length(" + p_inputs[0] + ")");
			break;
		case OPERATION_DISTANCE:
			r_outputs.push_back("distance(" + p_inputs[0] + ", " + p_inputs[1] + ")");
			break;
		case OPERATION_DOT:
			r_outputs.push_back("dot(" + p_inputs[0] + ", " + p_inputs[1] + ")");
			break;
		case OPERATION_CROSS:
			r_outputs.push_back("cross(" + p_inputs[0] + ", " + p_inputs[1] + ")");
			break;
		case OPERATION_NORMALIZE: {
			// A zero vector has no direction: it stays zero instead of becoming NaN.
			const PortType vector_type = _vector_type();
			const String a = p_builder.local(get_glsl_type(vector_type), "vector");
			p_builder.line(a + " = " + p_inputs[0] + ";");
			r_outputs.push_back("(dot(" + a + ", " + a + ") > 0.0 ? normalize(" + a + ") : " + zero_literal(vector_type) + ")");
		} break;
	}
}

void VFXOperatorVector::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "size" && operation == OPERATION_CROSS) {
		p_property.usage &= ~PROPERTY_USAGE_EDITOR;
	}
}

void VFXOperatorVector::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_operation", "operation"), &VFXOperatorVector::set_operation);
	ClassDB::bind_method(D_METHOD("get_operation"), &VFXOperatorVector::get_operation);
	ClassDB::bind_method(D_METHOD("set_size", "size"), &VFXOperatorVector::set_size);
	ClassDB::bind_method(D_METHOD("get_size"), &VFXOperatorVector::get_size);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "operation", PROPERTY_HINT_ENUM, "Length,Distance,Dot,Cross,Normalize"), "set_operation", "get_operation");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "size", PROPERTY_HINT_ENUM, VECTOR_SIZE_HINT), "set_size", "get_size");

	BIND_ENUM_CONSTANT(OPERATION_LENGTH);
	BIND_ENUM_CONSTANT(OPERATION_DISTANCE);
	BIND_ENUM_CONSTANT(OPERATION_DOT);
	BIND_ENUM_CONSTANT(OPERATION_CROSS);
	BIND_ENUM_CONSTANT(OPERATION_NORMALIZE);
}

// VFXOperatorCompose

VFXOperatorCompose::VFXOperatorCompose() {
	type = PORT_VECTOR3;
}

VFXOperator::PortType VFXOperatorCompose::get_min_type() const {
	return PORT_VECTOR2;
}

String VFXOperatorCompose::get_operator_name() const {
	return "Compose";
}

String VFXOperatorCompose::get_operator_category() const {
	return "Vector";
}

void VFXOperatorCompose::get_input_ports(LocalVector<Port> &r_ports) const {
	static const real_t DEFAULTS[] = { 0.0, 0.0, 0.0, 1.0 };
	const int count = component_count(type);
	for (int i = 0; i < count; i++) {
		Port port = make_port(String::chr(COMPONENTS[i]), PORT_FLOAT);
		// A float constant is the first component of the value.
		port.default_value = Vector4(DEFAULTS[i], 0, 0, 0);
		r_ports.push_back(port);
	}
}

void VFXOperatorCompose::get_output_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("vector", type));
}

void VFXOperatorCompose::generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const {
	String arguments;
	for (uint32_t i = 0; i < p_inputs.size(); i++) {
		arguments += String(i > 0 ? ", " : "") + p_inputs[i];
	}
	r_outputs.push_back(get_glsl_type(type) + "(" + arguments + ")");
}

// VFXOperatorSplit

VFXOperatorSplit::VFXOperatorSplit() {
	type = PORT_VECTOR3;
}

VFXOperator::PortType VFXOperatorSplit::get_min_type() const {
	return PORT_VECTOR2;
}

String VFXOperatorSplit::get_operator_name() const {
	return "Split";
}

String VFXOperatorSplit::get_operator_category() const {
	return "Vector";
}

void VFXOperatorSplit::get_input_ports(LocalVector<Port> &r_ports) const {
	r_ports.push_back(make_port("vector", type, 0.0, true));
}

void VFXOperatorSplit::get_output_ports(LocalVector<Port> &r_ports) const {
	const int count = component_count(type);
	for (int i = 0; i < count; i++) {
		r_ports.push_back(make_port(String::chr(COMPONENTS[i]), PORT_FLOAT));
	}
}

void VFXOperatorSplit::generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const {
	const String vector = p_builder.local(get_glsl_type(type), "vector");
	p_builder.line(vector + " = " + p_inputs[0] + ";");
	const int count = component_count(type);
	for (int i = 0; i < count; i++) {
		r_outputs.push_back(vector + "." + String::chr(COMPONENTS[i]));
	}
}


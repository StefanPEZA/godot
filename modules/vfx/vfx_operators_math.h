/**************************************************************************/
/*  vfx_operators_math.h                                                  */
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

#include "vfx_operator.h"

// Two values combined by one operation. The name of the operator follows the operation.
class VFXOperatorBinary : public VFXOperatorTyped {
	GDCLASS(VFXOperatorBinary, VFXOperatorTyped);

public:
	enum Operation {
		OPERATION_ADD,
		OPERATION_SUBTRACT,
		OPERATION_MULTIPLY,
		OPERATION_DIVIDE,
		OPERATION_MIN,
		OPERATION_MAX,
		OPERATION_POWER,
		OPERATION_MODULO,
		OPERATION_STEP,
	};

private:
	Operation operation = OPERATION_ADD;

protected:
	static void _bind_methods();

public:
	void set_operation(Operation p_operation);
	Operation get_operation() const;

	virtual String get_operator_name() const override;
	virtual String get_operator_category() const override;
	virtual void get_input_ports(LocalVector<Port> &r_ports) const override;
	virtual void get_output_ports(LocalVector<Port> &r_ports) const override;
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const override;
};

// One operation on a value, per component for a vector. The name of the operator follows the
// operation.
class VFXOperatorUnary : public VFXOperatorTyped {
	GDCLASS(VFXOperatorUnary, VFXOperatorTyped);

public:
	enum Operation {
		OPERATION_NEGATE,
		OPERATION_ABS,
		OPERATION_ONE_MINUS,
		OPERATION_SATURATE,
		OPERATION_FLOOR,
		OPERATION_CEIL,
		OPERATION_ROUND,
		OPERATION_FRACT,
		OPERATION_SIGN,
		OPERATION_SQRT,
		OPERATION_EXP,
		OPERATION_LOG,
		OPERATION_SIN,
		OPERATION_COS,
		OPERATION_TAN,
	};

private:
	Operation operation = OPERATION_NEGATE;

protected:
	static void _bind_methods();

public:
	void set_operation(Operation p_operation);
	Operation get_operation() const;

	virtual String get_operator_name() const override;
	virtual String get_operator_category() const override;
	virtual void get_input_ports(LocalVector<Port> &r_ports) const override;
	virtual void get_output_ports(LocalVector<Port> &r_ports) const override;
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const override;
};

// A blend of two values: a at t = 0, b at t = 1.
class VFXOperatorMix : public VFXOperatorTyped {
	GDCLASS(VFXOperatorMix, VFXOperatorTyped);

public:
	virtual String get_operator_name() const override;
	virtual String get_operator_category() const override;
	virtual void get_input_ports(LocalVector<Port> &r_ports) const override;
	virtual void get_output_ports(LocalVector<Port> &r_ports) const override;
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const override;
};

// A value held between a minimum and a maximum.
class VFXOperatorClamp : public VFXOperatorTyped {
	GDCLASS(VFXOperatorClamp, VFXOperatorTyped);

public:
	virtual String get_operator_name() const override;
	virtual String get_operator_category() const override;
	virtual void get_input_ports(LocalVector<Port> &r_ports) const override;
	virtual void get_output_ports(LocalVector<Port> &r_ports) const override;
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const override;
};

// A smooth step from 0 to 1 between two edges.
class VFXOperatorSmoothstep : public VFXOperatorTyped {
	GDCLASS(VFXOperatorSmoothstep, VFXOperatorTyped);

public:
	virtual String get_operator_name() const override;
	virtual String get_operator_category() const override;
	virtual void get_input_ports(LocalVector<Port> &r_ports) const override;
	virtual void get_output_ports(LocalVector<Port> &r_ports) const override;
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const override;
};

// A value moved from one range to another. An empty input range gives the start of the output
// range instead of a division by zero.
class VFXOperatorRemap : public VFXOperatorTyped {
	GDCLASS(VFXOperatorRemap, VFXOperatorTyped);

public:
	virtual String get_operator_name() const override;
	virtual String get_operator_category() const override;
	virtual void get_input_ports(LocalVector<Port> &r_ports) const override;
	virtual void get_output_ports(LocalVector<Port> &r_ports) const override;
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const override;
};

// An operation on vectors: a length, a distance, a dot or cross product, a normalization. The
// name of the operator follows the operation.
class VFXOperatorVector : public VFXOperator {
	GDCLASS(VFXOperatorVector, VFXOperator);

public:
	enum Operation {
		OPERATION_LENGTH,
		OPERATION_DISTANCE,
		OPERATION_DOT,
		OPERATION_CROSS,
		OPERATION_NORMALIZE,
	};

private:
	Operation operation = OPERATION_LENGTH;
	// Vector2 to Vector4.
	PortType size = PORT_VECTOR3;

	// The type of the vector inputs: a cross product is always of Vector3.
	PortType _vector_type() const;

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	void set_operation(Operation p_operation);
	Operation get_operation() const;
	void set_size(PortType p_size);
	PortType get_size() const;

	virtual String get_operator_name() const override;
	virtual String get_operator_category() const override;
	virtual void get_input_ports(LocalVector<Port> &r_ports) const override;
	virtual void get_output_ports(LocalVector<Port> &r_ports) const override;
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const override;
};

// A vector made of its components.
class VFXOperatorCompose : public VFXOperatorTyped {
	GDCLASS(VFXOperatorCompose, VFXOperatorTyped);

public:
	VFXOperatorCompose();

	// Vector2 to Color.
	virtual PortType get_min_type() const override;
	virtual String get_operator_name() const override;
	virtual String get_operator_category() const override;
	virtual void get_input_ports(LocalVector<Port> &r_ports) const override;
	virtual void get_output_ports(LocalVector<Port> &r_ports) const override;
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const override;
};

// The components of a vector.
class VFXOperatorSplit : public VFXOperatorTyped {
	GDCLASS(VFXOperatorSplit, VFXOperatorTyped);

public:
	VFXOperatorSplit();

	// Vector2 to Color.
	virtual PortType get_min_type() const override;
	virtual String get_operator_name() const override;
	virtual String get_operator_category() const override;
	virtual void get_input_ports(LocalVector<Port> &r_ports) const override;
	virtual void get_output_ports(LocalVector<Port> &r_ports) const override;
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const override;
};

VARIANT_ENUM_CAST(VFXOperatorBinary::Operation);
VARIANT_ENUM_CAST(VFXOperatorUnary::Operation);
VARIANT_ENUM_CAST(VFXOperatorVector::Operation);

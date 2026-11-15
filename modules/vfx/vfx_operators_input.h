/**************************************************************************/
/*  vfx_operators_input.h                                                 */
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
#include "vfx_system.h"

// A value the user types in: a constant of the operator, edited like any constant (a shader
// uniform, never a recompile).
class VFXOperatorConstant : public VFXOperatorTyped {
	GDCLASS(VFXOperatorConstant, VFXOperatorTyped);

public:
	virtual String get_operator_name() const override;
	virtual String get_operator_category() const override;
	virtual void get_input_ports(LocalVector<Port> &r_ports) const override;
	virtual void get_output_ports(LocalVector<Port> &r_ports) const override;
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const override;
};

// The value of a parameter of the system, read as its shader uniform.
class VFXOperatorParameter : public VFXOperator {
	GDCLASS(VFXOperatorParameter, VFXOperator);

	StringName parameter_name;
	VFXSystem::ParameterType parameter_type = VFXSystem::PARAM_FLOAT;

	// The type of the output port for a parameter of this type.
	static PortType _port_type(VFXSystem::ParameterType p_type);

protected:
	static void _bind_methods();

public:
	// The name of a parameter type in the errors of the operators that read parameters.
	static String get_parameter_type_name(VFXSystem::ParameterType p_type);
	// Whether the operator can read a parameter of the type: Float, Int, Vector2, Vector3 or Color
	// (the compiler reports any other; the editor offers only these).
	static bool can_read_type(VFXSystem::ParameterType p_type);

	void set_parameter_name(const StringName &p_parameter_name);
	StringName get_parameter_name() const;
	void set_parameter_type(VFXSystem::ParameterType p_type);
	VFXSystem::ParameterType get_parameter_type() const;

	virtual String get_operator_name() const override;
	virtual String get_operator_category() const override;
	virtual void get_input_ports(LocalVector<Port> &r_ports) const override;
	virtual void get_output_ports(LocalVector<Port> &r_ports) const override;
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const override;
	virtual bool rename_parameter(const StringName &p_from, const StringName &p_to) override;
};

// An attribute of the particle, as the blocks before the reader have left it.
class VFXOperatorAttribute : public VFXOperator {
	GDCLASS(VFXOperatorAttribute, VFXOperator);

public:
	enum Attribute {
		ATTRIBUTE_POSITION,
		ATTRIBUTE_VELOCITY,
		ATTRIBUTE_COLOR,
		ATTRIBUTE_SIZE,
		ATTRIBUTE_ANGLE,
		ATTRIBUTE_AGE,
		ATTRIBUTE_AGE_FRACTION,
		ATTRIBUTE_LIFETIME,
		ATTRIBUTE_CUSTOM,
	};

private:
	Attribute attribute = ATTRIBUTE_POSITION;
	StringName custom_name;
	// Float to Vector4.
	PortType custom_type = PORT_FLOAT;

	PortType _output_type() const;

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	void set_attribute(Attribute p_attribute);
	Attribute get_attribute() const;
	void set_custom_name(const StringName &p_custom_name);
	StringName get_custom_name() const;
	void set_custom_type(PortType p_type);
	PortType get_custom_type() const;

	virtual String get_operator_name() const override;
	virtual String get_operator_category() const override;
	virtual void get_input_ports(LocalVector<Port> &r_ports) const override;
	virtual void get_output_ports(LocalVector<Port> &r_ports) const override;
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const override;
};

// What the particle collided with this frame. Only the Update stage knows.
class VFXOperatorCollision : public VFXOperator {
	GDCLASS(VFXOperatorCollision, VFXOperator);

public:
	virtual String get_operator_name() const override;
	virtual String get_operator_category() const override;
	virtual void get_input_ports(LocalVector<Port> &r_ports) const override;
	virtual void get_output_ports(LocalVector<Port> &r_ports) const override;
	virtual uint32_t get_supported_stages() const override;
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const override;
};

// The time of the effect and of the frame.
class VFXOperatorTime : public VFXOperator {
	GDCLASS(VFXOperatorTime, VFXOperator);

public:
	virtual String get_operator_name() const override;
	virtual String get_operator_category() const override;
	virtual void get_input_ports(LocalVector<Port> &r_ports) const override;
	virtual void get_output_ports(LocalVector<Port> &r_ports) const override;
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const override;
};

// A number between min and max that belongs to the particle: the same in Initialize and Update,
// and independent of the random numbers the blocks draw.
class VFXOperatorRandom : public VFXOperatorTyped {
	GDCLASS(VFXOperatorRandom, VFXOperatorTyped);

public:
	virtual String get_operator_name() const override;
	virtual String get_operator_category() const override;
	virtual void get_input_ports(LocalVector<Port> &r_ports) const override;
	virtual void get_output_ports(LocalVector<Port> &r_ports) const override;
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const override;
};

VARIANT_ENUM_CAST(VFXOperatorAttribute::Attribute);

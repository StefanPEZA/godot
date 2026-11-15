/**************************************************************************/
/*  vfx_operators_sampling.h                                              */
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

#include "scene/resources/curve.h"
#include "scene/resources/curve_texture.h"
#include "scene/resources/gradient.h"
#include "scene/resources/gradient_texture.h"

// A curve sampled at `t` in [0, 1]. The curve is the one of the operator or a Curve parameter of
// the system (which wins when `parameter_name` is set). The operator owns a CurveTexture wrapping
// its curve: the shader samples it, and it follows every edit of the curve on its own, so editing
// the curve or replacing it by another needs no recompile. Only going from no curve to a curve (or
// back) changes the code, and so emits `changed`.
class VFXOperatorSampleCurve : public VFXOperator {
	GDCLASS(VFXOperatorSampleCurve, VFXOperator);

	Ref<Curve> curve;
	Ref<CurveTexture> curve_texture;
	StringName parameter_name;

protected:
	static void _bind_methods();

public:
	// The type of the parameter `parameter_name` names: the only one the operator reads.
	static constexpr VFXSystem::ParameterType PARAMETER_TYPE = VFXSystem::PARAM_CURVE;

	void set_curve(const Ref<Curve> &p_curve);
	Ref<Curve> get_curve() const;
	// The texture the generated shader samples; its curve is `get_curve()`.
	Ref<CurveTexture> get_curve_texture() const;
	void set_parameter_name(const StringName &p_parameter_name);
	StringName get_parameter_name() const;

	virtual String get_operator_name() const override;
	virtual String get_operator_category() const override;
	virtual void get_input_ports(LocalVector<Port> &r_ports) const override;
	virtual void get_output_ports(LocalVector<Port> &r_ports) const override;
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const override;
	virtual bool rename_parameter(const StringName &p_from, const StringName &p_to) override;

	VFXOperatorSampleCurve();
};

// A gradient sampled at `t` in [0, 1], as a linear colour. Owns its texture like Sample Curve.
class VFXOperatorSampleGradient : public VFXOperator {
	GDCLASS(VFXOperatorSampleGradient, VFXOperator);

	Ref<Gradient> gradient;
	Ref<GradientTexture1D> gradient_texture;
	StringName parameter_name;

protected:
	static void _bind_methods();

public:
	// The type of the parameter `parameter_name` names: the only one the operator reads.
	static constexpr VFXSystem::ParameterType PARAMETER_TYPE = VFXSystem::PARAM_GRADIENT;

	void set_gradient(const Ref<Gradient> &p_gradient);
	Ref<Gradient> get_gradient() const;
	// The texture the generated shader samples; its gradient is `get_gradient()`.
	Ref<GradientTexture1D> get_gradient_texture() const;
	void set_parameter_name(const StringName &p_parameter_name);
	StringName get_parameter_name() const;

	virtual String get_operator_name() const override;
	virtual String get_operator_category() const override;
	virtual void get_input_ports(LocalVector<Port> &r_ports) const override;
	virtual void get_output_ports(LocalVector<Port> &r_ports) const override;
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const override;
	virtual bool rename_parameter(const StringName &p_from, const StringName &p_to) override;

	VFXOperatorSampleGradient();
};

// Value noise in [-1, 1] of `position * frequency + offset`: one value, or a vector of three
// independent values (the noise Turbulence pushes particles with).
class VFXOperatorNoise : public VFXOperator {
	GDCLASS(VFXOperatorNoise, VFXOperator);

	bool vector = false;

protected:
	static void _bind_methods();

public:
	void set_vector(bool p_vector);
	bool is_vector() const;

	virtual String get_operator_name() const override;
	virtual String get_operator_category() const override;
	virtual void get_input_ports(LocalVector<Port> &r_ports) const override;
	virtual void get_output_ports(LocalVector<Port> &r_ports) const override;
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const override;
};

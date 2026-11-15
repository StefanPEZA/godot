/**************************************************************************/
/*  vfx_blocks_init.h                                                     */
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

#include "vfx_block.h"

#include "scene/resources/gradient.h"
#include "scene/resources/gradient_texture.h"

// The Initialize blocks run in start(), once per particle, in the order of the emitter's list.
// Every numeric and colour property can be bound to a system parameter.
//
// Positions and directions are written in emitter space (+Y is up) and carried to the particle
// by EMISSION_TRANSFORM. The engine makes that the identity when the emitter uses local
// coordinates, so the same code is right for both.

// Offsets the particle from the emission origin by a random point of a shape.
// Point: no offset. Sphere: a ball (or its surface) of `radius`, hollowed out below
// `inner_radius`. Box: `extents` are half sizes. Ring: a circle (or annulus) of `radius` in the
// XZ plane. Cone: a frustum opening along +Y from a base disc of `radius`, `height` long and
// widening by `angle_degrees`; `surface_only` is its side wall. All volumes and surfaces are
// sampled uniformly. `inner_radius` is used by Sphere and Ring volumes only. The Inspector
// hides the properties the shape does not read (they stay saved), unless they are bound.
class VFXBlockPositionShape : public VFXBlock {
	GDCLASS(VFXBlockPositionShape, VFXBlock);

public:
	enum Shape {
		SHAPE_POINT,
		SHAPE_SPHERE,
		SHAPE_BOX,
		SHAPE_RING,
		SHAPE_CONE,
	};

private:
	Shape shape = SHAPE_POINT;
	double radius = 1.0;
	double inner_radius = 0.0;
	Vector3 extents = Vector3(1, 1, 1);
	double height = 1.0;
	double angle_degrees = 30.0;
	bool surface_only = false;

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	void set_shape(Shape p_shape);
	Shape get_shape() const;
	void set_radius(double p_radius);
	double get_radius() const;
	void set_inner_radius(double p_inner_radius);
	double get_inner_radius() const;
	void set_extents(const Vector3 &p_extents);
	Vector3 get_extents() const;
	void set_height(double p_height);
	double get_height() const;
	void set_angle_degrees(double p_angle_degrees);
	double get_angle_degrees() const;
	void set_surface_only(bool p_surface_only);
	bool is_surface_only() const;

	virtual String get_block_name() const override;
	virtual uint32_t get_supported_stages() const override;
	virtual void generate(VFXCodeBuilder &p_builder, Stage p_stage) const override;
};

// Sets the velocity to a random speed along a direction, carried out of emitter space by
// EMISSION_TRANSFORM (so the node's scale scales it). Direction: `direction`. Cone: a uniformly
// random direction within `spread_degrees` of `direction`. Radial: away from the emission origin
// through the position the blocks before this one made (so it depends on the block order: a
// Position block must come first), taken back into emitter space; a random direction if the
// particle is exactly on the origin. The Inspector hides the properties the mode does not read.
class VFXBlockVelocity : public VFXBlock {
	GDCLASS(VFXBlockVelocity, VFXBlock);

public:
	enum Mode {
		MODE_DIRECTION,
		MODE_CONE,
		MODE_RADIAL,
	};

private:
	Mode mode = MODE_DIRECTION;
	Vector3 direction = Vector3(0, 1, 0);
	double spread_degrees = 15.0;
	double speed_min = 1.0;
	double speed_max = 1.0;

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	void set_mode(Mode p_mode);
	Mode get_mode() const;
	void set_direction(const Vector3 &p_direction);
	Vector3 get_direction() const;
	void set_spread_degrees(double p_spread_degrees);
	double get_spread_degrees() const;
	void set_speed_min(double p_speed_min);
	double get_speed_min() const;
	void set_speed_max(double p_speed_max);
	double get_speed_max() const;

	virtual String get_block_name() const override;
	virtual uint32_t get_supported_stages() const override;
	virtual void generate(VFXCodeBuilder &p_builder, Stage p_stage) const override;
};

// A random lifetime in [min, max] seconds. It can only shorten the life of a particle: the
// result never exceeds the emitter's lifetime, which is when the engine recycles it.
class VFXBlockLifetime : public VFXBlock {
	GDCLASS(VFXBlockLifetime, VFXBlock);

	double min = 1.0;
	double max = 1.0;

protected:
	static void _bind_methods();

public:
	void set_min(double p_min);
	double get_min() const;
	void set_max(double p_max);
	double get_max() const;

	virtual String get_block_name() const override;
	virtual uint32_t get_supported_stages() const override;
	virtual void generate(VFXCodeBuilder &p_builder, Stage p_stage) const override;
};

// A random size in [min, max] (a scale factor of the particle).
class VFXBlockSize : public VFXBlock {
	GDCLASS(VFXBlockSize, VFXBlock);

	double min = 1.0;
	double max = 1.0;

protected:
	static void _bind_methods();

public:
	void set_min(double p_min);
	double get_min() const;
	void set_max(double p_max);
	double get_max() const;

	virtual String get_block_name() const override;
	virtual uint32_t get_supported_stages() const override;
	virtual void generate(VFXCodeBuilder &p_builder, Stage p_stage) const override;
};

// The particle colour: `color`, or a random sample of `gradient` when one is set. The block
// owns a GradientTexture1D wrapping the gradient, which keeps itself up to date; the block
// emits `changed` whenever the gradient does, so the system recompiles.
class VFXBlockColor : public VFXBlock {
	GDCLASS(VFXBlockColor, VFXBlock);

	Color color = Color(1, 1, 1);
	Ref<Gradient> gradient;
	Ref<GradientTexture1D> gradient_texture;

	void _gradient_changed();

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	void set_color(const Color &p_color);
	Color get_color() const;
	void set_gradient(const Ref<Gradient> &p_gradient);
	Ref<Gradient> get_gradient() const;
	// The texture the generated shader samples; its gradient is `get_gradient()`.
	Ref<GradientTexture1D> get_gradient_texture() const;

	virtual String get_block_name() const override;
	virtual uint32_t get_supported_stages() const override;
	virtual void generate(VFXCodeBuilder &p_builder, Stage p_stage) const override;

	VFXBlockColor();
};

// A random start angle and angular velocity, both given in degrees (per second for the
// velocity). It declares the FLOAT attribute `angular_velocity` (radians per second), which an
// Update block integrates into `angle`.
class VFXBlockRotation : public VFXBlock {
	GDCLASS(VFXBlockRotation, VFXBlock);

	double angle_min_degrees = 0.0;
	double angle_max_degrees = 0.0;
	double angular_velocity_min_degrees = 0.0;
	double angular_velocity_max_degrees = 0.0;

protected:
	static void _bind_methods();

public:
	void set_angle_min_degrees(double p_angle_min_degrees);
	double get_angle_min_degrees() const;
	void set_angle_max_degrees(double p_angle_max_degrees);
	double get_angle_max_degrees() const;
	void set_angular_velocity_min_degrees(double p_angular_velocity_min_degrees);
	double get_angular_velocity_min_degrees() const;
	void set_angular_velocity_max_degrees(double p_angular_velocity_max_degrees);
	double get_angular_velocity_max_degrees() const;

	virtual String get_block_name() const override;
	virtual uint32_t get_supported_stages() const override;
	virtual void generate(VFXCodeBuilder &p_builder, Stage p_stage) const override;
};

VARIANT_ENUM_CAST(VFXBlockPositionShape::Shape);
VARIANT_ENUM_CAST(VFXBlockVelocity::Mode);

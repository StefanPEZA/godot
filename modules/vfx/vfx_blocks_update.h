/**************************************************************************/
/*  vfx_blocks_update.h                                                   */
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

#include "scene/resources/curve.h"
#include "scene/resources/curve_texture.h"
#include "scene/resources/gradient.h"
#include "scene/resources/gradient_texture.h"

// The Update blocks run in process(), every frame, in the order of the emitter's list, before
// the compiler's ageing, death and scale code. Every numeric property can be bound to a system
// parameter. Forces and drags use DELTA, so they do not depend on the frame rate.
//
// Blocks that need a value from the moment of spawn (the over-life blocks) multiply an
// attribute (`base_color`, `base_size`) that the compiler fills at the end of start().

// Accelerates the particle: `velocity += force * DELTA`. `force` is in m/s^2 and is in the
// particle's space: the world for global coordinates, the node's local space for local ones.
class VFXBlockForce : public VFXBlock {
	GDCLASS(VFXBlockForce, VFXBlock);

	Vector3 force = Vector3(0, -9.8, 0);

protected:
	static void _bind_methods();

public:
	void set_force(const Vector3 &p_force);
	Vector3 get_force() const;

	virtual String get_block_name() const override;
	virtual uint32_t get_supported_stages() const override;
	virtual void generate(VFXCodeBuilder &p_builder, Stage p_stage) const override;
};

// Linear drag: the velocity decays as `exp(-coefficient * DELTA)` per frame, so a second of
// drag is the same at any frame rate. A negative coefficient counts as 0.
class VFXBlockDrag : public VFXBlock {
	GDCLASS(VFXBlockDrag, VFXBlock);

	double coefficient = 1.0;

protected:
	static void _bind_methods();

public:
	void set_coefficient(double p_coefficient);
	double get_coefficient() const;

	virtual String get_block_name() const override;
	virtual uint32_t get_supported_stages() const override;
	virtual void generate(VFXCodeBuilder &p_builder, Stage p_stage) const override;
};

// Accelerates the particle by a smooth noise field (3 value-noise samples, one per axis) of
// the particle's position and of time: the noise is read at `position * frequency`, and the
// field drifts at `scroll_speed` (noise units per second). `strength` is an acceleration in
// m/s^2. A function of position and time, not of random(): the random numbers of process()
// repeat every frame.
class VFXBlockTurbulence : public VFXBlock {
	GDCLASS(VFXBlockTurbulence, VFXBlock);

	double strength = 1.0;
	double frequency = 1.0;
	double scroll_speed = 0.5;

protected:
	static void _bind_methods();

public:
	void set_strength(double p_strength);
	double get_strength() const;
	void set_frequency(double p_frequency);
	double get_frequency() const;
	void set_scroll_speed(double p_scroll_speed);
	double get_scroll_speed() const;

	virtual String get_block_name() const override;
	virtual uint32_t get_supported_stages() const override;
	virtual void generate(VFXCodeBuilder &p_builder, Stage p_stage) const override;
};

// Accelerates the particle towards `target` (a point in emitter space) at `strength` m/s^2,
// easing to zero in the last 0.0001 units. Particles closer than `kill_radius` (when above 0)
// are deactivated; that is not a natural death, so no on-death event fires for them (the
// compiler's death branch only takes particles that are still ACTIVE).
class VFXBlockAttract : public VFXBlock {
	GDCLASS(VFXBlockAttract, VFXBlock);

	Vector3 target;
	double strength = 1.0;
	double kill_radius = 0.0;

protected:
	static void _bind_methods();

public:
	void set_target(const Vector3 &p_target);
	Vector3 get_target() const;
	void set_strength(double p_strength);
	double get_strength() const;
	void set_kill_radius(double p_kill_radius);
	double get_kill_radius() const;

	virtual String get_block_name() const override;
	virtual uint32_t get_supported_stages() const override;
	virtual void generate(VFXCodeBuilder &p_builder, Stage p_stage) const override;
};

// Multiplies the colour captured at spawn by a gradient sampled at the particle's age. The
// gradient is converted from sRGB to linear like the Color block does. Without a gradient (and
// without a bound one) the block does nothing. The block owns a GradientTexture1D wrapping the
// gradient, which keeps itself up to date, and emits `changed` whenever the gradient does.
class VFXBlockColorOverLife : public VFXBlock {
	GDCLASS(VFXBlockColorOverLife, VFXBlock);

	Ref<Gradient> gradient;
	Ref<GradientTexture1D> gradient_texture;

	void _gradient_changed();

protected:
	static void _bind_methods();

public:
	void set_gradient(const Ref<Gradient> &p_gradient);
	Ref<Gradient> get_gradient() const;
	// The texture the generated shader samples; its gradient is `get_gradient()`.
	Ref<GradientTexture1D> get_gradient_texture() const;

	virtual String get_block_name() const override;
	virtual uint32_t get_supported_stages() const override;
	virtual void generate(VFXCodeBuilder &p_builder, Stage p_stage) const override;

	VFXBlockColorOverLife();
};

// Multiplies the size captured at spawn by a curve sampled at the particle's age. Without a
// curve (and without a bound one) the block does nothing. Like the colour block it owns the
// texture of its curve.
class VFXBlockSizeOverLife : public VFXBlock {
	GDCLASS(VFXBlockSizeOverLife, VFXBlock);

	Ref<Curve> curve;
	Ref<CurveTexture> curve_texture;

	void _curve_changed();

protected:
	static void _bind_methods();

public:
	void set_curve(const Ref<Curve> &p_curve);
	Ref<Curve> get_curve() const;
	// The texture the generated shader samples; its curve is `get_curve()`.
	Ref<CurveTexture> get_curve_texture() const;

	virtual String get_block_name() const override;
	virtual uint32_t get_supported_stages() const override;
	virtual void generate(VFXCodeBuilder &p_builder, Stage p_stage) const override;

	VFXBlockSizeOverLife();
};

// Integrates the FLOAT attribute `angular_velocity` (radians per second, set by the Rotation
// Initialize block or a Set Attribute block) into `angle`.
class VFXBlockAngularVelocity : public VFXBlock {
	GDCLASS(VFXBlockAngularVelocity, VFXBlock);

protected:
	static void _bind_methods();

public:
	virtual String get_block_name() const override;
	virtual uint32_t get_supported_stages() const override;
	virtual void generate(VFXCodeBuilder &p_builder, Stage p_stage) const override;
};

// Turns the particle so that its +Y axis points along its velocity (like the engine's
// "align Y to velocity"), keeping the roll of the previous frame. A particle at rest keeps its
// orientation. Applies to the particle's basis, so it shows on Mesh outputs; a billboard has no
// use for it.
class VFXBlockOrientAlongVelocity : public VFXBlock {
	GDCLASS(VFXBlockOrientAlongVelocity, VFXBlock);

protected:
	static void _bind_methods();

public:
	virtual String get_block_name() const override;
	virtual uint32_t get_supported_stages() const override;
	virtual void generate(VFXCodeBuilder &p_builder, Stage p_stage) const override;
};

// Responds to the collisions the engine detects against GPUParticlesCollision3D nodes (the
// shader sees COLLIDED, COLLISION_NORMAL and COLLISION_DEPTH).
// Bounce: pushes the particle out and reflects the velocity, scaled by `bounce`; an impact too
// slow to bounce slides instead. Slide: removes the normal component. Both lose `friction`
// of the tangential velocity per hit. Kill: deactivates the particle; an on-collision event
// of the emitter still fires, because the compiler writes it after the update blocks and
// independently of ACTIVE, while an on-death event does not (the death branch requires ACTIVE).
class VFXBlockCollide : public VFXBlock {
	GDCLASS(VFXBlockCollide, VFXBlock);

public:
	enum Response {
		RESPONSE_BOUNCE,
		RESPONSE_SLIDE,
		RESPONSE_KILL,
	};

private:
	Response response = RESPONSE_BOUNCE;
	double bounce = 0.5;
	double friction = 0.1;

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	void set_response(Response p_response);
	Response get_response() const;
	void set_bounce(double p_bounce);
	double get_bounce() const;
	void set_friction(double p_friction);
	double get_friction() const;

	virtual String get_block_name() const override;
	virtual uint32_t get_supported_stages() const override;
	virtual void generate(VFXCodeBuilder &p_builder, Stage p_stage) const override;
};

// Writes `value` to the custom (or fixed) attribute `attribute_name` in start() or process().
// `type` decides how the attribute is declared; `value` is a Variant of the matching type
// (float, Vector2, Vector3 or Vector4) and can be bound to a parameter like any property.
// The block keeps all four components whatever `type` is, and `value` shows the first ones: a
// change of `type` and back (an undo) gives the value back unchanged. The names `base_color` and
// `base_size` belong to the over-life blocks, `was_colliding` to the compiler.
class VFXBlockSetAttribute : public VFXBlock {
	GDCLASS(VFXBlockSetAttribute, VFXBlock);

public:
	enum Type {
		TYPE_FLOAT,
		TYPE_VECTOR2,
		TYPE_VECTOR3,
		TYPE_VECTOR4,
	};

private:
	StringName attribute_name;
	Type type = TYPE_FLOAT;
	// Doubles, so a float value keeps its precision.
	double components[4] = {};

	static Variant::Type _variant_type(Type p_type);
	static int _component_count(Type p_type);
	// The components of a number or vector; the missing ones are 0.
	static void _components_of(const Variant &p_value, double r_components[4]);

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	void set_attribute_name(const StringName &p_attribute_name);
	StringName get_attribute_name() const;
	void set_type(Type p_type);
	Type get_type() const;
	void set_value(const Variant &p_value);
	Variant get_value() const;

	virtual String get_block_name() const override;
	virtual uint32_t get_supported_stages() const override;
	virtual void generate(VFXCodeBuilder &p_builder, Stage p_stage) const override;
};

// GLSL inserted verbatim inside the block's own `{ }` scope, in start() or process(), with the
// built-ins of the stage and the generated shader's names. Nothing is checked up front: when
// the generated shader does not compile and the error is in this code, the emitter reports
// "Custom Code: <error> (line <n> of the block)." and keeps its last good shader.
class VFXBlockCustomCode : public VFXBlock {
	GDCLASS(VFXBlockCustomCode, VFXBlock);

	String code;

protected:
	static void _bind_methods();

public:
	void set_code(const String &p_code);
	String get_code() const;

	virtual String get_block_name() const override;
	virtual uint32_t get_supported_stages() const override;
	virtual void generate(VFXCodeBuilder &p_builder, Stage p_stage) const override;
};

VARIANT_ENUM_CAST(VFXBlockCollide::Response);
VARIANT_ENUM_CAST(VFXBlockSetAttribute::Type);

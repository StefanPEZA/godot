/**************************************************************************/
/*  vfx_block_utils.h                                                     */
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

#include "core/string/ustring.h"
#include "scene/resources/gradient_texture.h"

class VFXBlock;
class VFXCodeBuilder;

// Small helpers shared by the built-in blocks and the compiler. Internal: not registered with
// ClassDB and not bound to scripts.
namespace VFXBlockUtils {

// A GLSL float literal that always has a decimal point ("2.0", "2.5").
String float_literal(double p_value);

// Declares a local of the GLSL type, assigns the expression to it and returns its name.
// Locals keep every random number and every shared value evaluated exactly once, in a fixed
// order (the order of evaluation inside one GLSL expression is not specified).
String declare(VFXCodeBuilder &p_builder, const char *p_type, const char *p_hint, const String &p_expression);

// A new local float holding a random number.
String random_float(VFXCodeBuilder &p_builder);

// An emitter-space direction as the particle sees it. EMISSION_TRANSFORM is the identity under
// local_coords, so no branch is needed.
String to_emission_space(const String &p_vector);
// The same for a point (the emitter's translation applies).
String point_to_emission_space(const String &p_point);

String random_between(const String &p_min, const String &p_max, const String &p_random);

// A direction uniform on the unit sphere, from two numbers in [0, 1): one gives the height (z
// uniform in [-1, 1]), the other the angle around the vertical axis. A number that is not given
// is drawn here, right before its use. Declares the locals it needs and returns the direction
// as an expression.
String unit_vector(VFXCodeBuilder &p_builder, const String &p_u_height = String(), const String &p_u_angle = String());

// Samples a gradient sampler at the coordinate (an expression) into a new local vec4 and
// converts the colour from sRGB to linear, like a constant colour is. Returns the local. The
// module's gradient textures keep HDR colours (make_gradient_texture()).
String sample_gradient(VFXCodeBuilder &p_builder, const String &p_sampler, const String &p_coordinate);

// A new GradientTexture1D for the module's gradients: it keeps colours above 1 (HDR), which an
// 8-bit texture would clamp.
Ref<GradientTexture1D> make_gradient_texture();

// For _validate_property(): keeps a property that the block's current shape or mode does not
// read out of the Inspector, unless it is bound (its binding is shown with it and can be removed
// there). The property stays saved. Never pass `false` for a property the generated code reads.
void hide_unless_bound(const VFXBlock *p_block, PropertyInfo &p_property, bool p_used);

} // namespace VFXBlockUtils

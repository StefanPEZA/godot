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

// Samples a gradient sampler at the coordinate (an expression) into a new local vec4 and
// converts the colour from sRGB to linear, like a constant colour is. Returns the local.
String sample_gradient(VFXCodeBuilder &p_builder, const String &p_sampler, const String &p_coordinate);

} // namespace VFXBlockUtils

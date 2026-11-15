/**************************************************************************/
/*  vfx_preview.h                                                         */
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

#include "scene/gui/subviewport_container.h"

class Camera3D;
class SubViewport;
class VFXInstance3D;

// The dock's own 3D view of a system that is open as a resource: a VFXInstance3D in a
// world of its own (nothing leaks into the edited scene), with a camera that orbits the origin
// like a turntable when dragged with the mouse (yaw about the world's up axis, pitch above or
// below the effect, never a roll) and zooms with the wheel.
class VFXPreview : public SubViewportContainer {
	GDCLASS(VFXPreview, SubViewportContainer);

	SubViewport *viewport = nullptr;
	Camera3D *camera = nullptr;
	VFXInstance3D *instance = nullptr;
	// Around the world's Y axis, and above the horizon (positive looks down on the effect).
	float yaw = 0.0;
	float pitch = 0.0;
	float distance = 8.0;

	void _update_camera();

protected:
	static void _bind_methods();

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;

	// What a mouse drag by `p_relative` pixels does: right turns the effect to the right, down
	// raises the camera. Bound for scripted checks.
	void orbit(const Vector2 &p_relative);

	VFXInstance3D *get_instance() const;
	SubViewport *get_sub_viewport() const;
	Camera3D *get_camera() const;

	VFXPreview();
};

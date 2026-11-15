/**************************************************************************/
/*  vfx_preview.cpp                                                       */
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

#include "vfx_preview.h"

#include "../vfx_instance_3d.h"

#include "core/input/input_event.h"
#include "core/object/class_db.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/main/viewport.h"
#include "scene/resources/3d/world_3d.h"
#include "scene/resources/environment.h"

// VFXPreview

void VFXPreview::_update_camera() {
	// A turntable: the camera sits on a sphere around the effect (the origin) and looks at it with
	// the world's up as its up, so its horizon never rolls. The pitch stays short of the poles,
	// where looking straight down the up axis would leave the view's roll undefined.
	const Vector3 target;
	const Vector3 position = target + Vector3(Math::cos(pitch) * Math::sin(yaw), Math::sin(pitch), Math::cos(pitch) * Math::cos(yaw)) * distance;
	camera->set_transform(Transform3D(Basis::looking_at(target - position, Vector3(0, 1, 0)), position));
}

void VFXPreview::orbit(const Vector2 &p_relative) {
	constexpr float PITCH_LIMIT = Math::PI * 0.5 - 0.05;
	yaw -= p_relative.x * 0.01;
	pitch = CLAMP(pitch + p_relative.y * 0.01, -PITCH_LIMIT, PITCH_LIMIT);
	_update_camera();
}

void VFXPreview::gui_input(const Ref<InputEvent> &p_event) {
	ERR_FAIL_COND(p_event.is_null());
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid() && (motion->get_button_mask().has_flag(MouseButtonMask::LEFT) || motion->get_button_mask().has_flag(MouseButtonMask::RIGHT))) {
		orbit(motion->get_relative());
		accept_event();
		return;
	}
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->is_pressed()) {
		if (button->get_button_index() == MouseButton::WHEEL_UP) {
			distance = MAX(distance / 1.1, 0.5);
		} else if (button->get_button_index() == MouseButton::WHEEL_DOWN) {
			distance = MIN(distance * 1.1, 200.0);
		} else {
			return;
		}
		_update_camera();
		accept_event();
	}
}

VFXInstance3D *VFXPreview::get_instance() const {
	return instance;
}

SubViewport *VFXPreview::get_sub_viewport() const {
	return viewport;
}

Camera3D *VFXPreview::get_camera() const {
	return camera;
}

void VFXPreview::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_instance"), &VFXPreview::get_instance);
	ClassDB::bind_method(D_METHOD("get_camera"), &VFXPreview::get_camera);
	ClassDB::bind_method(D_METHOD("orbit", "relative"), &VFXPreview::orbit);
}

VFXPreview::VFXPreview() {
	set_stretch(true);
	// The dock gives it two fifths of the room beside the parameters; it can be made this narrow.
	set_custom_minimum_size(Size2(160, 0) * EDSCALE);
	set_tooltip_text(TTRC("Drag to orbit, scroll to zoom."));

	viewport = memnew(SubViewport);
	// A world of its own: nothing here shows in (or is saved with) the edited scene.
	Ref<World3D> world;
	world.instantiate();
	viewport->set_world_3d(world);
	viewport->set_disable_input(true);
	add_child(viewport);

	Ref<Environment> environment;
	environment.instantiate();
	environment->set_background(Environment::BG_COLOR);
	environment->set_bg_color(Color(0.1, 0.1, 0.12));
	environment->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
	environment->set_ambient_light_color(Color(0.5, 0.5, 0.5));

	camera = memnew(Camera3D);
	camera->set_perspective(50, 0.05, 500);
	camera->set_environment(environment);
	viewport->add_child(camera);

	DirectionalLight3D *light = memnew(DirectionalLight3D);
	light->set_transform(Transform3D().looking_at(Vector3(-1, -2, -1), Vector3(0, 1, 0)));
	viewport->add_child(light);

	instance = memnew(VFXInstance3D);
	viewport->add_child(instance);

	// Slightly above the effect, looking down on it.
	pitch = Math::deg_to_rad(20.0);
	yaw = Math::deg_to_rad(30.0);
	_update_camera();
}

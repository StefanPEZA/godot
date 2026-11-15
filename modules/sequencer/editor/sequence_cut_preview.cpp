/**************************************************************************/
/*  sequence_cut_preview.cpp                                              */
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

#include "sequence_cut_preview.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"
#include "editor/themes/editor_scale.h"
#include "scene/2d/camera_2d.h"
#include "scene/main/viewport.h"
#include "scene/resources/world_2d.h"

#ifndef _3D_DISABLED
#include "scene/3d/camera_3d.h"
#include "scene/resources/3d/world_3d.h"
#endif // _3D_DISABLED

// Widest the panel gets (it is as tall as the dock content).
static constexpr float MAX_PREVIEW_WIDTH = 480.0f;
#ifndef _3D_DISABLED
// Render layers 1-20 are the project's; the editor draws its gizmos and grid above them.
static constexpr uint32_t USER_RENDER_LAYERS = (1u << 20) - 1;
#endif // _3D_DISABLED

Size2 SequenceCutPreview::_get_screen_size() const {
	const real_t project_width = MAX(real_t(1), GLOBAL_GET_CACHED(real_t, "display/window/size/viewport_width"));
	const real_t project_height = MAX(real_t(1), GLOBAL_GET_CACHED(real_t, "display/window/size/viewport_height"));
	const Size2 panel_size = get_size();
	if (panel_size.width < 1 || panel_size.height < 1) {
		return Size2(project_width, project_height);
	}
	return Size2(Math::round(project_height * panel_size.width / panel_size.height), project_height);
}

void SequenceCutPreview::_update_size() {
	// As wide as the project's aspect needs at the panel's height, up to a cap.
	const real_t project_width = MAX(real_t(1), GLOBAL_GET_CACHED(real_t, "display/window/size/viewport_width"));
	const real_t project_height = MAX(real_t(1), GLOBAL_GET_CACHED(real_t, "display/window/size/viewport_height"));
	const float width = Math::round(MIN(get_size().height * project_width / project_height, MAX_PREVIEW_WIDTH * EDSCALE));
	if (get_custom_minimum_size().width != width) {
		set_custom_minimum_size(Size2(width, 0));
	}
	const Size2i screen_size = _get_screen_size();
	if (viewport->get_size_2d_override() != screen_size) {
		viewport->set_size_2d_override(screen_size);
	}
}

void SequenceCutPreview::_sync_worlds(const Viewport *p_source) {
	const Ref<World2D> world_2d = p_source->find_world_2d();
	if (world_2d.is_valid() && viewport->get_world_2d() != world_2d) {
		viewport->set_world_2d(world_2d);
	}
#ifndef _3D_DISABLED
	const Ref<World3D> world_3d = p_source->find_world_3d();
	if (viewport->get_world_3d() != world_3d) {
		viewport->set_world_3d(world_3d);
	}
#endif // _3D_DISABLED
}

void SequenceCutPreview::_copy_camera_2d(const Camera2D *p_camera) {
	// Camera2D::get_camera_transform() as it computes the view of a camera in the edited scene,
	// where drag margins and smoothing are off (it is protected and updates the camera's state,
	// so it is reproduced here).
	const Size2 screen_size = _get_screen_size();
	const Vector2 zoom_scale = Vector2(1, 1) / p_camera->get_zoom();
	const bool drag_center = p_camera->get_anchor_mode() == Camera2D::ANCHOR_MODE_DRAG_CENTER;

	Point2 camera_pos = p_camera->get_global_position();
	if (drag_center) {
		const real_t h_offset = p_camera->get_drag_horizontal_offset();
		camera_pos.x += screen_size.x * 0.5 * p_camera->get_drag_margin(h_offset < 0 ? SIDE_RIGHT : SIDE_LEFT) * h_offset;
		const real_t v_offset = p_camera->get_drag_vertical_offset();
		camera_pos.y += screen_size.y * 0.5 * p_camera->get_drag_margin(v_offset < 0 ? SIDE_BOTTOM : SIDE_TOP) * v_offset;
	}

	Point2 screen_offset = drag_center ? screen_size * 0.5 * zoom_scale : Point2();
	real_t angle = 0;
	if (!p_camera->is_ignoring_rotation()) {
		angle = p_camera->get_global_rotation();
		screen_offset = screen_offset.rotated(angle);
	}

	Rect2 screen_rect(-screen_offset + camera_pos, screen_size * zoom_scale);
	if (p_camera->is_limit_enabled()) {
		const real_t left = p_camera->get_limit(SIDE_LEFT);
		const real_t top = p_camera->get_limit(SIDE_TOP);
		const real_t right = p_camera->get_limit(SIDE_RIGHT);
		const real_t bottom = p_camera->get_limit(SIDE_BOTTOM);
		const Point2 bottom_right = screen_rect.position + 2.0 * (camera_pos - screen_rect.position);
		const real_t width = bottom_right.x - screen_rect.position.x;
		const real_t height = bottom_right.y - screen_rect.position.y;
		if (left > right - width) {
			screen_rect.position.x = (left + right - width) / 2;
		} else if (screen_rect.position.x < left) {
			screen_rect.position.x = left;
		} else if (bottom_right.x > right) {
			screen_rect.position.x = right - width;
		}
		if (top > bottom - height) {
			screen_rect.position.y = (top + bottom - height) / 2;
		} else if (screen_rect.position.y < top) {
			screen_rect.position.y = top;
		} else if (bottom_right.y > bottom) {
			screen_rect.position.y = bottom - height;
		}
	}
	screen_rect.position += p_camera->get_offset();

	Transform2D xform;
	xform.scale_basis(zoom_scale);
	if (!p_camera->is_ignoring_rotation()) {
		xform.set_rotation(angle);
	}
	xform.set_origin(screen_rect.position);
	const Transform2D canvas_transform = xform.affine_inverse();
	if (viewport->get_canvas_transform() != canvas_transform) {
		viewport->set_canvas_transform(canvas_transform);
	}
}

#ifndef _3D_DISABLED
void SequenceCutPreview::_copy_camera_3d(const Camera3D *p_camera) {
	// Only what changed is set: most setters notify the rendering server unconditionally.
	Camera3D *camera = camera_3d;
	const Transform3D transform = p_camera->get_global_transform();
	if (camera->get_transform() != transform) {
		camera->set_transform(transform); // A direct child of the SubViewport: local is global.
	}
	if (camera->get_h_offset() != p_camera->get_h_offset()) {
		camera->set_h_offset(p_camera->get_h_offset());
	}
	if (camera->get_v_offset() != p_camera->get_v_offset()) {
		camera->set_v_offset(p_camera->get_v_offset());
	}
	if (camera->get_keep_aspect_mode() != p_camera->get_keep_aspect_mode()) {
		camera->set_keep_aspect_mode(p_camera->get_keep_aspect_mode());
	}
	// These return early when nothing changed.
	switch (p_camera->get_projection()) {
		case Camera3D::PROJECTION_PERSPECTIVE: {
			camera->set_perspective(p_camera->get_fov(), p_camera->get_near(), p_camera->get_far());
		} break;
		case Camera3D::PROJECTION_ORTHOGONAL: {
			camera->set_orthogonal(p_camera->get_size(), p_camera->get_near(), p_camera->get_far());
		} break;
		case Camera3D::PROJECTION_FRUSTUM: {
			camera->set_frustum(p_camera->get_size(), p_camera->get_frustum_offset(), p_camera->get_near(), p_camera->get_far());
		} break;
	}
	const uint32_t cull_mask = p_camera->get_cull_mask() & USER_RENDER_LAYERS;
	if (camera->get_cull_mask() != cull_mask) {
		camera->set_cull_mask(cull_mask);
	}
	if (camera->get_environment() != p_camera->get_environment()) {
		camera->set_environment(p_camera->get_environment());
	}
	if (camera->get_attributes() != p_camera->get_attributes()) {
		camera->set_attributes(p_camera->get_attributes());
	}
	if (camera->get_compositor() != p_camera->get_compositor()) {
		camera->set_compositor(p_camera->get_compositor());
	}
}
#endif // _3D_DISABLED

void SequenceCutPreview::update_preview(Node *p_camera) {
	Camera2D *camera_2d_source = Object::cast_to<Camera2D>(p_camera);
#ifndef _3D_DISABLED
	Camera3D *camera_3d_source = Object::cast_to<Camera3D>(p_camera);
#else
	const Node *camera_3d_source = nullptr;
#endif // _3D_DISABLED
	if (!p_camera || !p_camera->is_inside_tree() || (!camera_2d_source && !camera_3d_source)) {
		source_camera = ObjectID();
		set_visible(false);
		return;
	}
	source_camera = p_camera->get_instance_id();
	set_visible(true);
	if (!is_visible_in_tree()) {
		return; // The dock is hidden: nothing is rendered, so nothing to copy.
	}

	_update_size();
	_sync_worlds(p_camera->get_viewport());
#ifndef _3D_DISABLED
	// A 2D cut shows the canvas only, so the 3D world is not rendered for nothing.
	const bool disable_3d = camera_3d_source == nullptr;
	if (viewport->is_3d_disabled() != disable_3d) {
		viewport->set_disable_3d(disable_3d);
	}
	if (camera_3d_source) {
		_copy_camera_3d(camera_3d_source);
		// The game's canvas has no Camera2D transform under a 3D cut.
		if (viewport->get_canvas_transform() != Transform2D()) {
			viewport->set_canvas_transform(Transform2D());
		}
		return;
	}
#endif // _3D_DISABLED
	_copy_camera_2d(camera_2d_source);
}

Node *SequenceCutPreview::get_source_camera() const {
	return ObjectDB::get_instance<Node>(source_camera);
}

SubViewport *SequenceCutPreview::get_preview_viewport() const {
	return viewport;
}

#ifndef _3D_DISABLED
Camera3D *SequenceCutPreview::get_preview_camera_3d() const {
	return camera_3d;
}
#endif // _3D_DISABLED

void SequenceCutPreview::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_RESIZED: {
			_update_size();
		} break;
	}
}

void SequenceCutPreview::_bind_methods() {
	ClassDB::bind_method(D_METHOD("update_preview", "camera"), &SequenceCutPreview::update_preview);
	ClassDB::bind_method(D_METHOD("get_source_camera"), &SequenceCutPreview::get_source_camera);
	ClassDB::bind_method(D_METHOD("get_preview_viewport"), &SequenceCutPreview::get_preview_viewport);
#ifndef _3D_DISABLED
	ClassDB::bind_method(D_METHOD("get_preview_camera_3d"), &SequenceCutPreview::get_preview_camera_3d);
#endif // _3D_DISABLED
}

SequenceCutPreview::SequenceCutPreview() {
	set_stretch(true);
	set_visible(false);

	viewport = memnew(SubViewport);
	viewport->set_disable_input(true);
	viewport->set_size_2d_override_stretch(true);
	add_child(viewport);

#ifndef _3D_DISABLED
	// The only camera in the SubViewport, so it is current there.
	camera_3d = memnew(Camera3D);
	camera_3d->set_physics_interpolation_mode(PHYSICS_INTERPOLATION_MODE_OFF);
	viewport->add_child(camera_3d);
#endif // _3D_DISABLED
}

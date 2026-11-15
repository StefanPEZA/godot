/**************************************************************************/
/*  sequence_cut_preview.h                                                */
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

class Camera2D;
class Camera3D;
class SubViewport;
class Viewport;

// The dock's cut preview: a SubViewport that shares the worlds of the active cut camera's
// viewport (the edited scene root's viewport) and renders them through an internal camera
// that copies that camera's view. Needs no change to the 3D editor viewports.
//
// A Camera3D cut is copied into an internal Camera3D (transform, projection, fov/size/frustum
// offset, near, far, keep aspect, h/v offset, cull mask, environment, attributes, compositor).
// A Camera2D cut sets the SubViewport's canvas transform to the view the camera would give
// the game (screen size from the project settings, as Camera2D itself does in the editor).
// The SubViewport renders only while the panel is visible (SubViewportContainer turns its
// updates off otherwise), and the copy is made only then.
class SequenceCutPreview : public SubViewportContainer {
	GDCLASS(SequenceCutPreview, SubViewportContainer);

	SubViewport *viewport = nullptr;
#ifndef _3D_DISABLED
	Camera3D *camera_3d = nullptr;
#endif // _3D_DISABLED
	ObjectID source_camera;

	// The game's screen size for the panel's aspect: the project's viewport height, and a width
	// that fills the panel (as a window with the "expand" aspect would).
	Size2 _get_screen_size() const;
	void _update_size();
	void _sync_worlds(const Viewport *p_source);
	void _copy_camera_2d(const Camera2D *p_camera);
#ifndef _3D_DISABLED
	void _copy_camera_3d(const Camera3D *p_camera);
#endif // _3D_DISABLED

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// Follows `p_camera` (a Camera2D or Camera3D inside the tree) and copies its view now; call
	// it every frame while the preview should follow the camera. Anything else (null included)
	// hides the panel.
	void update_preview(Node *p_camera);
	Node *get_source_camera() const;
	SubViewport *get_preview_viewport() const;
#ifndef _3D_DISABLED
	Camera3D *get_preview_camera_3d() const;
#endif // _3D_DISABLED

	SequenceCutPreview();
};

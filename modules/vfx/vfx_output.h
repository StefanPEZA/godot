/**************************************************************************/
/*  vfx_output.h                                                          */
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

#include "core/io/resource.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"
#include "scene/resources/texture.h"

class VFXCodeBuilder;

// How an emitter's particles are drawn. Abstract: the concrete outputs (billboard, mesh,
// ribbon) subclass it. Emits `changed` when an output property changes, so the owning emitter
// and system can forward it. The mesh and the material it returns are cached: a property edit
// updates them in place, so the draw pass of a running instance keeps working.
class VFXOutput : public Resource {
	GDCLASS(VFXOutput, Resource);

protected:
	static void _bind_methods();

public:
	// Epilogue code appended to the particle shader (for example the flipbook phase). Nothing
	// by default.
	virtual void generate(VFXCodeBuilder &p_builder) const {}

	// What the particles are drawn with (draw pass 1 of the GPUParticles3D).
	virtual Ref<Mesh> get_draw_mesh() const = 0;
	virtual Ref<Material> get_draw_material() const = 0;
	// Whether the particles are drawn as trails (GPUParticles3D `trail_enabled`), and how long.
	virtual bool uses_trails() const { return false; }
	virtual double get_trail_lifetime() const { return 0.0; }
};

// A camera-facing quad with an optional flipbook. Builds and owns its mesh and its
// StandardMaterial3D. The particle colour is linear and multiplies the albedo; the flipbook
// phase comes from the `anim` attribute.
class VFXOutputBillboard : public VFXOutput {
	GDCLASS(VFXOutputBillboard, VFXOutput);

	Ref<Texture2D> texture;
	int h_frames = 1;
	int v_frames = 1;
	double flipbook_fps = 0.0;
	bool flipbook_loop = false;
	BaseMaterial3D::BlendMode blend_mode = BaseMaterial3D::BLEND_MODE_MIX;
	bool unshaded = true;
	double soft_particle_distance = 0.0;
	double emission_multiplier = 1.0;

	Ref<QuadMesh> mesh;
	Ref<StandardMaterial3D> material;

	void _update_material();
	// A sheet of more than one frame. The flipbook settings are shown only for one.
	bool _is_flipbook() const;
	void _frames_changed(bool p_was_flipbook);

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	void set_texture(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_texture() const;
	void set_h_frames(int p_frames);
	int get_h_frames() const;
	void set_v_frames(int p_frames);
	int get_v_frames() const;
	// 0 stretches the flipbook over the particle's life.
	void set_flipbook_fps(double p_fps);
	double get_flipbook_fps() const;
	void set_flipbook_loop(bool p_loop);
	bool is_flipbook_loop() const;
	void set_blend_mode(BaseMaterial3D::BlendMode p_mode);
	BaseMaterial3D::BlendMode get_blend_mode() const;
	void set_unshaded(bool p_unshaded);
	bool is_unshaded() const;
	// 0 turns soft particles off.
	void set_soft_particle_distance(double p_distance);
	double get_soft_particle_distance() const;
	void set_emission_multiplier(double p_multiplier);
	double get_emission_multiplier() const;

	virtual void generate(VFXCodeBuilder &p_builder) const override;
	virtual Ref<Mesh> get_draw_mesh() const override;
	virtual Ref<Material> get_draw_material() const override;

	VFXOutputBillboard();
};

// Draws every particle as an instance of a mesh with a material of the user's.
class VFXOutputMesh : public VFXOutput {
	GDCLASS(VFXOutputMesh, VFXOutput);

	Ref<Mesh> mesh;
	Ref<Material> material;

protected:
	static void _bind_methods();

public:
	void set_mesh(const Ref<Mesh> &p_mesh);
	Ref<Mesh> get_mesh() const;
	void set_material(const Ref<Material> &p_material);
	Ref<Material> get_material() const;

	virtual Ref<Mesh> get_draw_mesh() const override;
	virtual Ref<Material> get_draw_material() const override;
};

// Draws every particle as a ribbon along its recent path (a RibbonTrailMesh with particle
// trails). The material needs particle trails enabled: a BaseMaterial3D gets the flag set when
// it is assigned. A ShaderMaterial has to do the trail transform in its own vertex() (see the
// particle-trail section of the BaseMaterial3D shader); this output cannot do it for it. With
// no material, a default unshaded one that shows the particle colour is used.
class VFXOutputRibbon : public VFXOutput {
	GDCLASS(VFXOutputRibbon, VFXOutput);

	double trail_lifetime = 0.5;
	int sections = 8;
	double width = 0.2;
	Ref<Material> material;

	Ref<RibbonTrailMesh> mesh;
	Ref<StandardMaterial3D> default_material;

protected:
	static void _bind_methods();

public:
	void set_trail_lifetime(double p_seconds);
	virtual double get_trail_lifetime() const override;
	void set_sections(int p_sections);
	int get_sections() const;
	void set_width(double p_width);
	double get_width() const;
	void set_material(const Ref<Material> &p_material);
	Ref<Material> get_material() const;

	virtual bool uses_trails() const override { return true; }
	virtual Ref<Mesh> get_draw_mesh() const override;
	virtual Ref<Material> get_draw_material() const override;

	VFXOutputRibbon();
};

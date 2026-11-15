/**************************************************************************/
/*  vfx_output.cpp                                                        */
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

#include "vfx_output.h"

#include "vfx_block_utils.h"
#include "vfx_compiler.h"

#include "core/object/class_db.h"

namespace {

// Replaces `r_value` with `p_new_value`; returns whether it actually changed.
template <typename T>
bool assign(T &r_value, const T &p_new_value) {
	if (r_value == p_new_value) {
		return false;
	}
	r_value = p_new_value;
	return true;
}

constexpr int MAX_FRAMES = 128; // BaseMaterial3D's limit of particles_anim_h_frames / v_frames.
constexpr int MIN_SECTIONS = 2; // RibbonTrailMesh's limits.
constexpr int MAX_SECTIONS = 128;
constexpr double MIN_TRAIL_LIFETIME = 0.01;
constexpr double MIN_WIDTH = 0.001;

} // namespace

void VFXOutput::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_draw_mesh"), &VFXOutput::get_draw_mesh);
	ClassDB::bind_method(D_METHOD("get_draw_material"), &VFXOutput::get_draw_material);
	ClassDB::bind_method(D_METHOD("uses_trails"), &VFXOutput::uses_trails);
	ClassDB::bind_method(D_METHOD("get_trail_lifetime"), &VFXOutput::get_trail_lifetime);
}

// VFXOutputBillboard

void VFXOutputBillboard::_update_material() {
	material->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, texture);
	material->set_particles_anim_h_frames(h_frames);
	material->set_particles_anim_v_frames(v_frames);
	material->set_particles_anim_loop(flipbook_loop);
	material->set_blend_mode(blend_mode);

	const float energy = float(emission_multiplier);
	if (unshaded) {
		material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
		// The albedo is a source_color uniform: the renderer converts it from sRGB, so store
		// the sRGB colour that is `energy` in linear (this inverts the renderer's conversion
		// above 1 too).
		material->set_albedo(Color(energy, energy, energy, 1.0).linear_to_srgb());
		material->set_feature(BaseMaterial3D::FEATURE_EMISSION, false);
	} else {
		material->set_shading_mode(BaseMaterial3D::SHADING_MODE_PER_PIXEL);
		material->set_albedo(Color(1.0, 1.0, 1.0, 1.0));
		material->set_feature(BaseMaterial3D::FEATURE_EMISSION, true);
		material->set_emission(Color(1.0, 1.0, 1.0, 1.0));
		material->set_emission_energy_multiplier(energy);
		material->set_texture(BaseMaterial3D::TEXTURE_EMISSION, texture);
	}

	material->set_proximity_fade_enabled(soft_particle_distance > 0.0);
	if (soft_particle_distance > 0.0) {
		material->set_proximity_fade_distance(float(soft_particle_distance));
	}
}

void VFXOutputBillboard::set_texture(const Ref<Texture2D> &p_texture) {
	if (assign(texture, p_texture)) {
		_update_material();
		emit_changed();
	}
}

Ref<Texture2D> VFXOutputBillboard::get_texture() const {
	return texture;
}

void VFXOutputBillboard::_frames_changed(bool p_was_flipbook) {
	_update_material();
	if (_is_flipbook() != p_was_flipbook) {
		// The flipbook settings are shown only for a sheet of several frames. Only then: a list
		// rebuild on every step would interrupt a drag of the frame count.
		notify_property_list_changed();
	}
	emit_changed();
}

bool VFXOutputBillboard::_is_flipbook() const {
	return h_frames * v_frames > 1;
}

void VFXOutputBillboard::_validate_property(PropertyInfo &p_property) const {
	// A single frame has no flipbook to play.
	if ((p_property.name == "flipbook_fps" || p_property.name == "flipbook_loop") && !_is_flipbook()) {
		p_property.usage &= ~PROPERTY_USAGE_EDITOR;
	}
}

void VFXOutputBillboard::set_h_frames(int p_frames) {
	const bool was_flipbook = _is_flipbook();
	if (assign(h_frames, CLAMP(p_frames, 1, MAX_FRAMES))) {
		_frames_changed(was_flipbook);
	}
}

int VFXOutputBillboard::get_h_frames() const {
	return h_frames;
}

void VFXOutputBillboard::set_v_frames(int p_frames) {
	const bool was_flipbook = _is_flipbook();
	if (assign(v_frames, CLAMP(p_frames, 1, MAX_FRAMES))) {
		_frames_changed(was_flipbook);
	}
}

int VFXOutputBillboard::get_v_frames() const {
	return v_frames;
}

void VFXOutputBillboard::set_flipbook_fps(double p_fps) {
	if (assign(flipbook_fps, MAX(p_fps, 0.0))) {
		emit_changed();
	}
}

double VFXOutputBillboard::get_flipbook_fps() const {
	return flipbook_fps;
}

void VFXOutputBillboard::set_flipbook_loop(bool p_loop) {
	if (assign(flipbook_loop, p_loop)) {
		_update_material();
		emit_changed();
	}
}

bool VFXOutputBillboard::is_flipbook_loop() const {
	return flipbook_loop;
}

void VFXOutputBillboard::set_blend_mode(BaseMaterial3D::BlendMode p_mode) {
	ERR_FAIL_INDEX(p_mode, BaseMaterial3D::BLEND_MODE_MAX);
	if (assign(blend_mode, p_mode)) {
		_update_material();
		emit_changed();
	}
}

BaseMaterial3D::BlendMode VFXOutputBillboard::get_blend_mode() const {
	return blend_mode;
}

void VFXOutputBillboard::set_unshaded(bool p_unshaded) {
	if (assign(unshaded, p_unshaded)) {
		_update_material();
		emit_changed();
	}
}

bool VFXOutputBillboard::is_unshaded() const {
	return unshaded;
}

void VFXOutputBillboard::set_soft_particle_distance(double p_distance) {
	if (assign(soft_particle_distance, MAX(p_distance, 0.0))) {
		_update_material();
		emit_changed();
	}
}

double VFXOutputBillboard::get_soft_particle_distance() const {
	return soft_particle_distance;
}

void VFXOutputBillboard::set_emission_multiplier(double p_multiplier) {
	if (assign(emission_multiplier, MAX(p_multiplier, 0.0))) {
		_update_material();
		emit_changed();
	}
}

double VFXOutputBillboard::get_emission_multiplier() const {
	return emission_multiplier;
}

void VFXOutputBillboard::generate(VFXCodeBuilder &p_builder) const {
	const String age = p_builder.attribute("age");
	const String anim = p_builder.attribute("anim");
	if (flipbook_fps <= 0.0) {
		// Stretched over the particle's life. The age reaches 1 on the death frame, which a looping
		// material would show as frame 0: the phase stays below 1, on the last frame.
		p_builder.line(anim + " = min(" + age + ", 0.99999);");
		return;
	}
	// Elapsed seconds times frames per second, as a fraction of the frames of the sheet. The
	// material takes floor(phase * frames): a looping sheet wraps, and without looping the
	// phase stops at 1, which is the last frame.
	const String lifetime = p_builder.attribute("lifetime");
	const String frames = VFXBlockUtils::float_literal(double(h_frames) * double(v_frames));
	const String phase = age + " * " + lifetime + " * " + VFXBlockUtils::float_literal(flipbook_fps) + " / " + frames;
	if (flipbook_loop) {
		p_builder.line(anim + " = fract(" + phase + ");");
	} else {
		p_builder.line(anim + " = min(" + phase + ", 1.0);");
	}
}

Ref<Mesh> VFXOutputBillboard::get_draw_mesh() const {
	return mesh;
}

Ref<Material> VFXOutputBillboard::get_draw_material() const {
	return material;
}

void VFXOutputBillboard::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_texture", "texture"), &VFXOutputBillboard::set_texture);
	ClassDB::bind_method(D_METHOD("get_texture"), &VFXOutputBillboard::get_texture);
	ClassDB::bind_method(D_METHOD("set_h_frames", "frames"), &VFXOutputBillboard::set_h_frames);
	ClassDB::bind_method(D_METHOD("get_h_frames"), &VFXOutputBillboard::get_h_frames);
	ClassDB::bind_method(D_METHOD("set_v_frames", "frames"), &VFXOutputBillboard::set_v_frames);
	ClassDB::bind_method(D_METHOD("get_v_frames"), &VFXOutputBillboard::get_v_frames);
	ClassDB::bind_method(D_METHOD("set_flipbook_fps", "fps"), &VFXOutputBillboard::set_flipbook_fps);
	ClassDB::bind_method(D_METHOD("get_flipbook_fps"), &VFXOutputBillboard::get_flipbook_fps);
	ClassDB::bind_method(D_METHOD("set_flipbook_loop", "loop"), &VFXOutputBillboard::set_flipbook_loop);
	ClassDB::bind_method(D_METHOD("is_flipbook_loop"), &VFXOutputBillboard::is_flipbook_loop);
	ClassDB::bind_method(D_METHOD("set_blend_mode", "mode"), &VFXOutputBillboard::set_blend_mode);
	ClassDB::bind_method(D_METHOD("get_blend_mode"), &VFXOutputBillboard::get_blend_mode);
	ClassDB::bind_method(D_METHOD("set_unshaded", "unshaded"), &VFXOutputBillboard::set_unshaded);
	ClassDB::bind_method(D_METHOD("is_unshaded"), &VFXOutputBillboard::is_unshaded);
	ClassDB::bind_method(D_METHOD("set_soft_particle_distance", "distance"), &VFXOutputBillboard::set_soft_particle_distance);
	ClassDB::bind_method(D_METHOD("get_soft_particle_distance"), &VFXOutputBillboard::get_soft_particle_distance);
	ClassDB::bind_method(D_METHOD("set_emission_multiplier", "multiplier"), &VFXOutputBillboard::set_emission_multiplier);
	ClassDB::bind_method(D_METHOD("get_emission_multiplier"), &VFXOutputBillboard::get_emission_multiplier);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_texture", "get_texture");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "h_frames", PROPERTY_HINT_RANGE, "1,128,1"), "set_h_frames", "get_h_frames");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "v_frames", PROPERTY_HINT_RANGE, "1,128,1"), "set_v_frames", "get_v_frames");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "flipbook_fps", PROPERTY_HINT_RANGE, "0,120,0.1,or_greater,suffix:fps"), "set_flipbook_fps", "get_flipbook_fps");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "flipbook_loop"), "set_flipbook_loop", "is_flipbook_loop");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "blend_mode", PROPERTY_HINT_ENUM, "Mix,Add,Subtract,Multiply,Premultiplied Alpha"), "set_blend_mode", "get_blend_mode");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "unshaded"), "set_unshaded", "is_unshaded");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "soft_particle_distance", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater,suffix:m"), "set_soft_particle_distance", "get_soft_particle_distance");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "emission_multiplier", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_emission_multiplier", "get_emission_multiplier");
}

VFXOutputBillboard::VFXOutputBillboard() {
	mesh.instantiate();
	material.instantiate();
	material->set_billboard_mode(BaseMaterial3D::BILLBOARD_PARTICLES);
	// Needed for the particle's scale to reach a billboard.
	material->set_flag(BaseMaterial3D::FLAG_BILLBOARD_KEEP_SCALE, true);
	material->set_feature(BaseMaterial3D::FEATURE_PARTICLES_ANIMATION, true);
	// The particle colour is linear in this module.
	material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	material->set_flag(BaseMaterial3D::FLAG_SRGB_VERTEX_COLOR, false);
	material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	material->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
	_update_material();
}

// VFXOutputMesh

void VFXOutputMesh::set_mesh(const Ref<Mesh> &p_mesh) {
	if (mesh == p_mesh) {
		return;
	}
	mesh = p_mesh;
	emit_changed();
}

Ref<Mesh> VFXOutputMesh::get_mesh() const {
	return mesh;
}

void VFXOutputMesh::set_material(const Ref<Material> &p_material) {
	if (material == p_material) {
		return;
	}
	material = p_material;
	emit_changed();
}

Ref<Material> VFXOutputMesh::get_material() const {
	return material;
}

Ref<Mesh> VFXOutputMesh::get_draw_mesh() const {
	return mesh;
}

Ref<Material> VFXOutputMesh::get_draw_material() const {
	return material;
}

void VFXOutputMesh::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_mesh", "mesh"), &VFXOutputMesh::set_mesh);
	ClassDB::bind_method(D_METHOD("get_mesh"), &VFXOutputMesh::get_mesh);
	ClassDB::bind_method(D_METHOD("set_material", "material"), &VFXOutputMesh::set_material);
	ClassDB::bind_method(D_METHOD("get_material"), &VFXOutputMesh::get_material);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "mesh", PROPERTY_HINT_RESOURCE_TYPE, "Mesh"), "set_mesh", "get_mesh");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "material", PROPERTY_HINT_RESOURCE_TYPE, "BaseMaterial3D,ShaderMaterial"), "set_material", "get_material");
}

// VFXOutputRibbon

void VFXOutputRibbon::set_trail_lifetime(double p_seconds) {
	if (assign(trail_lifetime, MAX(p_seconds, MIN_TRAIL_LIFETIME))) {
		emit_changed();
	}
}

double VFXOutputRibbon::get_trail_lifetime() const {
	return trail_lifetime;
}

void VFXOutputRibbon::set_sections(int p_sections) {
	if (assign(sections, CLAMP(p_sections, MIN_SECTIONS, MAX_SECTIONS))) {
		mesh->set_sections(sections);
		emit_changed();
	}
}

int VFXOutputRibbon::get_sections() const {
	return sections;
}

void VFXOutputRibbon::set_width(double p_width) {
	if (assign(width, MAX(p_width, MIN_WIDTH))) {
		mesh->set_size(float(width));
		emit_changed();
	}
}

double VFXOutputRibbon::get_width() const {
	return width;
}

void VFXOutputRibbon::set_material(const Ref<Material> &p_material) {
	if (material == p_material) {
		return;
	}
	material = p_material;
	if (material.is_valid()) {
		// The trail transform only happens in a material that asks for it. Only a BaseMaterial3D
		// can be told to; for a ShaderMaterial it is up to the user.
		Ref<BaseMaterial3D> base_material = material;
		if (base_material.is_valid() && !base_material->get_flag(BaseMaterial3D::FLAG_PARTICLE_TRAILS_MODE)) {
			base_material->set_flag(BaseMaterial3D::FLAG_PARTICLE_TRAILS_MODE, true);
		}
	}
	emit_changed();
}

Ref<Material> VFXOutputRibbon::get_material() const {
	return material;
}

Ref<Mesh> VFXOutputRibbon::get_draw_mesh() const {
	return mesh;
}

Ref<Material> VFXOutputRibbon::get_draw_material() const {
	if (material.is_valid()) {
		return material;
	}
	return default_material;
}

void VFXOutputRibbon::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_trail_lifetime", "seconds"), &VFXOutputRibbon::set_trail_lifetime);
	ClassDB::bind_method(D_METHOD("set_sections", "sections"), &VFXOutputRibbon::set_sections);
	ClassDB::bind_method(D_METHOD("get_sections"), &VFXOutputRibbon::get_sections);
	ClassDB::bind_method(D_METHOD("set_width", "width"), &VFXOutputRibbon::set_width);
	ClassDB::bind_method(D_METHOD("get_width"), &VFXOutputRibbon::get_width);
	ClassDB::bind_method(D_METHOD("set_material", "material"), &VFXOutputRibbon::set_material);
	ClassDB::bind_method(D_METHOD("get_material"), &VFXOutputRibbon::get_material);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "trail_lifetime", PROPERTY_HINT_RANGE, "0.01,10,0.01,or_greater,suffix:s"), "set_trail_lifetime", "get_trail_lifetime");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "sections", PROPERTY_HINT_RANGE, "2,128,1"), "set_sections", "get_sections");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "width", PROPERTY_HINT_RANGE, "0.001,10,0.001,or_greater,suffix:m"), "set_width", "get_width");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "material", PROPERTY_HINT_RESOURCE_TYPE, "BaseMaterial3D,ShaderMaterial"), "set_material", "get_material");
}

VFXOutputRibbon::VFXOutputRibbon() {
	mesh.instantiate();
	mesh->set_shape(RibbonTrailMesh::SHAPE_FLAT);
	mesh->set_sections(sections);
	mesh->set_size(float(width));

	default_material.instantiate();
	default_material->set_flag(BaseMaterial3D::FLAG_PARTICLE_TRAILS_MODE, true);
	default_material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	default_material->set_flag(BaseMaterial3D::FLAG_SRGB_VERTEX_COLOR, false);
	default_material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	default_material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	default_material->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
}

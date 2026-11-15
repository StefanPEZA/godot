/**************************************************************************/
/*  vfx_instance_3d.cpp                                                   */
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

#include "vfx_instance_3d.h"

#include "vfx_block_utils.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/hashfuncs.h"
#include "scene/3d/gpu_particles_3d.h"
#include "scene/resources/curve_texture.h"
#include "scene/resources/gradient_texture.h"

namespace {

constexpr const char *PARAMETER_PREFIX = "parameters/";
constexpr int PARAMETER_PREFIX_LENGTH = 11;

Variant::Type parameter_variant_type(VFXSystem::ParameterType p_type) {
	switch (p_type) {
		case VFXSystem::PARAM_FLOAT:
			return Variant::FLOAT;
		case VFXSystem::PARAM_INT:
			return Variant::INT;
		case VFXSystem::PARAM_BOOL:
			return Variant::BOOL;
		case VFXSystem::PARAM_VECTOR2:
			return Variant::VECTOR2;
		case VFXSystem::PARAM_VECTOR3:
			return Variant::VECTOR3;
		case VFXSystem::PARAM_COLOR:
			return Variant::COLOR;
		default:
			return Variant::OBJECT;
	}
}

// The resource class a value of an object-typed parameter must have.
const char *parameter_class(VFXSystem::ParameterType p_type) {
	switch (p_type) {
		case VFXSystem::PARAM_CURVE:
			return "Curve";
		case VFXSystem::PARAM_GRADIENT:
			return "Gradient";
		default:
			return "Texture2D";
	}
}

// Converts the value to the parameter's type. A null resource (whatever Variant holds it) becomes
// a plain null, so values compare as expected. Returns false if the value does not fit.
bool coerce_parameter_value(VFXSystem::ParameterType p_type, const Variant &p_value, Variant &r_value) {
	const Variant::Type type = parameter_variant_type(p_type);
	if (type == Variant::OBJECT) {
		if (p_value.get_type() != Variant::NIL && p_value.get_type() != Variant::OBJECT) {
			return false;
		}
		const Object *object = p_value.get_validated_object();
		if (!object) {
			r_value = Variant();
			return true;
		}
		if (!object->is_class(parameter_class(p_type))) {
			return false;
		}
		r_value = p_value;
		return true;
	}
	if (p_value.get_type() == type) {
		r_value = p_value;
		return true;
	}
	if (!Variant::can_convert_strict(p_value.get_type(), type)) {
		return false;
	}
	Callable::CallError error;
	const Variant *args[1] = { &p_value };
	Variant::construct(type, r_value, args, 1, error);
	return error.error == Callable::CallError::CALL_OK;
}

// The default as the parameter's type; as it is if it does not convert (the shader then gets
// what the system holds, as it would anyway).
Variant coerced_default(VFXSystem::ParameterType p_type, const Variant &p_default) {
	Variant value;
	return coerce_parameter_value(p_type, p_default, value) ? value : p_default;
}

StringName uniform_name(const StringName &p_parameter) {
	return StringName("p_" + String(p_parameter));
}

// The parameter named by an Inspector property, or an empty name if it is not one.
StringName parameter_of_property(const StringName &p_property) {
	const String property = p_property;
	if (!property.begins_with(PARAMETER_PREFIX)) {
		return StringName();
	}
	return StringName(property.substr(PARAMETER_PREFIX_LENGTH));
}

bool has_parameter(const LocalVector<VFXSystem::UsedParameter> &p_parameters, const StringName &p_name) {
	for (const VFXSystem::UsedParameter &parameter : p_parameters) {
		if (parameter.name == p_name) {
			return true;
		}
	}
	return false;
}

} // namespace

#ifdef TOOLS_ENABLED
void (*VFXInstance3D::overrides_pruned_callback)(VFXInstance3D *p_instance) = nullptr;
#endif

// Following the system.

void VFXInstance3D::set_system(const Ref<VFXSystem> &p_system) {
	if (system == p_system) {
		return;
	}
	if (system.is_valid()) {
		system->disconnect_changed(callable_mp(this, &VFXInstance3D::_system_changed));
		system->disconnect(SNAME("shaders_changed"), callable_mp(this, &VFXInstance3D::_shaders_changed));
		system->disconnect(SNAME("operator_constant_changed"), callable_mp(this, &VFXInstance3D::_operator_constant_changed));
	}
	// The nodes of another system are never reused, even for an emitter both systems share: their
	// materials hold the other system's shaders.
	_clear_emitter_nodes();
	system = p_system;
	if (system.is_valid()) {
		system->connect_changed(callable_mp(this, &VFXInstance3D::_system_changed));
		system->connect(SNAME("shaders_changed"), callable_mp(this, &VFXInstance3D::_shaders_changed));
		system->connect(SNAME("operator_constant_changed"), callable_mp(this, &VFXInstance3D::_operator_constant_changed));
	}
	// No system: its particles went with the nodes, so the effect ends as with stop(true).
	const bool finish = system.is_null() && (playing || tail_pending);
	if (system.is_null()) {
		playing = false;
		tail_pending = false;
	} else if (playing) {
		// Another effect: it plays from its start.
		_start_timeline();
	}
	_system_changed();
	// Last: a handler may assign a system and play again.
	if (finish) {
		emit_signal(SNAME("finished"));
	}
	// After `finished`: a listener reads the system the instance has now.
	emit_signal(SNAME("system_changed"));
}

Ref<VFXSystem> VFXInstance3D::get_system() const {
	return system;
}

void VFXInstance3D::_system_changed() {
	const bool was_updating = updating_nodes;
	updating_nodes = true;
	_prune_overrides();
	_sync_emitters();
	for (int i = 0; i < _node_count(); i++) {
		_configure_emitter_node(i, emitter_nodes[i]);
		_update_sub_emitter(i);
	}
	_prune_parameter_textures();
	_update_listed_parameters();
	// New nodes, spawn modes, windows or bursts: the emission follows the timeline as it is now.
	// Bursts already behind the clock do not fire; those ahead fire when it gets there.
	_update_emission();
	_update_processing();
	updating_nodes = was_updating;
	_flush_shaders_changed();
}

void VFXInstance3D::_shaders_changed() {
	// Asking the system for a shader can compile it, which announces the change at once: from
	// inside this instance's own work on its nodes, the refresh waits until that work is done.
	shaders_changed_pending = true;
	_flush_shaders_changed();
}

void VFXInstance3D::_flush_shaders_changed() {
	if (system.is_null()) {
		shaders_changed_pending = false;
		return;
	}
	if (updating_nodes) {
		return;
	}
	updating_nodes = true;
	while (shaders_changed_pending) {
		shaders_changed_pending = false;
		_refresh_shaders();
	}
	updating_nodes = false;
}

void VFXInstance3D::_refresh_shaders() {
	// Asking for a shader can compile it and announce it at once, and a listener may then give
	// this instance another system or change the emitter list. This instance has then rebuilt and
	// refreshed its nodes for that already (in _system_changed()), and what is done here stops.
	// The system is held, so it outlives its methods on the stack.
	const Ref<VFXSystem> source = system;
	auto overtaken = [&](int p_index) {
		return system != source || p_index >= _node_count() || emitter_nodes[p_index].emitter != source->get_emitter(p_index)->get_instance_id();
	};
	_sync_emitters();
	for (int i = 0; i < _node_count(); i++) {
		if (overtaken(i)) {
			return;
		}
		const Ref<Shader> shader = source->get_emitter_shader(i);
		if (overtaken(i)) {
			return;
		}
		const LocalVector<VFXSystem::UsedParameter> parameters = source->get_emitter_parameter_snapshot(i);
		if (overtaken(i)) {
			return;
		}
		const LocalVector<VFXUsedConstant> constants = source->get_emitter_constant_snapshot(i);
		if (overtaken(i)) {
			return;
		}
		EmitterNode &entry = emitter_nodes[i];
		if (entry.material->get_shader() != shader) {
			entry.material->set_shader(shader);
		}
		for (const VFXSystem::UsedParameter &parameter : parameters) {
			_write_parameter(entry, parameter, !has_parameter(entry.parameters, parameter.name));
		}
		entry.parameters = parameters;
		for (const VFXUsedConstant &constant : constants) {
			_write_constant(entry, constant);
		}
		entry.constants = constants;
	}
	// An emitter that got its first shader starts spawning, and can now be an event target.
	for (int i = 0; i < _node_count(); i++) {
		_configure_emitter_node(i, emitter_nodes[i]);
		_update_sub_emitter(i);
	}
	_prune_parameter_textures();
	_update_emission();
}

bool VFXInstance3D::_has_shader(const EmitterNode &p_entry) {
	// Without one the renderer would run its default particle shader: white quads at the origin.
	return p_entry.material.is_valid() && p_entry.material->get_shader().is_valid();
}

int VFXInstance3D::_node_count() const {
	return system.is_valid() ? MIN(int(emitter_nodes.size()), system->get_emitter_count()) : 0;
}

void VFXInstance3D::_sync_emitters() {
	const Ref<VFXSystem> building = system;
	const int count = system.is_valid() ? system->get_emitter_count() : 0;
	bool same = int(emitter_nodes.size()) == count;
	for (int i = 0; same && i < count; i++) {
		same = emitter_nodes[i].emitter == system->get_emitter(i)->get_instance_id();
	}
	if (same) {
		return;
	}

	// The new list is built aside and the member stays empty meanwhile: building a node asks the
	// system for its shader, which can compile it and announce it at once, and a listener (a
	// script, say) may call this instance back. It must never find a half-built list.
	LocalVector<EmitterNode> old_nodes = std::move(emitter_nodes);
	emitter_nodes.clear();
	LocalVector<EmitterNode> nodes;
	nodes.resize(count);
	// A listener replaced the system or changed its emitter list, and this instance has rebuilt
	// its nodes for that already: what is built here is out of date.
	auto overtaken = [&](int p_index) {
		return system != building || !emitter_nodes.is_empty() || system->get_emitter_count() != count || system->get_emitter(p_index)->get_instance_id() != nodes[p_index].emitter;
	};
	for (int i = 0; i < count; i++) {
		const ObjectID emitter = system->get_emitter(i)->get_instance_id();
		bool kept = false;
		for (EmitterNode &old : old_nodes) {
			if (old.node && old.emitter == emitter) {
				nodes[i] = old;
				old.node = nullptr;
				kept = true;
				break;
			}
		}
		if (!kept) {
			nodes[i] = _create_emitter_node(i);
			if (overtaken(i)) {
				_free_emitter_nodes(nodes);
				_free_emitter_nodes(old_nodes);
				return;
			}
		}
	}
	emitter_nodes = std::move(nodes);
	// Point every source at its new target before the old targets go, so no link dangles.
	for (int i = 0; i < count; i++) {
		_update_sub_emitter(i);
	}
	_free_emitter_nodes(old_nodes);
}

void VFXInstance3D::_free_emitter_nodes(const LocalVector<EmitterNode> &p_nodes) {
	// Unlink them all first: a node that goes must not be the target of one still there.
	for (const EmitterNode &entry : p_nodes) {
		if (entry.node) {
			entry.node->set_sub_emitter(NodePath());
		}
	}
	for (const EmitterNode &entry : p_nodes) {
		if (entry.node) {
			// A node whose building was cut short was never added.
			if (entry.node->get_parent() == this) {
				remove_child(entry.node);
			}
			memdelete(entry.node);
		}
	}
}

void VFXInstance3D::_clear_emitter_nodes() {
	_free_emitter_nodes(emitter_nodes);
	emitter_nodes.clear();
	parameter_textures.clear();
}

VFXInstance3D::EmitterNode VFXInstance3D::_create_emitter_node(int p_index) {
	EmitterNode entry;
	entry.emitter = system->get_emitter(p_index)->get_instance_id();
	entry.node = memnew(GPUParticles3D);
	// Not named: add_child() generates an '@' name, which no saved child can have. A scene adds
	// its saved children after setting `system`, without checking their names against these.
	// Emission is started by the timeline; the spawn modes need continuous, even emission.
	entry.node->set_emitting(false);
	entry.node->set_one_shot(false);
	entry.node->set_explosiveness_ratio(0.0);
	entry.node->set_draw_passes(1);

	// Asking for the shader compiles it if needed: when the system is set (at scene load), not at
	// the first play. It can also announce the shader to listeners, which may replace the system
	// or change its emitter list; the node is then left unfinished (and out of the tree) for
	// _sync_emitters() to free.
	const Ref<VFXSystem> source = system;
	auto overtaken = [&]() {
		return system != source || p_index >= source->get_emitter_count() || source->get_emitter(p_index)->get_instance_id() != entry.emitter;
	};
	entry.material.instantiate();
	entry.material->set_shader(source->get_emitter_shader(p_index));
	if (overtaken()) {
		return entry;
	}
	entry.parameters = source->get_emitter_parameter_snapshot(p_index);
	if (overtaken()) {
		return entry;
	}
	entry.constants = source->get_emitter_constant_snapshot(p_index);
	if (overtaken()) {
		return entry;
	}
	for (const VFXSystem::UsedParameter &parameter : entry.parameters) {
		_write_parameter(entry, parameter, true);
	}
	for (const VFXUsedConstant &constant : entry.constants) {
		_write_constant(entry, constant);
	}
	entry.node->set_process_material(entry.material);

	_configure_emitter_node(p_index, entry);
	add_child(entry.node, false, INTERNAL_MODE_BACK);
	return entry;
}

void VFXInstance3D::_configure_emitter_node(int p_index, EmitterNode &p_entry) {
	const Ref<VFXEmitter> emitter = system->get_emitter(p_index);
	GPUParticles3D *node = p_entry.node;

	// Only what changed is set: an edit of one emitter must not disturb the others.
	const int capacity = emitter->get_capacity();
	if (node->get_amount() != capacity) {
		node->set_amount(capacity);
	}
	const double lifetime = emitter->get_lifetime();
	if (node->get_lifetime() != lifetime) {
		node->set_lifetime(lifetime);
	}
	if (node->get_use_local_coordinates() != emitter->is_local_coords()) {
		node->set_use_local_coordinates(emitter->is_local_coords());
	}
	if (node->get_visibility_aabb() != visibility_aabb) {
		node->set_visibility_aabb(visibility_aabb);
	}
	if (node->get_speed_scale() != speed_scale) {
		node->set_speed_scale(speed_scale);
	}
	const bool fixed_seed = seed != 0;
	if (node->get_use_fixed_seed() != fixed_seed) {
		node->set_use_fixed_seed(fixed_seed);
	}
	if (fixed_seed) {
		// Each emitter gets its own seed, so two equal emitters do not draw the same particles.
		const uint32_t emitter_seed = hash_murmur3_one_32(uint32_t(p_index), seed);
		if (node->get_seed() != emitter_seed) {
			node->set_seed(emitter_seed);
		}
	}

	// A rate emitter keeps its buffer at `capacity` and lets `amount_ratio` set the rate, so the
	// rate can change without reallocating. The shader drops the particles above the ratio.
	float amount_ratio = 1.0;
	if (emitter->get_spawn_mode() == VFXEmitter::SPAWN_RATE) {
		const double needed = emitter->get_rate() * lifetime / capacity;
		if (needed > 1.0) {
			// Once while the rate is too high; again if it comes back after being fixed.
			if (!p_entry.rate_warned) {
				p_entry.rate_warned = true;
				const String name = emitter->get_emitter_name().is_empty() ? itos(p_index) : "\"" + emitter->get_emitter_name() + "\"";
				WARN_PRINT(vformat("VFX emitter %s needs %d particles alive for its rate but its capacity is %d. The rate is clamped to %s per second.", name, int(Math::ceil(emitter->get_rate() * lifetime)), capacity, String::num(capacity / lifetime, 2)));
			}
		} else {
			p_entry.rate_warned = false;
			amount_ratio = MAX(needed, 0.0);
		}
	} else {
		p_entry.rate_warned = false;
	}
	if (!_has_shader(p_entry)) {
		// An emitter that never compiled spawns nothing (see _update_emission() and _fire_bursts()).
		amount_ratio = 0.0;
	}
	if (node->get_amount_ratio() != amount_ratio) {
		node->set_amount_ratio(amount_ratio);
	}

	const Ref<VFXOutput> output = emitter->get_output();
	Ref<Mesh> mesh;
	Ref<Material> material;
	bool trails = false;
	double trail_lifetime = 0.0;
	if (output.is_valid()) {
		mesh = output->get_draw_mesh();
		material = output->get_draw_material();
		trails = output->uses_trails();
		trail_lifetime = output->get_trail_lifetime();
	}
	if (node->get_draw_pass_mesh(0) != mesh) {
		node->set_draw_pass_mesh(0, mesh);
	}
	if (node->get_material_override() != material) {
		node->set_material_override(material);
	}
	if (trails) {
		trail_lifetime = MAX(trail_lifetime, 0.01);
		if (node->get_trail_lifetime() != trail_lifetime) {
			node->set_trail_lifetime(trail_lifetime);
		}
	}
	if (node->is_trail_enabled() != trails) {
		node->set_trail_enabled(trails);
	}

	// The defaults may have changed.
	for (const VFXSystem::UsedParameter &parameter : p_entry.parameters) {
		_write_parameter(p_entry, parameter, false);
	}
	// So may the operators: one that is restored (an undo of its removal) is read again, though the
	// code, and so the shader, is the same. The node's copy takes the latest values of the system's
	// first, so a value it falls back to once the operator is gone again is never older than what a
	// new instance gets. Only the values: the list is the shader's, and follows it. The system is
	// not asked to compile (that can announce to listeners, and this runs while the nodes are
	// being built or changed), and a compile still pending is refreshed after it.
	const LocalVector<VFXUsedConstant> latest = system->peek_emitter_constant_snapshot(p_index);
	for (VFXUsedConstant &constant : p_entry.constants) {
		for (const VFXUsedConstant &newer : latest) {
			if (newer.operator_id == constant.operator_id && newer.port == constant.port) {
				constant.value = newer.value;
				break;
			}
		}
	}
	for (const VFXUsedConstant &constant : p_entry.constants) {
		_write_constant(p_entry, constant);
	}
}

bool VFXInstance3D::_is_event_link_valid(int p_index) const {
	const int count = _node_count();
	if (p_index < 0 || p_index >= count) {
		return false;
	}
	const int target = system->get_emitter(p_index)->get_event_target();
	if (target < 0 || target >= count || target == p_index) {
		return false;
	}
	if (system->get_emitter(target)->get_spawn_mode() != VFXEmitter::SPAWN_EVENT) {
		return false;
	}
	// A disabled emitter takes no part in the effect: a disabled source's live particles spawn
	// nothing more, and a disabled target is never spawned in.
	if (!system->get_emitter(p_index)->is_enabled() || !system->get_emitter(target)->is_enabled()) {
		return false;
	}
	// A target that never compiled would draw the events with the renderer's default shader.
	if (!_has_shader(emitter_nodes[target])) {
		return false;
	}
	// Both ends may hold good shaders from before the cycle was made.
	if (system->is_in_event_cycle(p_index)) {
		return false;
	}
	// One source per target, as validation demands.
	for (int i = 0; i < count; i++) {
		if (i != p_index && system->get_emitter(i)->get_event_target() == target) {
			return false;
		}
	}
	return true;
}

void VFXInstance3D::_update_sub_emitter(int p_index) {
	if (p_index < 0 || p_index >= int(emitter_nodes.size()) || !emitter_nodes[p_index].node) {
		return;
	}
	EmitterNode &entry = emitter_nodes[p_index];
	NodePath path;
	if (_is_event_link_valid(p_index)) {
		const int target = system->get_emitter(p_index)->get_event_target();
		path = NodePath("../" + String(emitter_nodes[target].node->get_name()));
	}
	if (entry.node->get_sub_emitter() != path) {
		entry.node->set_sub_emitter(path);
	}
}

// Parameters.

Variant VFXInstance3D::_get_value(const StringName &p_name, int p_index) const {
	const Variant *value = overrides.getptr(p_name);
	if (value) {
		return *value;
	}
	return coerced_default(system->get_parameter_type(p_index), system->get_parameter_default(p_index));
}

void VFXInstance3D::_write_parameter(EmitterNode &p_entry, const VFXSystem::UsedParameter &p_parameter, bool p_new) {
	const int index = system->find_parameter(p_parameter.name);
	const bool live = index != -1 && system->get_parameter_type(index) == p_parameter.type;
	if (!live && !p_new) {
		return;
	}
	Variant value = live ? _get_value(p_parameter.name, index) : coerced_default(p_parameter.type, p_parameter.default_value);
	if (p_parameter.type == VFXSystem::PARAM_CURVE || p_parameter.type == VFXSystem::PARAM_GRADIENT) {
		value = _parameter_texture(p_parameter.name, p_parameter.type, value, live);
	}
	const StringName uniform = uniform_name(p_parameter.name);
	if (p_entry.material->get_shader_parameter(uniform) != value) {
		p_entry.material->set_shader_parameter(uniform, value);
	}
}

void VFXInstance3D::_write_parameter_everywhere(const StringName &p_name) {
	if (system.is_null()) {
		return;
	}
	for (EmitterNode &entry : emitter_nodes) {
		if (entry.material.is_null()) {
			continue;
		}
		for (const VFXSystem::UsedParameter &parameter : entry.parameters) {
			if (parameter.name == p_name) {
				_write_parameter(entry, parameter, false);
			}
		}
	}
}

// Operator constants.

void VFXInstance3D::_write_constant(EmitterNode &p_entry, const VFXUsedConstant &p_constant) {
	const VFXEmitter *emitter = Object::cast_to<VFXEmitter>(ObjectDB::get_instance(p_entry.emitter));
	const Ref<VFXOperator> op = emitter && emitter->has_operator(p_constant.operator_id) ? emitter->get_operator(p_constant.operator_id) : Ref<VFXOperator>();
	VFXOperator::Port port;
	const bool live = op.is_valid() && op->find_input_port(p_constant.port, port);
	// The last good shader may still read a constant whose operator is gone: the snapshot has the
	// latest value it had, the same for every instance. As the type the shader was compiled with,
	// which a retype not compiled yet does not change.
	const Variant value = VFXOperator::constant_to_variant(live ? op->get_input_constant(p_constant.port) : p_constant.value, p_constant.type);
	const StringName uniform = p_constant.uniform;
	if (p_entry.material->get_shader_parameter(uniform) != value) {
		p_entry.material->set_shader_parameter(uniform, value);
	}
}

void VFXInstance3D::_operator_constant_changed(const Ref<VFXEmitter> &p_emitter, int p_operator, const StringName &p_port) {
	if (p_emitter.is_null()) {
		return;
	}
	// Only the constants the node's shader reads. The list may be a step behind the system (or
	// empty while the nodes are rebuilt): every node gets the live values when it is configured
	// after the rebuild.
	// The node's copy of the snapshot follows the edit like the system's, so the value stays once the
	// operator is gone.
	const Ref<VFXOperator> op = p_emitter->has_operator(p_operator) ? p_emitter->get_operator(p_operator) : Ref<VFXOperator>();
	const ObjectID emitter = p_emitter->get_instance_id();
	for (EmitterNode &entry : emitter_nodes) {
		if (entry.emitter != emitter || entry.material.is_null()) {
			continue;
		}
		for (VFXUsedConstant &constant : entry.constants) {
			if (constant.operator_id == p_operator && constant.port == p_port) {
				if (op.is_valid()) {
					constant.value = op->get_input_constant(p_port);
				}
				_write_constant(entry, constant);
			}
		}
	}
}

Variant VFXInstance3D::_parameter_texture(const StringName &p_name, VFXSystem::ParameterType p_type, const Variant &p_value, bool p_live) {
	const bool curve = p_type == VFXSystem::PARAM_CURVE;
	const Ref<Texture2D> *slot = parameter_textures.getptr(p_name);
	Ref<Texture2D> texture = slot ? *slot : Ref<Texture2D>();
	const bool fits = curve ? Object::cast_to<CurveTexture>(texture.ptr()) != nullptr : Object::cast_to<GradientTexture1D>(texture.ptr()) != nullptr;
	if (fits && !p_live) {
		// A new material for a parameter that is gone: it shows what the others show.
		return texture;
	}
	if (!fits) {
		if (curve) {
			Ref<CurveTexture> curve_texture;
			curve_texture.instantiate();
			// One float per texel is all the shader reads.
			curve_texture->set_texture_mode(CurveTexture::TEXTURE_MODE_RED);
			texture = curve_texture;
		} else {
			texture = VFXBlockUtils::make_gradient_texture();
		}
		// The texture of a parameter that is gone does not replace that of a live one.
		if (p_live || !slot) {
			parameter_textures[p_name] = texture;
		}
	}
	// The textures follow later edits of the curve or gradient on their own.
	if (curve) {
		const Ref<CurveTexture> curve_texture = texture;
		const Ref<Curve> value = p_value;
		if (curve_texture->get_curve() != value) {
			curve_texture->set_curve(value);
		}
	} else {
		const Ref<GradientTexture1D> gradient_texture = texture;
		const Ref<Gradient> value = p_value;
		if (gradient_texture->get_gradient() != value) {
			gradient_texture->set_gradient(value);
		}
	}
	return texture;
}

void VFXInstance3D::_prune_overrides() {
	if (system.is_null()) {
		// Kept until a system says whether they exist (a scene may set them before the system).
		return;
	}
	LocalVector<StringName> stale;
	bool converted = false;
	for (KeyValue<StringName, Variant> &entry : overrides) {
		const int index = system->find_parameter(entry.key);
		Variant value;
		if (index == -1 || !coerce_parameter_value(system->get_parameter_type(index), entry.value, value)) {
			stale.push_back(entry.key);
			continue;
		}
		if (value.get_type() == entry.value.get_type()) {
			continue;
		}
		// The parameter was retyped: the override becomes a value of the new type, which is what
		// its uniform takes. Converted to the default, it is no override, as in set_parameter().
		const VFXSystem::ParameterType type = system->get_parameter_type(index);
		if (value == coerced_default(type, system->get_parameter_default(index))) {
			stale.push_back(entry.key);
		} else {
			entry.value = value;
			converted = true;
		}
	}
	for (const StringName &name : stale) {
		overrides.erase(name);
	}
#ifdef TOOLS_ENABLED
	if ((converted || !stale.is_empty()) && overrides_pruned_callback) {
		overrides_pruned_callback(this);
	}
#endif
}

void VFXInstance3D::_prune_parameter_textures() {
	LocalVector<StringName> unused;
	for (const KeyValue<StringName, Ref<Texture2D>> &entry : parameter_textures) {
		bool used = false;
		for (const EmitterNode &emitter_node : emitter_nodes) {
			if (has_parameter(emitter_node.parameters, entry.key)) {
				used = true;
				break;
			}
		}
		if (!used) {
			unused.push_back(entry.key);
		}
	}
	for (const StringName &name : unused) {
		parameter_textures.erase(name);
	}
}

void VFXInstance3D::_update_listed_parameters() {
	LocalVector<Pair<StringName, VFXSystem::ParameterType>> listed;
	if (system.is_valid()) {
		for (int i = 0; i < system->get_parameter_count(); i++) {
			listed.push_back(Pair<StringName, VFXSystem::ParameterType>(system->get_parameter_name(i), system->get_parameter_type(i)));
		}
	}
	bool same = listed.size() == listed_parameters.size();
	for (uint32_t i = 0; same && i < listed.size(); i++) {
		same = listed[i].first == listed_parameters[i].first && listed[i].second == listed_parameters[i].second;
	}
	if (same) {
		return;
	}
	// Only when the list changes: rebuilding the Inspector on every edit would interrupt a drag.
	listed_parameters = listed;
	notify_property_list_changed();
}

void VFXInstance3D::set_parameter(const StringName &p_name, const Variant &p_value) {
	if (system.is_null()) {
		overrides[p_name] = p_value;
		return;
	}
	const int index = system->find_parameter(p_name);
	ERR_FAIL_COND_MSG(index == -1, vformat("The VFX system has no parameter \"%s\".", p_name));
	const VFXSystem::ParameterType type = system->get_parameter_type(index);
	Variant value;
	ERR_FAIL_COND_MSG(!coerce_parameter_value(type, p_value, value), vformat("The VFX parameter \"%s\" cannot take a value of type %s.", p_name, Variant::get_type_name(p_value.get_type())));

	if (value == coerced_default(type, system->get_parameter_default(index))) {
		overrides.erase(p_name);
	} else {
		overrides[p_name] = value;
	}
	_write_parameter_everywhere(p_name);
}

Variant VFXInstance3D::get_parameter(const StringName &p_name) const {
	if (system.is_null()) {
		const Variant *value = overrides.getptr(p_name);
		return value ? *value : Variant();
	}
	const int index = system->find_parameter(p_name);
	if (index == -1) {
		return Variant();
	}
	return _get_value(p_name, index);
}

void VFXInstance3D::clear_parameter(const StringName &p_name) {
	if (overrides.erase(p_name)) {
		_write_parameter_everywhere(p_name);
	}
}

bool VFXInstance3D::_set(const StringName &p_name, const Variant &p_value) {
	const StringName parameter = parameter_of_property(p_name);
	if (parameter == StringName()) {
		return false;
	}
	// This is how a scene loads its saved overrides (after `system`, which comes first in the
	// property list), and also how set(), animation tracks, tweens and undo reach them. A value
	// for a parameter that has since been removed, renamed or retyped is dropped with a warning:
	// an error would come back on every load of a scene that saved one.
	if (system.is_valid()) {
		const int index = system->find_parameter(parameter);
		Variant value;
		if (index == -1 || !coerce_parameter_value(system->get_parameter_type(index), p_value, value)) {
			if (dropped_overrides.is_empty()) {
				callable_mp(this, &VFXInstance3D::_warn_dropped_overrides).call_deferred();
			}
			if (!dropped_overrides.has(parameter)) {
				dropped_overrides.push_back(parameter);
			}
			return true;
		}
	}
	set_parameter(parameter, p_value);
	return true;
}

void VFXInstance3D::_warn_dropped_overrides() {
	if (dropped_overrides.is_empty()) {
		return;
	}
	PackedStringArray names;
	for (const StringName &name : dropped_overrides) {
		names.push_back("\"" + String(name) + "\"");
	}
	dropped_overrides.clear();
	// The node's path in the tree, or from the top of the branch it is in (a scene being loaded).
	String node_path;
	if (is_inside_tree()) {
		node_path = String(get_path());
	} else {
		const Node *top = this;
		while (top->get_parent()) {
			top = top->get_parent();
		}
		node_path = top == this ? String(get_name()) : String(top->get_name()) + "/" + String(top->get_path_to(this));
	}
	WARN_PRINT(vformat("VFXInstance3D \"%s\": dropped the values given for parameters its VFX system does not have, or whose type does not take them: %s.", node_path, String(", ").join(names)));
}

bool VFXInstance3D::_get(const StringName &p_name, Variant &r_ret) const {
	const StringName parameter = parameter_of_property(p_name);
	if (parameter == StringName()) {
		return false;
	}
	if (system.is_null()) {
		const Variant *value = overrides.getptr(parameter);
		if (value) {
			r_ret = *value;
		}
		return value != nullptr;
	}
	const int index = system->find_parameter(parameter);
	if (index == -1) {
		return false;
	}
	r_ret = _get_value(parameter, index);
	return true;
}

void VFXInstance3D::_get_property_list(List<PropertyInfo> *p_list) const {
	if (system.is_null()) {
		return;
	}
	for (int i = 0; i < system->get_parameter_count(); i++) {
		const StringName name = system->get_parameter_name(i);
		const VFXSystem::ParameterType type = system->get_parameter_type(i);
		PropertyInfo info(parameter_variant_type(type), PARAMETER_PREFIX + String(name));
		if (info.type == Variant::OBJECT) {
			info.hint = PROPERTY_HINT_RESOURCE_TYPE;
			info.hint_string = parameter_class(type);
		}
		// Shown always, saved only when overridden.
		info.usage = PROPERTY_USAGE_EDITOR;
		if (overrides.has(name)) {
			info.usage |= PROPERTY_USAGE_STORAGE;
		}
		p_list->push_back(info);
	}
}

bool VFXInstance3D::_property_can_revert(const StringName &p_name) const {
	const StringName parameter = parameter_of_property(p_name);
	return parameter != StringName() && system.is_valid() && overrides.has(parameter);
}

bool VFXInstance3D::_property_get_revert(const StringName &p_name, Variant &r_property) const {
	const StringName parameter = parameter_of_property(p_name);
	if (parameter == StringName() || system.is_null()) {
		return false;
	}
	const int index = system->find_parameter(parameter);
	if (index == -1) {
		return false;
	}
	r_property = coerced_default(system->get_parameter_type(index), system->get_parameter_default(index));
	return true;
}

// Timeline.

void VFXInstance3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			// In the editor the instance plays only when the VFX editor previews it.
			if (autoplay && !Engine::get_singleton()->is_editor_hint()) {
				play();
			}
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			advance(get_process_delta_time());
		} break;
	}
}

void VFXInstance3D::play() {
	if (playing) {
		return;
	}
	// A pending `finished` of the previous run is dropped: this run ends with its own.
	_start_timeline();
	_update_emission();
	_update_processing();
}

void VFXInstance3D::stop(bool p_kill_particles) {
	const bool was_running = playing || tail_pending;
	if (playing) {
		playing = false;
		_update_emission();
		if (!p_kill_particles) {
			tail_pending = true;
			tail_left = system.is_valid() ? system->get_tail_time() : 0.0;
		}
	}
	if (!p_kill_particles) {
		_update_processing();
		return;
	}
	_kill_particles();
	tail_pending = false;
	_update_processing();
	if (was_running) {
		emit_signal(SNAME("finished"));
	}
}

void VFXInstance3D::restart() {
	_kill_particles();
	_start_timeline();
	_update_emission();
	_update_processing();
}

bool VFXInstance3D::is_playing() const {
	return playing;
}

double VFXInstance3D::get_time() const {
	return time;
}

void VFXInstance3D::advance(double p_delta) {
	for (EmitterNode &entry : emitter_nodes) {
		entry.last_burst_count = 0;
	}
	const double step = MAX(p_delta * speed_scale, 0.0);
	if (playing) {
		_advance_timeline(step);
	} else if (tail_pending) {
		tail_left -= step;
	}
	_update_emission();
	const bool finish = tail_pending && tail_left <= 0.0;
	if (finish) {
		tail_pending = false;
	}
	_update_processing();
	// Last: a handler may play again.
	if (finish) {
		emit_signal(SNAME("finished"));
	}
}

void VFXInstance3D::_start_timeline() {
	playing = true;
	time = 0.0;
	cycle_start = true;
	tail_pending = false;
}

void VFXInstance3D::_advance_timeline(double p_step) {
	const double duration = system.is_valid() ? system->get_duration() : 0.0;
	if (duration <= 0.0) {
		// Endless (looping or not): it ends when its emitters are all done.
		_fire_bursts(time, time + p_step, cycle_start);
		time += p_step;
		cycle_start = false;
		const EndlessOutlook outlook = _get_endless_outlook();
		if (!outlook.ahead && !outlook.forever) {
			// The end is within this step: had it come earlier, the last step would have ended
			// the effect. An edit (an emitter disabled, a window shortened) ends it now.
			_end_emission(CLAMP(time - outlook.last_end, 0.0, p_step));
		}
		return;
	}

	if (system->is_loop()) {
		// The duration may have been shortened while playing: then the loop point is now.
		time = MIN(time, duration);
		double remaining = p_step;
		if (remaining > duration) {
			// A step longer than a cycle counts only its last cycle, so every burst fires once
			// (the particles of the earlier cycles would be dead or replaced by now).
			time = Math::fmod(time + remaining, duration);
			remaining = duration;
			cycle_start = false;
		}
		if (time + remaining >= duration) {
			// Up to the loop point, then from the start of the next cycle.
			_fire_bursts(time, duration, cycle_start);
			remaining = MAX(remaining - (duration - time), 0.0);
			time = 0.0;
			cycle_start = true;
		}
		_fire_bursts(time, time + remaining, cycle_start);
		time += remaining;
		cycle_start = false;
		return;
	}

	const double end = time + p_step;
	if (end < duration) {
		_fire_bursts(time, end, cycle_start);
		time = end;
		cycle_start = false;
		return;
	}
	_fire_bursts(time, duration, cycle_start);
	// If the duration was shortened behind the clock, emission ends now rather than in the past.
	const double elapsed_since_end = end - MAX(time, duration);
	time = duration;
	cycle_start = false;
	_end_emission(elapsed_since_end);
}

void VFXInstance3D::_fire_bursts(double p_from, double p_to, bool p_cycle_start) {
	if (system.is_null()) {
		return;
	}
	for (int i = 0; i < _node_count(); i++) {
		const Ref<VFXEmitter> emitter = system->get_emitter(i);
		EmitterNode &entry = emitter_nodes[i];
		if (!entry.node) {
			continue;
		}
		// The bursts of an emitter that never compiled pass unfired.
		if (!emitter->is_enabled() || emitter->get_spawn_mode() != VFXEmitter::SPAWN_BURST || !_has_shader(entry)) {
			continue;
		}
		const double delay = emitter->get_start_delay();
		// The emitter's own time. Burst times are never negative, so a range that starts below
		// 0 includes a burst at 0.
		double from = p_from - delay;
		if (p_cycle_start && from >= 0.0) {
			from = -1.0;
		}
		const double to = MIN(p_to, _emitter_end(emitter.ptr())) - delay;
		// The renderer takes at most `capacity` injected particles per frame.
		const int count = MIN(emitter->get_burst_particles_in_range(from, to), MAX(emitter->get_capacity() - entry.last_burst_count, 0));
		for (int j = 0; j < count; j++) {
			entry.node->emit_particle(Transform3D(), Vector3(), Color(), Color(), 0);
		}
		entry.last_burst_count += count;
	}
}

double VFXInstance3D::_emitter_end(const VFXEmitter *p_emitter) const {
	double end = p_emitter->get_duration() > 0.0 ? p_emitter->get_start_delay() + p_emitter->get_duration() : Math::INF;
	const double duration = system->get_duration();
	if (duration > 0.0) {
		end = MIN(end, duration);
	}
	return end;
}

void VFXInstance3D::_end_emission(double p_elapsed_since_end) {
	playing = false;
	tail_pending = true;
	tail_left = (system.is_valid() ? system->get_tail_time() : 0.0) - p_elapsed_since_end;
}

void VFXInstance3D::_update_emission() {
	if (system.is_null()) {
		return;
	}
	for (int i = 0; i < _node_count(); i++) {
		GPUParticles3D *node = emitter_nodes[i].node;
		if (!node) {
			continue;
		}
		const Ref<VFXEmitter> emitter = system->get_emitter(i);
		bool active = playing && emitter->is_enabled() && emitter->get_spawn_mode() == VFXEmitter::SPAWN_RATE && _has_shader(emitter_nodes[i]);
		if (active) {
			active = time >= emitter->get_start_delay() && time < _emitter_end(emitter.ptr());
		}
		if (node->is_emitting() != active) {
			node->set_emitting(active);
		}
	}
}

bool VFXInstance3D::_has_pending_work() const {
	if (tail_pending) {
		return true;
	}
	if (!playing || system.is_null()) {
		return false;
	}
	if (system->get_duration() > 0.0) {
		// The loop point or the end is ahead.
		return true;
	}
	// Endless: steady once nothing is ahead and a Rate window stays open for good. With nothing
	// ahead and no such window the effect is done, and the next advance() ends it.
	const EndlessOutlook outlook = _get_endless_outlook();
	return outlook.ahead || !outlook.forever;
}

VFXInstance3D::EndlessOutlook VFXInstance3D::_get_endless_outlook() const {
	EndlessOutlook outlook;
	if (system.is_null()) {
		return outlook;
	}
	for (int i = 0; i < _node_count(); i++) {
		const Ref<VFXEmitter> emitter = system->get_emitter(i);
		if (!emitter->is_enabled()) {
			continue;
		}
		const double delay = emitter->get_start_delay();
		const double end = _emitter_end(emitter.ptr());
		switch (emitter->get_spawn_mode()) {
			case VFXEmitter::SPAWN_RATE: {
				if (end == Math::INF) {
					if (time < delay) {
						outlook.ahead = true;
					} else {
						outlook.forever = true;
					}
				} else if (time < end) {
					outlook.ahead = true;
				} else {
					outlook.last_end = MAX(outlook.last_end, end);
				}
			} break;
			case VFXEmitter::SPAWN_BURST: {
				double from = time - delay;
				if (cycle_start && from >= 0.0) {
					from = -1.0;
				}
				if (emitter->get_burst_particles_in_range(from, end - delay) > 0) {
					outlook.ahead = true;
				}
				// The last burst inside the window (bursts are sorted by time).
				for (int j = emitter->get_burst_count() - 1; j >= 0; j--) {
					const double burst_time = emitter->get_burst_time(j);
					if (burst_time <= end - delay) {
						outlook.last_end = MAX(outlook.last_end, delay + burst_time);
						break;
					}
				}
			} break;
			default: {
				// Event emitters follow their source and keep nothing alive on their own.
			} break;
		}
	}
	return outlook;
}

void VFXInstance3D::_update_processing() {
	const bool pending = _has_pending_work();
	if (is_processing_internal() != pending) {
		set_process_internal(pending);
	}
}

void VFXInstance3D::_kill_particles() {
	for (const EmitterNode &entry : emitter_nodes) {
		if (!entry.node) {
			continue;
		}
		// restart() turns emission on; it goes off again before the renderer sees it, so Burst
		// and Event nodes never emit a frame of continuous particles.
		entry.node->restart();
		entry.node->set_emitting(false);
	}
}

int VFXInstance3D::get_last_burst_count(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, int(emitter_nodes.size()), 0);
	return emitter_nodes[p_index].last_burst_count;
}

// Properties of the instance.

void VFXInstance3D::set_autoplay(bool p_autoplay) {
	autoplay = p_autoplay;
}

bool VFXInstance3D::is_autoplay() const {
	return autoplay;
}

void VFXInstance3D::set_seed(uint32_t p_seed) {
	seed = p_seed;
	for (int i = 0; i < _node_count(); i++) {
		_configure_emitter_node(i, emitter_nodes[i]);
	}
}

uint32_t VFXInstance3D::get_seed() const {
	return seed;
}

void VFXInstance3D::set_speed_scale(double p_speed_scale) {
	speed_scale = p_speed_scale;
	for (const EmitterNode &entry : emitter_nodes) {
		if (entry.node) {
			entry.node->set_speed_scale(speed_scale);
		}
	}
}

double VFXInstance3D::get_speed_scale() const {
	return speed_scale;
}

void VFXInstance3D::set_visibility_aabb(const AABB &p_aabb) {
	visibility_aabb = p_aabb;
	for (const EmitterNode &entry : emitter_nodes) {
		if (entry.node) {
			entry.node->set_visibility_aabb(visibility_aabb);
		}
	}
}

AABB VFXInstance3D::get_visibility_aabb() const {
	return visibility_aabb;
}

GPUParticles3D *VFXInstance3D::get_emitter_node(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, int(emitter_nodes.size()), nullptr);
	return emitter_nodes[p_index].node;
}

void VFXInstance3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_system", "system"), &VFXInstance3D::set_system);
	ClassDB::bind_method(D_METHOD("get_system"), &VFXInstance3D::get_system);
	ClassDB::bind_method(D_METHOD("set_autoplay", "autoplay"), &VFXInstance3D::set_autoplay);
	ClassDB::bind_method(D_METHOD("is_autoplay"), &VFXInstance3D::is_autoplay);
	ClassDB::bind_method(D_METHOD("set_seed", "seed"), &VFXInstance3D::set_seed);
	ClassDB::bind_method(D_METHOD("get_seed"), &VFXInstance3D::get_seed);
	ClassDB::bind_method(D_METHOD("set_speed_scale", "speed_scale"), &VFXInstance3D::set_speed_scale);
	ClassDB::bind_method(D_METHOD("get_speed_scale"), &VFXInstance3D::get_speed_scale);
	ClassDB::bind_method(D_METHOD("set_visibility_aabb", "aabb"), &VFXInstance3D::set_visibility_aabb);
	ClassDB::bind_method(D_METHOD("get_visibility_aabb"), &VFXInstance3D::get_visibility_aabb);

	ClassDB::bind_method(D_METHOD("set_parameter", "name", "value"), &VFXInstance3D::set_parameter);
	ClassDB::bind_method(D_METHOD("get_parameter", "name"), &VFXInstance3D::get_parameter);
	ClassDB::bind_method(D_METHOD("clear_parameter", "name"), &VFXInstance3D::clear_parameter);

	ClassDB::bind_method(D_METHOD("play"), &VFXInstance3D::play);
	ClassDB::bind_method(D_METHOD("stop", "kill_particles"), &VFXInstance3D::stop, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("restart"), &VFXInstance3D::restart);
	ClassDB::bind_method(D_METHOD("is_playing"), &VFXInstance3D::is_playing);
	ClassDB::bind_method(D_METHOD("advance", "delta"), &VFXInstance3D::advance);
	ClassDB::bind_method(D_METHOD("get_time"), &VFXInstance3D::get_time);

	ADD_SIGNAL(MethodInfo("finished"));
	ADD_SIGNAL(MethodInfo("system_changed"));

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "system", PROPERTY_HINT_RESOURCE_TYPE, "VFXSystem"), "set_system", "get_system");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "autoplay"), "set_autoplay", "is_autoplay");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "seed", PROPERTY_HINT_RANGE, "0," + itos(UINT32_MAX) + ",1"), "set_seed", "get_seed");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed_scale", PROPERTY_HINT_RANGE, "0,64,0.01"), "set_speed_scale", "get_speed_scale");
	ADD_PROPERTY(PropertyInfo(Variant::AABB, "visibility_aabb", PROPERTY_HINT_NONE, "suffix:m"), "set_visibility_aabb", "get_visibility_aabb");
}

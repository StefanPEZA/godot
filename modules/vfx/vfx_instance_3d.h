/**************************************************************************/
/*  vfx_instance_3d.h                                                     */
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

#include "vfx_system.h"

#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/pair.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/material.h"

class GPUParticles3D;

// Plays a VFXSystem in a scene: one internal GPUParticles3D per emitter, each processed by a
// ShaderMaterial of its own on the system's shared shader, so parameter values are per instance.
//
// It follows edits of the system as they happen. The nodes are rebuilt only when the emitter list
// changes (and even then the node of an emitter that stays is kept); any other edit updates them
// in place. A recompile (`shaders_changed`) refreshes the parameter values the new shaders read.
// An operator constant edit (`operator_constant_changed`) only writes the uniforms that read it.
class VFXInstance3D : public Node3D {
	GDCLASS(VFXInstance3D, Node3D);

	struct EmitterNode {
		ObjectID emitter;
		GPUParticles3D *node = nullptr;
		Ref<ShaderMaterial> material;
		// The parameters the material's shader reads, as of the last good compile seen.
		LocalVector<VFXSystem::UsedParameter> parameters;
		// The operator constants it reads, taken with `parameters`.
		LocalVector<VFXUsedConstant> constants;
		// The rate needs more particles than the capacity, and that has been warned about.
		bool rate_warned = false;
		// The particles the last advance() injected for the emitter's bursts.
		int last_burst_count = 0;
	};

	Ref<VFXSystem> system;
	bool autoplay = true;
	uint32_t seed = 0;
	double speed_scale = 1.0;
	AABB visibility_aabb = AABB(Vector3(-4, -4, -4), Vector3(8, 8, 8));

	LocalVector<EmitterNode> emitter_nodes; // In emitter order.
	// Parameter values that differ from the system default.
	HashMap<StringName, Variant> overrides;
	// The textures curve and gradient parameters are sampled through, shared by the materials of
	// this instance.
	HashMap<StringName, Ref<Texture2D>> parameter_textures;
	// The parameters as the Inspector last listed them, to know when the list changes.
	LocalVector<Pair<StringName, VFXSystem::ParameterType>> listed_parameters;
	// Values set through `parameters/<name>` that did not fit the system (typically saved
	// overrides of a scene being loaded), named in one deferred warning.
	LocalVector<StringName> dropped_overrides;

	// The timeline. While `playing`, `time` is the effect time in the current cycle and emitters
	// emit in their windows. When emission ends (stop(), or the end of a system that does not
	// loop) the tail of the last particles is counted down in `tail_left`, then `finished` is
	// emitted.
	bool playing = false;
	double time = 0.0;
	// The next burst range starts a cycle and includes t = 0 (after play() and every wrap).
	bool cycle_start = false;
	bool tail_pending = false;
	double tail_left = 0.0;

	// Set while the instance works on its nodes. A `shaders_changed` that comes in meanwhile (a
	// shader the instance asked for was compiled and announced at once) is handled when the work
	// is done.
	bool updating_nodes = false;
	bool shaders_changed_pending = false;

	void _start_timeline();
	// Moves `time` on by an effect-time step, firing bursts; may end emission.
	void _advance_timeline(double p_step);
	// Injects the bursts of every Burst emitter due in (p_from, p_to] of the cycle, or
	// [p_from, p_to] if p_cycle_start, at most `capacity` per emitter per advance().
	void _fire_bursts(double p_from, double p_to, bool p_cycle_start);
	// The time in the cycle at which the emitter stops: its own duration, the system's, or never.
	double _emitter_end(const VFXEmitter *p_emitter) const;
	void _end_emission(double p_elapsed_since_end);
	// Sets every node's continuous emission from the timeline: only enabled Rate emitters inside
	// their window emit; Burst and Event nodes never do (the renderer clears an emitting node
	// that particles are injected into).
	void _update_emission();
	// Whether the node's material has a shader. An emitter that has never compiled has none: it
	// does not emit, fire bursts or receive events until shaders_changed brings one.
	static bool _has_shader(const EmitterNode &p_entry);
	// Whether anything is ahead on the timeline: a window to open or close, a burst, the loop
	// point or the end, or the tail.
	bool _has_pending_work() const;
	// Where an endless system (duration 0) stands at `time`, from its enabled Rate and Burst
	// emitters.
	struct EndlessOutlook {
		// A window still to open or close, or a burst still to fire.
		bool ahead = false;
		// A Rate window that is open and never closes: the effect never ends.
		bool forever = false;
		// When the last window closed or the last burst fired, for the tail.
		double last_end = 0.0;
	};
	EndlessOutlook _get_endless_outlook() const;
	void _update_processing();
	// Clears the particles of every node, leaving continuous emission off.
	void _kill_particles();

	void _system_changed();
	void _shaders_changed();
	// Runs the pending refresh unless the instance is working on its nodes.
	void _flush_shaders_changed();
	// Gives every material its emitter's current shader and the values of the parameters it reads.
	void _refresh_shaders();
	// Brings the nodes in line with the emitter list. Does nothing if it has not changed. The new
	// list is built aside: `emitter_nodes` is never half built (it is empty meanwhile).
	void _sync_emitters();
	// How many nodes the loops over the nodes may visit: the nodes that also have an emitter in the
	// system (the list can be a step behind the system while a listener runs).
	int _node_count() const;
	void _free_emitter_nodes(const LocalVector<EmitterNode> &p_nodes);
	void _clear_emitter_nodes();
	EmitterNode _create_emitter_node(int p_index);
	// Everything but the event link, which needs every node to exist.
	void _configure_emitter_node(int p_index, EmitterNode &p_entry);
	// Whether the emitter's event link is one validation accepts: a target in range, not the
	// emitter itself, in Event mode, targeted by no other emitter and not part of a cycle. Only
	// such a link is wired: the renderer stops and clears a sub-emitter target that is emitting.
	// Both ends must also be enabled, and the target must have a shader.
	bool _is_event_link_valid(int p_index) const;
	void _update_sub_emitter(int p_index);

	// The value of a parameter of the system: the override, else the default.
	Variant _get_value(const StringName &p_name, int p_index) const;
	// Writes the parameter to the material. A parameter the system no longer has with the type
	// the shader was compiled with is written to a new material only (with the default it was
	// compiled with); a material that already has a value keeps it.
	void _write_parameter(EmitterNode &p_entry, const VFXSystem::UsedParameter &p_parameter, bool p_new);
	void _write_parameter_everywhere(const StringName &p_name);
	// Writes the operator constant to the material, as the type it was compiled with: the live value
	// while the emitter still has the operator and its input, else the snapshot's (the latest value
	// it had while the operator was there). Set only if it differs.
	void _write_constant(EmitterNode &p_entry, const VFXUsedConstant &p_constant);
	// Writes the constants that read the input to the materials of the emitter. Asks the system for
	// nothing, so it can never compile (nor re-enter this instance through `shaders_changed`).
	void _operator_constant_changed(const Ref<VFXEmitter> &p_emitter, int p_operator, const StringName &p_port);
	Variant _parameter_texture(const StringName &p_name, VFXSystem::ParameterType p_type, const Variant &p_value, bool p_live);
	void _prune_overrides();
	void _prune_parameter_textures();
	void _update_listed_parameters();
	// Warns once about `dropped_overrides`, deferred so a scene being loaded has named the node.
	void _warn_dropped_overrides();

protected:
	void _notification(int p_what);
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
	void _get_property_list(List<PropertyInfo> *p_list) const;
	bool _property_can_revert(const StringName &p_name) const;
	bool _property_get_revert(const StringName &p_name, Variant &r_property) const;
	static void _bind_methods();

public:
	void set_system(const Ref<VFXSystem> &p_system);
	Ref<VFXSystem> get_system() const;

	void set_autoplay(bool p_autoplay);
	bool is_autoplay() const;

	// 0 = a new random seed every time the particles restart.
	void set_seed(uint32_t p_seed);
	uint32_t get_seed() const;

	void set_speed_scale(double p_speed_scale);
	double get_speed_scale() const;

	void set_visibility_aabb(const AABB &p_aabb);
	AABB get_visibility_aabb() const;

	// The value is converted to the parameter's type. Setting the system default removes the
	// override, so a later change of the default shows. An unknown name and a value of the wrong
	// type are errors. Without a system the value is kept until one is set.
	void set_parameter(const StringName &p_name, const Variant &p_value);
	// The override, else the system default; null for a parameter the system does not have.
	Variant get_parameter(const StringName &p_name) const;
	void clear_parameter(const StringName &p_name);

	// Starts the timeline from 0 if it is not playing (live particles are kept).
	void play();
	// Ends emission; `finished` follows once the last particles are dead. With
	// `p_kill_particles` the particles are cleared and `finished` is emitted at once.
	void stop(bool p_kill_particles = false);
	// Clears the particles, reseeds (unless the seed is fixed) and plays from 0.
	void restart();
	// From play() until stop(), the end of a non-looping duration, or (in a system of duration 0)
	// the moment no emitter has anything left to emit.
	bool is_playing() const;
	// Moves the timeline on by `p_delta * speed_scale`. Called every frame while the timeline
	// has something ahead; public for tests.
	void advance(double p_delta);
	// The effect time in the current cycle.
	double get_time() const;

	// The node that plays the emitter; not bound, for tests and the editor.
	GPUParticles3D *get_emitter_node(int p_index) const;

#ifdef TOOLS_ENABLED
	// Called when an edit of the system drops overrides of the instance (their parameter was
	// removed, renamed or retyped to a type that does not take them) or converts them to a new
	// type: what a saved scene holds has changed. The editor marks the scene unsaved. Not bound.
	static void (*overrides_pruned_callback)(VFXInstance3D *p_instance);
#endif
	// The particles the last advance() injected for the emitter's bursts; not bound, for tests.
	int get_last_burst_count(int p_index) const;
};

/**************************************************************************/
/*  vfx_system.h                                                          */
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

#include "vfx_compiler.h"
#include "vfx_emitter.h"

#include "core/object/object_id.h"
#include "core/string/string_name.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"
#include "core/variant/typed_array.h"
#include "scene/resources/shader.h"

// A whole effect: its emitters, the parameters exposed on every instance, and the timeline
// settings; a system saves as one `.tres`. Forwards the `changed` signal of its emitters, so one
// edit emits it once.
//
// It also caches one particle Shader per emitter, shared by every instance. Any `changed` marks
// the cached shaders dirty and queues one deferred recompile of every emitter that is out of date
// or was never compiled, so a loaded system has its shaders before it first plays; a successful
// compile updates the same Shader object in place and emits `shaders_changed`, a failed one
// keeps the last good code.
class VFXSystem : public Resource {
	GDCLASS(VFXSystem, Resource);

public:
	enum ParameterType {
		PARAM_FLOAT,
		PARAM_INT,
		PARAM_BOOL,
		PARAM_VECTOR2,
		PARAM_VECTOR3,
		PARAM_COLOR,
		PARAM_TEXTURE,
		PARAM_CURVE,
		PARAM_GRADIENT,
	};

	// A parameter that the last good shader of an emitter reads, as it was at that compile. It
	// still describes the shader's uniform after the parameter is removed or retyped.
	struct UsedParameter {
		StringName name;
		ParameterType type = PARAM_FLOAT;
		Variant default_value;
	};

private:
	struct Parameter {
		StringName name;
		ParameterType type = PARAM_FLOAT;
		Variant default_value;
	};

	Vector<Ref<VFXEmitter>> emitters;
	Vector<Parameter> parameters; // In the order they were added; saved in that order.
	double duration = 0.0;
	bool loop = false;
	// Set while the system rewrites several emitters at once, so they emit `changed` once.
	bool batching = false;

	struct EmitterShader {
		Ref<Shader> shader; // Null until the first good compile, then always the same object.
		VFXCompileResult result; // Of the last good compile.
		LocalVector<UsedParameter> parameters; // Of the last good compile, in parameter order.
		PackedStringArray errors; // Of the latest compile.
		bool dirty = true;
	};
	// Keyed by emitter, not index, so moving or removing emitters never hands one emitter's
	// shader to another. An emitter has an entry once it has been compiled (at the deferred
	// recompile, or earlier when its shader is asked for).
	HashMap<ObjectID, EmitterShader> shader_cache;
	bool recompile_queued = false;
	// A lazy compile changed a shader: announce it at the queued recompile.
	bool shaders_changed_pending = false;

	void _changed();
	void _prune_shader_cache();
	// Compiles the emitter into its cache entry. Returns whether its shader changed.
	bool _compile_emitter(int p_index);
	// The emitter's up-to-date cache entry, compiling it if needed.
	EmitterShader *_get_compiled(int p_index);

	void _emitter_changed();
	// Shifts the event targets of the emitters after one was removed or moved.
	void _remove_event_targets(int p_removed, int p_old_count);
	void _remap_event_targets(int p_from, int p_to);
	void _set_emitters(const TypedArray<VFXEmitter> &p_emitters);
	TypedArray<VFXEmitter> _get_emitters() const;
	void _set_parameters(const Array &p_parameters);
	Array _get_parameters() const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_duration(double p_duration);
	double get_duration() const;

	void set_loop(bool p_loop);
	bool is_loop() const;

	// A position of -1 appends; any other position must be in `[0, emitter count]`. A null
	// emitter and one already in the system are errors. The event targets of the other emitters
	// that point at or behind the position move up by one, so they keep their emitter.
	void add_emitter(const Ref<VFXEmitter> &p_emitter, int p_position = -1);
	// The event targets of the other emitters are fixed up: one that pointed at the removed
	// emitter becomes -1, one that pointed behind it moves down by one.
	void remove_emitter(int p_index);
	// The event targets of all emitters are remapped to follow the moved emitter and the ones
	// it passed.
	void move_emitter(int p_from, int p_to);
	int get_emitter_count() const;
	Ref<VFXEmitter> get_emitter(int p_index) const;

	// Returns ERR_ALREADY_EXISTS if the name is taken and ERR_INVALID_PARAMETER if it is not an
	// identifier (letters, digits and underscores, not starting with a digit), the type is
	// unknown or the position is not -1 (append) or in `[0, parameter count]`.
	Error add_parameter(const StringName &p_name, ParameterType p_type, const Variant &p_default, int p_position = -1);
	void remove_parameter(const StringName &p_name);
	// Moves a parameter in the list (the order the Inspector of an instance shows them in).
	void move_parameter(int p_from, int p_to);
	// The default becomes get_type_default() of the new type. Bindings stay; validation reports
	// those the new type does not fit. Returns ERR_DOES_NOT_EXIST for an unknown name and
	// ERR_INVALID_PARAMETER for an unknown type. The same type does nothing.
	Error set_parameter_type(const StringName &p_name, ParameterType p_type);
	// Not checked against the type, like the default given to add_parameter().
	void set_parameter_default(const StringName &p_name, const Variant &p_default);
	// The default a parameter of the type starts with: zero, false, white, or null for a resource.
	static Variant get_type_default(ParameterType p_type);
	// Also rewrites the block bindings of every emitter. Returns ERR_DOES_NOT_EXIST for an
	// unknown name, ERR_ALREADY_EXISTS if the new name is taken and ERR_INVALID_PARAMETER if it
	// is not an identifier. Renaming to the same name does nothing.
	Error rename_parameter(const StringName &p_from, const StringName &p_to);
	int get_parameter_count() const;
	StringName get_parameter_name(int p_index) const;
	// The index of the parameter, or -1.
	int find_parameter(const StringName &p_name) const;
	ParameterType get_parameter_type(int p_index) const;
	Variant get_parameter_default(int p_index) const;

	// The longest time an effect keeps showing particles after the last one is spawned by a
	// timeline: the max over emitters of the lifetime plus that of its chain of event targets.
	double get_tail_time() const;

	// The reasons the emitter cannot be compiled, in a stable order. Empty = valid.
	PackedStringArray validate_emitter(int p_index) const;

	// The emitter's shared particle shader, compiled now if it is out of date. On a failed compile
	// it is the last good one; null if the emitter never compiled.
	Ref<Shader> get_emitter_shader(int p_index);
	// validate_emitter() followed by the compile errors of the emitter's current state.
	PackedStringArray get_emitter_errors(int p_index);
	// The parameters the last good shader of the emitter reads, in parameter order.
	LocalVector<StringName> get_emitter_used_parameters(int p_index);
	// The same with the type and default each parameter had at that compile.
	LocalVector<UsedParameter> get_emitter_parameter_snapshot(int p_index);
	// Compiles every out-of-date or never-compiled emitter now instead of at the deferred call.
	void recompile_now();
};

VARIANT_ENUM_CAST(VFXSystem::ParameterType);

/**************************************************************************/
/*  vfx_system.cpp                                                        */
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

#include "vfx_system.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

namespace {

// Where the emitter that was at `p_target` is after the emitter at `p_from` moved to `p_to`.
// Anything that is not an index of an emitter is left as it is.
int remap_moved_index(int p_target, int p_from, int p_to, int p_count) {
	if (p_target < 0 || p_target >= p_count) {
		return p_target;
	}
	if (p_target == p_from) {
		return p_to;
	}
	if (p_from < p_to && p_target > p_from && p_target <= p_to) {
		return p_target - 1;
	}
	if (p_from > p_to && p_target >= p_to && p_target < p_from) {
		return p_target + 1;
	}
	return p_target;
}

} // namespace

void VFXSystem::_emitter_changed() {
	if (!batching) {
		emit_changed();
	}
}

void VFXSystem::_notification(int p_what) {
	if (p_what == NOTIFICATION_POSTINITIALIZE) {
		// Every change, whoever emits it, makes the shaders out of date.
		connect_changed(callable_mp(this, &VFXSystem::_changed));
	}
}

void VFXSystem::_changed() {
	_prune_shader_cache();
	for (KeyValue<ObjectID, EmitterShader> &entry : shader_cache) {
		entry.value.dirty = true;
	}
	// Every emitter is compiled at the deferred recompile, whether its shader was asked for or not:
	// a loaded or built system has its shaders before an instance first plays it.
	if (!recompile_queued && !emitters.is_empty()) {
		recompile_queued = true;
		callable_mp(this, &VFXSystem::recompile_now).call_deferred();
	}
}

void VFXSystem::_prune_shader_cache() {
	LocalVector<ObjectID> removed;
	for (const KeyValue<ObjectID, EmitterShader> &entry : shader_cache) {
		bool present = false;
		for (const Ref<VFXEmitter> &emitter : emitters) {
			if (emitter->get_instance_id() == entry.key) {
				present = true;
				break;
			}
		}
		if (!present) {
			removed.push_back(entry.key);
		}
	}
	for (const ObjectID &id : removed) {
		shader_cache.erase(id);
	}
}

bool VFXSystem::_compile_emitter(int p_index) {
	EmitterShader &entry = shader_cache[emitters[p_index]->get_instance_id()];
	entry.dirty = false;
	VFXCompileResult result = VFXCompiler::compile_emitter(this, p_index);
	entry.errors = result.errors;
	if (!result.errors.is_empty()) {
		return false;
	}

	bool changed = false;
	if (entry.shader.is_null()) {
		entry.shader.instantiate();
		changed = true;
	}
	// The code goes first: a Shader only gets its RenderingServer shader once it has code, and a
	// default texture set before that is kept on the resource but never reaches the server (nor is
	// it pushed there later).
	if (entry.shader->get_code() != result.code) {
		entry.shader->set_code(result.code);
		changed = true;
	}
	// Constant textures live on the shared shader, so every instance gets them.
	for (const KeyValue<StringName, Ref<Texture2D>> &texture : entry.result.textures) {
		if (!result.textures.has(texture.key)) {
			entry.shader->set_default_texture_parameter(texture.key, Ref<Texture>());
			changed = true;
		}
	}
	for (const KeyValue<StringName, Ref<Texture2D>> &texture : result.textures) {
		const Ref<Texture2D> *old = entry.result.textures.getptr(texture.key);
		if (!old || *old != texture.value) {
			entry.shader->set_default_texture_parameter(texture.key, texture.value);
			changed = true;
		}
	}
	entry.result = result;
	entry.parameters.clear();
	for (const StringName &parameter_name : result.used_parameters) {
		const int index = find_parameter(parameter_name);
		ERR_CONTINUE(index == -1);
		UsedParameter used;
		used.name = parameter_name;
		used.type = parameters[index].type;
		used.default_value = parameters[index].default_value;
		entry.parameters.push_back(used);
	}
	return changed;
}

VFXSystem::EmitterShader *VFXSystem::_get_compiled(int p_index) {
	ERR_FAIL_INDEX_V(p_index, emitters.size(), nullptr);
	EmitterShader *entry = shader_cache.getptr(emitters[p_index]->get_instance_id());
	if (entry && !entry->dirty) {
		return entry;
	}
	// A changed entry already has a recompile queued, which announces it. A new one (asked for
	// before the queued recompile ran) is not worth announcing: nobody held its shader yet.
	if (_compile_emitter(p_index) && entry) {
		shaders_changed_pending = true;
	}
	return shader_cache.getptr(emitters[p_index]->get_instance_id());
}

Ref<Shader> VFXSystem::get_emitter_shader(int p_index) {
	const EmitterShader *entry = _get_compiled(p_index);
	return entry ? entry->shader : Ref<Shader>();
}

PackedStringArray VFXSystem::get_emitter_errors(int p_index) {
	const EmitterShader *entry = _get_compiled(p_index);
	return entry ? entry->errors : PackedStringArray();
}

LocalVector<StringName> VFXSystem::get_emitter_used_parameters(int p_index) {
	LocalVector<StringName> ret;
	const EmitterShader *entry = _get_compiled(p_index);
	if (entry) {
		ret = entry->result.used_parameters;
	}
	return ret;
}

LocalVector<VFXSystem::UsedParameter> VFXSystem::get_emitter_parameter_snapshot(int p_index) {
	LocalVector<UsedParameter> ret;
	const EmitterShader *entry = _get_compiled(p_index);
	if (entry) {
		ret = entry->parameters;
	}
	return ret;
}

void VFXSystem::recompile_now() {
	recompile_queued = false;
	_prune_shader_cache();
	bool changed = shaders_changed_pending;
	shaders_changed_pending = false;
	// In emitter order, so the compiles (and any errors they print) are deterministic. An emitter
	// that has no entry yet is compiled too.
	for (int i = 0; i < emitters.size(); i++) {
		const EmitterShader *entry = shader_cache.getptr(emitters[i]->get_instance_id());
		if (!entry || entry->dirty) {
			changed = _compile_emitter(i) || changed;
		}
	}
	if (changed) {
		emit_signal(SNAME("shaders_changed"));
	}
}

void VFXSystem::set_duration(double p_duration) {
	p_duration = MAX(p_duration, 0.0);
	if (duration == p_duration) {
		return;
	}
	duration = p_duration;
	emit_changed();
}

double VFXSystem::get_duration() const {
	return duration;
}

void VFXSystem::set_loop(bool p_loop) {
	if (loop == p_loop) {
		return;
	}
	loop = p_loop;
	emit_changed();
}

bool VFXSystem::is_loop() const {
	return loop;
}

void VFXSystem::add_emitter(const Ref<VFXEmitter> &p_emitter, int p_position) {
	ERR_FAIL_COND(p_emitter.is_null());
	ERR_FAIL_COND_MSG(emitters.has(p_emitter), "The emitter is already in this system.");
	ERR_FAIL_COND(p_position < -1 || p_position > emitters.size());

	if (p_position == -1) {
		p_position = emitters.size();
	}
	const int old_count = emitters.size();
	emitters.insert(p_position, p_emitter);
	p_emitter->connect_changed(callable_mp(this, &VFXSystem::_emitter_changed));
	// The emitters behind the new one moved up by one: their event links follow them.
	batching = true;
	for (const Ref<VFXEmitter> &emitter : emitters) {
		const int target = emitter->get_event_target();
		if (emitter != p_emitter && target >= p_position && target < old_count) {
			emitter->set_event_target(target + 1);
		}
	}
	batching = false;
	emit_changed();
}

void VFXSystem::_remove_event_targets(int p_removed, int p_old_count) {
	batching = true;
	for (const Ref<VFXEmitter> &emitter : emitters) {
		const int target = emitter->get_event_target();
		if (target == p_removed) {
			emitter->set_event_target(-1);
		} else if (target > p_removed && target < p_old_count) {
			emitter->set_event_target(target - 1);
		}
	}
	batching = false;
}

void VFXSystem::remove_emitter(int p_index) {
	ERR_FAIL_INDEX(p_index, emitters.size());
	const int old_count = emitters.size();
	emitters[p_index]->disconnect_changed(callable_mp(this, &VFXSystem::_emitter_changed));
	emitters.remove_at(p_index);
	_remove_event_targets(p_index, old_count);
	emit_changed();
}

void VFXSystem::_remap_event_targets(int p_from, int p_to) {
	batching = true;
	for (const Ref<VFXEmitter> &emitter : emitters) {
		emitter->set_event_target(remap_moved_index(emitter->get_event_target(), p_from, p_to, emitters.size()));
	}
	batching = false;
}

void VFXSystem::move_emitter(int p_from, int p_to) {
	ERR_FAIL_INDEX(p_from, emitters.size());
	ERR_FAIL_INDEX(p_to, emitters.size());
	if (p_from == p_to) {
		return;
	}
	Ref<VFXEmitter> emitter = emitters[p_from];
	emitters.remove_at(p_from);
	emitters.insert(p_to, emitter);
	_remap_event_targets(p_from, p_to);
	emit_changed();
}

int VFXSystem::get_emitter_count() const {
	return emitters.size();
}

Ref<VFXEmitter> VFXSystem::get_emitter(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, emitters.size(), Ref<VFXEmitter>());
	return emitters[p_index];
}

void VFXSystem::_set_emitters(const TypedArray<VFXEmitter> &p_emitters) {
	for (const Ref<VFXEmitter> &emitter : emitters) {
		emitter->disconnect_changed(callable_mp(this, &VFXSystem::_emitter_changed));
	}
	emitters.clear();

	for (int i = 0; i < p_emitters.size(); i++) {
		Ref<VFXEmitter> emitter = p_emitters[i];
		ERR_CONTINUE_MSG(emitter.is_null(), "An emitter cannot be null.");
		ERR_CONTINUE_MSG(emitters.has(emitter), "The emitter is already in this system.");
		emitters.push_back(emitter);
		emitter->connect_changed(callable_mp(this, &VFXSystem::_emitter_changed));
	}
	emit_changed();
}

TypedArray<VFXEmitter> VFXSystem::_get_emitters() const {
	TypedArray<VFXEmitter> ret;
	ret.resize(emitters.size());
	for (int i = 0; i < emitters.size(); i++) {
		ret[i] = emitters[i];
	}
	return ret;
}

Error VFXSystem::add_parameter(const StringName &p_name, ParameterType p_type, const Variant &p_default, int p_position) {
	ERR_FAIL_COND_V_MSG(!String(p_name).is_valid_ascii_identifier(), ERR_INVALID_PARAMETER, vformat("\"%s\" is not a valid parameter name.", p_name));
	ERR_FAIL_INDEX_V(p_type, PARAM_GRADIENT + 1, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_position < -1 || p_position > parameters.size(), ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V_MSG(find_parameter(p_name) != -1, ERR_ALREADY_EXISTS, vformat("The parameter \"%s\" already exists.", p_name));

	Parameter parameter;
	parameter.name = p_name;
	parameter.type = p_type;
	parameter.default_value = p_default;
	parameters.insert(p_position == -1 ? parameters.size() : p_position, parameter);
	emit_changed();
	return OK;
}

void VFXSystem::remove_parameter(const StringName &p_name) {
	const int index = find_parameter(p_name);
	ERR_FAIL_COND_MSG(index == -1, vformat("The parameter \"%s\" does not exist.", p_name));
	parameters.remove_at(index);
	emit_changed();
}

void VFXSystem::move_parameter(int p_from, int p_to) {
	ERR_FAIL_INDEX(p_from, parameters.size());
	ERR_FAIL_INDEX(p_to, parameters.size());
	if (p_from == p_to) {
		return;
	}
	const Parameter parameter = parameters[p_from];
	parameters.remove_at(p_from);
	parameters.insert(p_to, parameter);
	emit_changed();
}

Error VFXSystem::set_parameter_type(const StringName &p_name, ParameterType p_type) {
	const int index = find_parameter(p_name);
	ERR_FAIL_COND_V_MSG(index == -1, ERR_DOES_NOT_EXIST, vformat("The parameter \"%s\" does not exist.", p_name));
	ERR_FAIL_INDEX_V(p_type, PARAM_GRADIENT + 1, ERR_INVALID_PARAMETER);
	if (parameters[index].type == p_type) {
		return OK;
	}
	parameters.write[index].type = p_type;
	parameters.write[index].default_value = get_type_default(p_type);
	emit_changed();
	return OK;
}

void VFXSystem::set_parameter_default(const StringName &p_name, const Variant &p_default) {
	const int index = find_parameter(p_name);
	ERR_FAIL_COND_MSG(index == -1, vformat("The parameter \"%s\" does not exist.", p_name));
	const Variant &old = parameters[index].default_value;
	if (old.get_type() == p_default.get_type() && old == p_default) {
		return;
	}
	parameters.write[index].default_value = p_default;
	emit_changed();
}

Variant VFXSystem::get_type_default(ParameterType p_type) {
	switch (p_type) {
		case PARAM_FLOAT:
			return 0.0;
		case PARAM_INT:
			return 0;
		case PARAM_BOOL:
			return false;
		case PARAM_VECTOR2:
			return Vector2();
		case PARAM_VECTOR3:
			return Vector3();
		case PARAM_COLOR:
			return Color(1, 1, 1);
		default:
			return Variant();
	}
}

Error VFXSystem::rename_parameter(const StringName &p_from, const StringName &p_to) {
	const int index = find_parameter(p_from);
	ERR_FAIL_COND_V_MSG(index == -1, ERR_DOES_NOT_EXIST, vformat("The parameter \"%s\" does not exist.", p_from));
	if (p_from == p_to) {
		return OK;
	}
	ERR_FAIL_COND_V_MSG(!String(p_to).is_valid_ascii_identifier(), ERR_INVALID_PARAMETER, vformat("\"%s\" is not a valid parameter name.", p_to));
	ERR_FAIL_COND_V_MSG(find_parameter(p_to) != -1, ERR_ALREADY_EXISTS, vformat("The parameter \"%s\" already exists.", p_to));

	// The blocks and the emitters would each emit `changed`: hold them back and emit once.
	batching = true;
	parameters.write[index].name = p_to;
	for (const Ref<VFXEmitter> &emitter : emitters) {
		for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
			for (const Ref<VFXBlock> &block : emitter->get_blocks(stage)) {
				block->rename_bound_parameter(p_from, p_to);
			}
		}
	}
	batching = false;
	emit_changed();
	return OK;
}

int VFXSystem::get_parameter_count() const {
	return parameters.size();
}

StringName VFXSystem::get_parameter_name(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, parameters.size(), StringName());
	return parameters[p_index].name;
}

int VFXSystem::find_parameter(const StringName &p_name) const {
	for (int i = 0; i < parameters.size(); i++) {
		if (parameters[i].name == p_name) {
			return i;
		}
	}
	return -1;
}

VFXSystem::ParameterType VFXSystem::get_parameter_type(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, parameters.size(), PARAM_FLOAT);
	return parameters[p_index].type;
}

Variant VFXSystem::get_parameter_default(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, parameters.size(), Variant());
	return parameters[p_index].default_value;
}

void VFXSystem::_set_parameters(const Array &p_parameters) {
	parameters.clear();
	for (int i = 0; i < p_parameters.size(); i++) {
		ERR_CONTINUE_MSG(p_parameters[i].get_type() != Variant::DICTIONARY, "A parameter must be a Dictionary with \"name\", \"type\" and \"default\".");
		const Dictionary entry = p_parameters[i];
		const StringName parameter_name = entry.get("name", StringName());
		const int type = entry.get("type", PARAM_FLOAT);
		ERR_CONTINUE_MSG(!String(parameter_name).is_valid_ascii_identifier(), vformat("\"%s\" is not a valid parameter name.", parameter_name));
		ERR_CONTINUE_MSG(type < 0 || type > PARAM_GRADIENT, vformat("The parameter \"%s\" has an unknown type.", parameter_name));
		ERR_CONTINUE_MSG(find_parameter(parameter_name) != -1, vformat("The parameter \"%s\" already exists.", parameter_name));

		Parameter parameter;
		parameter.name = parameter_name;
		parameter.type = ParameterType(type);
		parameter.default_value = entry.get("default", Variant());
		parameters.push_back(parameter);
	}
	emit_changed();
}

Array VFXSystem::_get_parameters() const {
	Array ret;
	ret.resize(parameters.size());
	for (int i = 0; i < parameters.size(); i++) {
		Dictionary entry;
		entry["name"] = parameters[i].name;
		entry["type"] = int(parameters[i].type);
		entry["default"] = parameters[i].default_value;
		ret[i] = entry;
	}
	return ret;
}

double VFXSystem::get_tail_time() const {
	const int count = emitters.size();
	double tail = 0.0;
	for (int i = 0; i < count; i++) {
		// Follow the chain of event targets. A chain longer than the emitter count is a loop
		// (invalid, but loadable): stop there rather than add up forever.
		double chain = 0.0;
		int current = i;
		for (int step = 0; step < count; step++) {
			chain += emitters[current]->get_lifetime();
			const int target = emitters[current]->get_event_target();
			if (target < 0 || target >= count || target == current) {
				break;
			}
			current = target;
		}
		tail = MAX(tail, chain);
	}
	return tail;
}

PackedStringArray VFXSystem::validate_emitter(int p_index) const {
	PackedStringArray messages;
	ERR_FAIL_INDEX_V(p_index, emitters.size(), messages);
	const Ref<VFXEmitter> &emitter = emitters[p_index];
	const int count = emitters.size();

	const int target = emitter->get_event_target();
	if (target != -1) {
		if (target < 0 || target >= count) {
			messages.push_back("Event target is out of range.");
		} else if (target == p_index) {
			messages.push_back("Event target cannot be the emitter itself.");
		} else if (emitters[target]->get_spawn_mode() != VFXEmitter::SPAWN_EVENT) {
			messages.push_back("Event target must use the Event spawn mode.");
		}
	}

	int sources = 0;
	for (int i = 0; i < count; i++) {
		if (emitters[i]->get_event_target() == p_index) {
			sources++;
		}
	}
	if (sources > 1) {
		messages.push_back("Emitter is targeted by more than one emitter.");
	}
	if (emitter->get_spawn_mode() == VFXEmitter::SPAWN_EVENT && sources == 0) {
		messages.push_back("Event spawn mode needs an emitter that targets this one.");
	}

	// Blocks that are switched off generate no code, so their bindings cannot fail.
	Vector<StringName> missing;
	for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
		for (const Ref<VFXBlock> &block : emitter->get_blocks(stage)) {
			if (!block->is_enabled()) {
				continue;
			}
			for (const KeyValue<Variant, Variant> &binding : block->get_bindings()) {
				const StringName parameter = binding.value;
				if (find_parameter(parameter) == -1 && !missing.has(parameter)) {
					missing.push_back(parameter);
				}
			}
		}
	}
	for (const StringName &parameter_name : missing) {
		messages.push_back(vformat("Missing parameter: %s.", parameter_name));
	}

	if (emitter->get_output().is_null()) {
		messages.push_back("Emitter has no output.");
	}
	return messages;
}

void VFXSystem::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_duration", "duration"), &VFXSystem::set_duration);
	ClassDB::bind_method(D_METHOD("get_duration"), &VFXSystem::get_duration);
	ClassDB::bind_method(D_METHOD("set_loop", "loop"), &VFXSystem::set_loop);
	ClassDB::bind_method(D_METHOD("is_loop"), &VFXSystem::is_loop);

	ClassDB::bind_method(D_METHOD("add_emitter", "emitter", "position"), &VFXSystem::add_emitter, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("remove_emitter", "index"), &VFXSystem::remove_emitter);
	ClassDB::bind_method(D_METHOD("move_emitter", "from", "to"), &VFXSystem::move_emitter);
	ClassDB::bind_method(D_METHOD("get_emitter_count"), &VFXSystem::get_emitter_count);
	ClassDB::bind_method(D_METHOD("get_emitter", "index"), &VFXSystem::get_emitter);
	ClassDB::bind_method(D_METHOD("set_emitters", "emitters"), &VFXSystem::_set_emitters);
	ClassDB::bind_method(D_METHOD("get_emitters"), &VFXSystem::_get_emitters);

	ClassDB::bind_method(D_METHOD("add_parameter", "name", "type", "default", "position"), &VFXSystem::add_parameter, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("remove_parameter", "name"), &VFXSystem::remove_parameter);
	ClassDB::bind_method(D_METHOD("move_parameter", "from", "to"), &VFXSystem::move_parameter);
	ClassDB::bind_method(D_METHOD("set_parameter_type", "name", "type"), &VFXSystem::set_parameter_type);
	ClassDB::bind_method(D_METHOD("set_parameter_default", "name", "default"), &VFXSystem::set_parameter_default);
	ClassDB::bind_method(D_METHOD("rename_parameter", "from", "to"), &VFXSystem::rename_parameter);
	ClassDB::bind_method(D_METHOD("get_parameter_count"), &VFXSystem::get_parameter_count);
	ClassDB::bind_method(D_METHOD("get_parameter_name", "index"), &VFXSystem::get_parameter_name);
	ClassDB::bind_method(D_METHOD("find_parameter", "name"), &VFXSystem::find_parameter);
	ClassDB::bind_method(D_METHOD("get_parameter_type", "index"), &VFXSystem::get_parameter_type);
	ClassDB::bind_method(D_METHOD("get_parameter_default", "index"), &VFXSystem::get_parameter_default);
	ClassDB::bind_method(D_METHOD("set_parameters", "parameters"), &VFXSystem::_set_parameters);
	ClassDB::bind_method(D_METHOD("get_parameters"), &VFXSystem::_get_parameters);

	ClassDB::bind_method(D_METHOD("get_tail_time"), &VFXSystem::get_tail_time);
	ClassDB::bind_method(D_METHOD("validate_emitter", "index"), &VFXSystem::validate_emitter);
	ClassDB::bind_method(D_METHOD("get_emitter_shader", "index"), &VFXSystem::get_emitter_shader);
	ClassDB::bind_method(D_METHOD("get_emitter_errors", "index"), &VFXSystem::get_emitter_errors);
	ClassDB::bind_method(D_METHOD("recompile_now"), &VFXSystem::recompile_now);

	ADD_SIGNAL(MethodInfo("shaders_changed"));

	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "emitters", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("VFXEmitter")), "set_emitters", "get_emitters");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "duration", PROPERTY_HINT_RANGE, "0,600,0.01,or_greater,suffix:s"), "set_duration", "get_duration");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "loop"), "set_loop", "is_loop");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "parameters", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_parameters", "get_parameters");

	BIND_ENUM_CONSTANT(PARAM_FLOAT);
	BIND_ENUM_CONSTANT(PARAM_INT);
	BIND_ENUM_CONSTANT(PARAM_BOOL);
	BIND_ENUM_CONSTANT(PARAM_VECTOR2);
	BIND_ENUM_CONSTANT(PARAM_VECTOR3);
	BIND_ENUM_CONSTANT(PARAM_COLOR);
	BIND_ENUM_CONSTANT(PARAM_TEXTURE);
	BIND_ENUM_CONSTANT(PARAM_CURVE);
	BIND_ENUM_CONSTANT(PARAM_GRADIENT);
}

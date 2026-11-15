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
#include "core/os/thread.h"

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

Callable VFXSystem::_emitter_callable(const Ref<VFXEmitter> &p_emitter) {
	return callable_mp(this, &VFXSystem::_emitter_changed).bind(p_emitter->get_instance_id());
}

Callable VFXSystem::_emitter_constant_callable(const Ref<VFXEmitter> &p_emitter) {
	return callable_mp(this, &VFXSystem::_operator_constant_changed).bind(p_emitter->get_instance_id());
}

void VFXSystem::_connect_emitter(const Ref<VFXEmitter> &p_emitter) {
	p_emitter->connect_changed(_emitter_callable(p_emitter));
	p_emitter->connect(SNAME("operator_constant_changed"), _emitter_constant_callable(p_emitter));
}

void VFXSystem::_disconnect_emitter(const Ref<VFXEmitter> &p_emitter) {
	p_emitter->disconnect_changed(_emitter_callable(p_emitter));
	p_emitter->disconnect(SNAME("operator_constant_changed"), _emitter_constant_callable(p_emitter));
}

void VFXSystem::_operator_constant_changed(int p_operator, const StringName &p_port, ObjectID p_emitter) {
	// Neither `changed` nor a dirty mark: a constant is a shader uniform, not code.
	VFXEmitter *emitter = Object::cast_to<VFXEmitter>(ObjectDB::get_instance(p_emitter));
	if (!emitter) {
		return;
	}
	// The snapshot follows the edit, so an instance created after the operator is removed gets the
	// value the others show. Nothing is compiled.
	if (emitter->has_operator(p_operator)) {
		const Vector4 value = emitter->get_operator(p_operator)->get_input_constant(p_port);
		MutexLock lock(cache_mutex);
		EmitterShader *entry = shader_cache.getptr(p_emitter);
		if (entry) {
			for (VFXUsedConstant &constant : entry->result.constants) {
				if (constant.operator_id == p_operator && constant.port == p_port) {
					constant.value = value;
				}
			}
		}
	}
	emit_signal(SNAME("operator_constant_changed"), emitter, p_operator, p_port);
}

void VFXSystem::_emitter_changed(ObjectID p_emitter) {
	if (batching) {
		return;
	}
	_mark_emitter_dirty(p_emitter);
	// _changed() runs first among the listeners of `changed` (it connects at creation) and takes
	// the flag: the emitter is marked already. A `changed` that is held back and emitted later
	// (while the system is being loaded) finds the flag cleared and marks every emitter.
	emitter_change = true;
	emit_changed();
	emitter_change = false;
}

void VFXSystem::_notification(int p_what) {
	if (p_what == NOTIFICATION_POSTINITIALIZE) {
		// Every change, whoever emits it, makes shaders out of date.
		connect_changed(callable_mp(this, &VFXSystem::_changed));
	}
}

void VFXSystem::_changed() {
	const bool from_emitter = emitter_change;
	emitter_change = false;
	bool queue = false;
	{
		MutexLock lock(cache_mutex);
		_prune_shader_cache();
		if (!from_emitter) {
			// The system itself changed: its emitter list, parameters or timeline.
			_mark_all_dirty();
		}
		// Every emitter is compiled at the deferred recompile, whether its shader was asked for or
		// not: a loaded or built system has its shaders before an instance first plays it.
		if (!recompile_queued && !emitters.is_empty()) {
			recompile_queued = true;
			queue = true;
		}
	}
	if (queue) {
		callable_mp(this, &VFXSystem::recompile_now).call_deferred();
	}
}

void VFXSystem::_mark_all_dirty() {
	for (KeyValue<ObjectID, EmitterShader> &entry : shader_cache) {
		entry.value.dirty = true;
	}
	event_links.clear();
	for (const Ref<VFXEmitter> &emitter : emitters) {
		EventLink &link = event_links[emitter->get_instance_id()];
		link.target = emitter->get_event_target();
		link.spawn_mode = emitter->get_spawn_mode();
	}
}

void VFXSystem::_mark_emitter_dirty(ObjectID p_emitter) {
	MutexLock lock(cache_mutex);
	const EventLink *link = event_links.getptr(p_emitter);
	const VFXEmitter *emitter = Object::cast_to<VFXEmitter>(ObjectDB::get_instance(p_emitter));
	// Only the emitter's own code depends on its blocks, output and settings, but the validation
	// of every emitter depends on the event links and spawn modes of all of them.
	if (!link || !emitter || link->target != emitter->get_event_target() || link->spawn_mode != emitter->get_spawn_mode()) {
		_mark_all_dirty();
		return;
	}
	EmitterShader *entry = shader_cache.getptr(p_emitter);
	if (entry) {
		entry->dirty = true;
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
	const ObjectID emitter_id = emitters[p_index]->get_instance_id();
	EmitterShader *entry = &shader_cache[emitter_id];
	entry->dirty = false;
	const VFXCompileResult result = VFXCompiler::compile_emitter(this, p_index);
	entry->errors = result.errors;
	entry->error_entries = result.error_entries;
	if (!result.errors.is_empty()) {
		return false;
	}

	bool changed = false;
	if (entry->shader.is_null()) {
		entry->shader.instantiate();
		changed = true;
	}
	// The entry holds the new result before the Shader hears of it, so a listener of the Shader's
	// `changed` that reads the system finds the result that goes with the new code.
	const Ref<Shader> shader = entry->shader;
	const HashMap<StringName, Ref<Texture2D>> old_textures(entry->result.textures);
	entry->result = result;
	entry->parameters.clear();
	for (const StringName &parameter_name : result.used_parameters) {
		const int index = find_parameter(parameter_name);
		ERR_CONTINUE(index == -1);
		UsedParameter used;
		used.name = parameter_name;
		used.type = parameters[index].type;
		used.default_value = parameters[index].default_value;
		entry->parameters.push_back(used);
	}

	// Each setter below emits the Shader's `changed`. Its listeners may read the system, not edit it
	// (see `cache_mutex`); one that does anyway can remove this emitter, which erases the entry (and
	// so the Shader may get a new entry or none). The rest of the update is then left out: nothing
	// here touches the entry after a setter, and the compile stops once the Shader is not the
	// emitter's any more.
	const auto still_cached = [&]() {
		const EmitterShader *current = shader_cache.getptr(emitter_id);
		return current && current->shader == shader;
	};
	// The code goes first: a Shader only gets its RenderingServer shader once it has code, and a
	// default texture set before that is kept on the resource but never reaches the server (nor is
	// it pushed there later).
	if (shader->get_code() != result.code) {
		shader->set_code(result.code);
		changed = true;
		if (!still_cached()) {
			return changed;
		}
	}
	// Constant textures live on the shared shader, so every instance gets them.
	for (const KeyValue<StringName, Ref<Texture2D>> &texture : old_textures) {
		if (!result.textures.has(texture.key)) {
			shader->set_default_texture_parameter(texture.key, Ref<Texture>());
			changed = true;
			if (!still_cached()) {
				return changed;
			}
		}
	}
	for (const KeyValue<StringName, Ref<Texture2D>> &texture : result.textures) {
		const Ref<Texture2D> *old = old_textures.getptr(texture.key);
		if (!old || *old != texture.value) {
			shader->set_default_texture_parameter(texture.key, texture.value);
			changed = true;
			if (!still_cached()) {
				return changed;
			}
		}
	}
	return changed;
}

VFXSystem::EmitterShader *VFXSystem::_get_compiled(int p_index, bool &r_announce) {
	ERR_FAIL_INDEX_V(p_index, emitters.size(), nullptr);
	// By identity: a listener of the cached Shader may change the emitter list while it compiles.
	const ObjectID emitter_id = emitters[p_index]->get_instance_id();
	EmitterShader *entry = shader_cache.getptr(emitter_id);
	if (entry && !entry->dirty) {
		return entry;
	}
	// A new entry (asked for before the queued recompile ran) is not worth announcing: nobody
	// held its shader yet.
	if (_compile_emitter(p_index) && entry) {
		r_announce = true;
	}
	return shader_cache.getptr(emitter_id);
}

void VFXSystem::_announce(bool p_announce) {
	if (!p_announce) {
		return;
	}
	// The listeners (instances in the scene, the editor) live on the main thread.
	if (Thread::is_main_thread()) {
		emit_signal(SNAME("shaders_changed"));
		return;
	}
	// A shader that changed has a recompile queued (marking it dirty queued one), which announces
	// it on the thread that edited the system.
	MutexLock lock(cache_mutex);
	shaders_changed_pending = true;
}

Ref<Shader> VFXSystem::get_emitter_shader(int p_index) {
	Ref<Shader> ret;
	bool announce = false;
	{
		MutexLock lock(cache_mutex);
		const EmitterShader *entry = _get_compiled(p_index, announce);
		if (entry) {
			ret = entry->shader;
		}
	}
	_announce(announce);
	return ret;
}

PackedStringArray VFXSystem::get_emitter_errors(int p_index) {
	PackedStringArray ret;
	bool announce = false;
	{
		MutexLock lock(cache_mutex);
		const EmitterShader *entry = _get_compiled(p_index, announce);
		if (entry) {
			ret = entry->errors;
		}
	}
	_announce(announce);
	return ret;
}

LocalVector<VFXCompileError> VFXSystem::get_emitter_error_entries(int p_index) {
	LocalVector<VFXCompileError> ret;
	bool announce = false;
	{
		MutexLock lock(cache_mutex);
		const EmitterShader *entry = _get_compiled(p_index, announce);
		if (entry) {
			ret = entry->error_entries;
		}
	}
	_announce(announce);
	return ret;
}

LocalVector<StringName> VFXSystem::get_emitter_used_parameters(int p_index) {
	LocalVector<StringName> ret;
	bool announce = false;
	{
		MutexLock lock(cache_mutex);
		const EmitterShader *entry = _get_compiled(p_index, announce);
		if (entry) {
			ret = entry->result.used_parameters;
		}
	}
	_announce(announce);
	return ret;
}

LocalVector<VFXSystem::UsedParameter> VFXSystem::get_emitter_parameter_snapshot(int p_index) {
	LocalVector<UsedParameter> ret;
	bool announce = false;
	{
		MutexLock lock(cache_mutex);
		const EmitterShader *entry = _get_compiled(p_index, announce);
		if (entry) {
			ret = entry->parameters;
		}
	}
	_announce(announce);
	return ret;
}

LocalVector<VFXUsedConstant> VFXSystem::get_emitter_constant_snapshot(int p_index) {
	LocalVector<VFXUsedConstant> ret;
	bool announce = false;
	{
		MutexLock lock(cache_mutex);
		const EmitterShader *entry = _get_compiled(p_index, announce);
		if (entry) {
			ret = entry->result.constants;
		}
	}
	_announce(announce);
	return ret;
}

LocalVector<VFXUsedConstant> VFXSystem::peek_emitter_constant_snapshot(int p_index) const {
	LocalVector<VFXUsedConstant> ret;
	ERR_FAIL_INDEX_V(p_index, emitters.size(), ret);
	MutexLock lock(cache_mutex);
	const EmitterShader *entry = shader_cache.getptr(emitters[p_index]->get_instance_id());
	if (entry) {
		ret = entry->result.constants;
	}
	return ret;
}

void VFXSystem::recompile_now() {
	bool changed = false;
	{
		MutexLock lock(cache_mutex);
		recompile_queued = false;
		_prune_shader_cache();
		changed = shaders_changed_pending;
		shaders_changed_pending = false;
		// In emitter order, so the compiles (and any errors they print) are deterministic. An
		// emitter that has no entry yet is compiled too.
		for (int i = 0; i < emitters.size(); i++) {
			const EmitterShader *entry = shader_cache.getptr(emitters[i]->get_instance_id());
			if (!entry || entry->dirty) {
				changed = _compile_emitter(i) || changed;
			}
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
	_connect_emitter(p_emitter);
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
	_disconnect_emitter(emitters[p_index]);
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
		_disconnect_emitter(emitter);
	}
	emitters.clear();

	for (int i = 0; i < p_emitters.size(); i++) {
		Ref<VFXEmitter> emitter = p_emitters[i];
		if (emitter.is_null()) {
			// The empty entry the Inspector's "Add Element" makes: dropped, without an error.
			continue;
		}
		ERR_CONTINUE_MSG(emitters.has(emitter), "The emitter is already in this system.");
		emitters.push_back(emitter);
		_connect_emitter(emitter);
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
		for (const int id : emitter->get_operator_ids()) {
			emitter->get_operator(id)->rename_parameter(p_from, p_to);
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
	for (const VFXCompileError &entry : validate_emitter_entries(p_index)) {
		messages.push_back(entry.message);
	}
	return messages;
}

LocalVector<VFXCompileError> VFXSystem::validate_emitter_entries(int p_index) const {
	LocalVector<VFXCompileError> entries;
	ERR_FAIL_INDEX_V(p_index, emitters.size(), entries);
	const Ref<VFXEmitter> &emitter = emitters[p_index];
	const int count = emitters.size();
	const auto add = [&](const String &p_message, VFXCompileError::Source p_source) {
		VFXCompileError entry;
		entry.message = p_message;
		entry.source = p_source;
		entries.push_back(entry);
	};

	const int target = emitter->get_event_target();
	if (target != -1) {
		if (target < 0 || target >= count) {
			add("Event target is out of range.", VFXCompileError::SOURCE_EMITTER);
		} else if (target == p_index) {
			add("Event target cannot be the emitter itself.", VFXCompileError::SOURCE_EMITTER);
		} else if (emitters[target]->get_spawn_mode() != VFXEmitter::SPAWN_EVENT) {
			add("Event target must use the Event spawn mode.", VFXCompileError::SOURCE_EMITTER);
		}
	}
	// Event emitters in a cycle only spawn when another of them does: none ever starts.
	if (is_in_event_cycle(p_index)) {
		add("Event links form a cycle.", VFXCompileError::SOURCE_EMITTER);
	}

	// An emitter that targets itself is not a source of its own (that link is never made).
	int sources = 0;
	for (int i = 0; i < count; i++) {
		if (i != p_index && emitters[i]->get_event_target() == p_index) {
			sources++;
		}
	}
	if (sources > 1) {
		add("Emitter is targeted by more than one emitter.", VFXCompileError::SOURCE_EMITTER);
	}
	if (emitter->get_spawn_mode() == VFXEmitter::SPAWN_EVENT && sources == 0) {
		add("Event spawn mode needs an emitter that targets this one.", VFXCompileError::SOURCE_EMITTER);
	}

	// Blocks that are switched off generate no code, so their bindings cannot fail. A missing
	// parameter is reported once, about every block bound to it.
	LocalVector<StringName> missing;
	LocalVector<LocalVector<VFXCompileError::Block>> missing_blocks;
	for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
		const Vector<Ref<VFXBlock>> &blocks = emitter->get_blocks(stage);
		for (int i = 0; i < blocks.size(); i++) {
			const Ref<VFXBlock> &block = blocks[i];
			if (!block->is_enabled()) {
				continue;
			}
			for (const KeyValue<Variant, Variant> &binding : block->get_bindings()) {
				// A linked property reads an operator, not its parameter.
				if (block->is_linked(binding.key)) {
					continue;
				}
				const StringName parameter = binding.value;
				if (find_parameter(parameter) != -1) {
					continue;
				}
				int64_t slot = missing.find(parameter);
				if (slot == -1) {
					slot = missing.size();
					missing.push_back(parameter);
					missing_blocks.push_back(LocalVector<VFXCompileError::Block>());
				}
				LocalVector<VFXCompileError::Block> &sources_of = missing_blocks[slot];
				if (sources_of.is_empty() || sources_of[sources_of.size() - 1].block != block->get_instance_id() || sources_of[sources_of.size() - 1].stage != stage) {
					VFXCompileError::Block source;
					source.stage = stage;
					source.index = i;
					source.block = block->get_instance_id();
					sources_of.push_back(source);
				}
			}
		}
	}
	for (uint32_t i = 0; i < missing.size(); i++) {
		add(vformat("Missing parameter: %s.", missing[i]), VFXCompileError::SOURCE_BLOCKS);
		entries[entries.size() - 1].blocks = missing_blocks[i];
	}

	if (emitter->get_output().is_null()) {
		add("Emitter has no output.", VFXCompileError::SOURCE_OUTPUT);
	}
	return entries;
}

bool VFXSystem::is_in_event_cycle(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, emitters.size(), false);
	const int count = emitters.size();
	int current = p_index;
	// A path that has not come back after visiting every emitter is caught in another cycle.
	for (int step = 0; step < count; step++) {
		const int target = emitters[current]->get_event_target();
		if (target < 0 || target >= count || target == current || emitters[target]->get_spawn_mode() != VFXEmitter::SPAWN_EVENT) {
			return false;
		}
		if (target == p_index) {
			return true;
		}
		current = target;
	}
	return false;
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
	ADD_SIGNAL(MethodInfo("operator_constant_changed", PropertyInfo(Variant::OBJECT, "emitter", PROPERTY_HINT_RESOURCE_TYPE, "VFXEmitter"), PropertyInfo(Variant::INT, "operator_id"), PropertyInfo(Variant::STRING_NAME, "port")));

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

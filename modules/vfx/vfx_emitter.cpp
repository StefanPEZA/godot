/**************************************************************************/
/*  vfx_emitter.cpp                                                       */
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

#include "vfx_emitter.h"

#include "core/object/callable_mp.h"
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

} // namespace

void VFXEmitter::_child_changed() {
	emit_changed();
}

void VFXEmitter::_operator_constant_changed(const StringName &p_port, ObjectID p_operator) {
	const VFXOperator *changed_operator = Object::cast_to<VFXOperator>(ObjectDB::get_instance(p_operator));
	if (!changed_operator) {
		return;
	}
	for (const KeyValue<int, Ref<VFXOperator>> &entry : operators) {
		if (entry.value.ptr() == changed_operator) {
			emit_signal(SNAME("operator_constant_changed"), entry.key, p_port);
			return;
		}
	}
}

Callable VFXEmitter::_operator_constant_callable(const Ref<VFXOperator> &p_operator) {
	return callable_mp(this, &VFXEmitter::_operator_constant_changed).bind(p_operator->get_instance_id());
}

void VFXEmitter::_connect_operator(const Ref<VFXOperator> &p_operator) {
	p_operator->connect_changed(callable_mp(this, &VFXEmitter::_child_changed));
	p_operator->connect(SNAME("constant_changed"), _operator_constant_callable(p_operator));
}

void VFXEmitter::_disconnect_operator(const Ref<VFXOperator> &p_operator) {
	p_operator->disconnect_changed(callable_mp(this, &VFXEmitter::_child_changed));
	p_operator->disconnect(SNAME("constant_changed"), _operator_constant_callable(p_operator));
}

int VFXEmitter::add_operator(const Ref<VFXOperator> &p_operator, int p_id) {
	ERR_FAIL_COND_V(p_operator.is_null(), -1);
	ERR_FAIL_COND_V_MSG(find_operator(p_operator) != -1, -1, "The operator is already in this emitter.");
	ERR_FAIL_COND_V_MSG(p_id != -1 && p_id < 1, -1, "An operator id must be 1 or more.");
	ERR_FAIL_COND_V_MSG(p_id != -1 && operators.has(p_id), -1, vformat("There is already an operator with the id %d.", p_id));

	const int id = p_id == -1 ? next_operator_id : p_id;
	operators.insert(id, p_operator);
	next_operator_id = MAX(next_operator_id, id + 1);
	_connect_operator(p_operator);
	emit_changed();
	return id;
}

void VFXEmitter::remove_operator(int p_id) {
	RBMap<int, Ref<VFXOperator>>::Element *element = operators.find(p_id);
	ERR_FAIL_NULL_MSG(element, vformat("There is no operator with the id %d.", p_id));
	_disconnect_operator(element->get());
	operators.erase(element);
	emit_changed();
}

Ref<VFXOperator> VFXEmitter::get_operator(int p_id) const {
	const RBMap<int, Ref<VFXOperator>>::Element *element = operators.find(p_id);
	return element ? element->get() : Ref<VFXOperator>();
}

bool VFXEmitter::has_operator(int p_id) const {
	return operators.has(p_id);
}

int VFXEmitter::find_operator(const Ref<VFXOperator> &p_operator) const {
	if (p_operator.is_null()) {
		return -1;
	}
	for (const KeyValue<int, Ref<VFXOperator>> &entry : operators) {
		if (entry.value == p_operator) {
			return entry.key;
		}
	}
	return -1;
}

PackedInt32Array VFXEmitter::get_operator_ids() const {
	PackedInt32Array ids;
	for (const KeyValue<int, Ref<VFXOperator>> &entry : operators) {
		ids.push_back(entry.key);
	}
	return ids;
}

void VFXEmitter::set_operators(const Dictionary &p_operators) {
	for (const KeyValue<int, Ref<VFXOperator>> &entry : operators) {
		_disconnect_operator(entry.value);
	}
	operators.clear();

	for (const KeyValue<Variant, Variant> &entry : p_operators) {
		ERR_CONTINUE_MSG(entry.key.get_type() != Variant::INT || int(entry.key) < 1, "An operator id must be an integer of 1 or more.");
		const Ref<VFXOperator> op = entry.value;
		ERR_CONTINUE_MSG(op.is_null(), vformat("The entry %d is not an operator.", int(entry.key)));
		ERR_CONTINUE_MSG(find_operator(op) != -1, "The operator is already in this emitter.");
		const int id = entry.key;
		operators.insert(id, op);
		next_operator_id = MAX(next_operator_id, id + 1);
		_connect_operator(op);
	}
	emit_changed();
}

Dictionary VFXEmitter::get_operators() const {
	Dictionary ret;
	for (const KeyValue<int, Ref<VFXOperator>> &entry : operators) {
		ret[entry.key] = entry.value;
	}
	return ret;
}

void VFXEmitter::set_next_operator_id(int p_id) {
	const int largest = operators.is_empty() ? 0 : operators.back()->key();
	next_operator_id = MAX(p_id, largest + 1);
}

int VFXEmitter::get_next_operator_id() const {
	return next_operator_id;
}

void VFXEmitter::set_emitter_name(const String &p_name) {
	if (assign(emitter_name, p_name)) {
		emit_changed();
	}
}

String VFXEmitter::get_emitter_name() const {
	return emitter_name;
}

void VFXEmitter::set_enabled(bool p_enabled) {
	if (assign(enabled, p_enabled)) {
		emit_changed();
	}
}

bool VFXEmitter::is_enabled() const {
	return enabled;
}

void VFXEmitter::set_capacity(int p_capacity) {
	if (assign(capacity, MAX(p_capacity, MIN_CAPACITY))) {
		emit_changed();
	}
}

int VFXEmitter::get_capacity() const {
	return capacity;
}

void VFXEmitter::set_lifetime(double p_lifetime) {
	if (assign(lifetime, MAX(p_lifetime, MIN_LIFETIME))) {
		emit_changed();
	}
}

double VFXEmitter::get_lifetime() const {
	return lifetime;
}

void VFXEmitter::set_local_coords(bool p_local_coords) {
	if (assign(local_coords, p_local_coords)) {
		emit_changed();
	}
}

bool VFXEmitter::is_local_coords() const {
	return local_coords;
}

void VFXEmitter::set_start_delay(double p_start_delay) {
	if (assign(start_delay, MAX(p_start_delay, 0.0))) {
		emit_changed();
	}
}

double VFXEmitter::get_start_delay() const {
	return start_delay;
}

void VFXEmitter::set_duration(double p_duration) {
	if (assign(duration, MAX(p_duration, 0.0))) {
		emit_changed();
	}
}

double VFXEmitter::get_duration() const {
	return duration;
}

void VFXEmitter::set_spawn_mode(SpawnMode p_mode) {
	ERR_FAIL_INDEX(p_mode, 3);
	if (assign(spawn_mode, p_mode)) {
		emit_changed();
	}
}

VFXEmitter::SpawnMode VFXEmitter::get_spawn_mode() const {
	return spawn_mode;
}

void VFXEmitter::set_rate(double p_rate) {
	if (assign(rate, MAX(p_rate, 0.0))) {
		emit_changed();
	}
}

double VFXEmitter::get_rate() const {
	return rate;
}

void VFXEmitter::_sort_bursts() {
	// Stable: bursts of the same time keep the order of the list. Lists are short.
	sorted_bursts.clear();
	for (int i = 0; i < bursts.size(); i++) {
		uint32_t position = sorted_bursts.size();
		while (position > 0 && bursts[sorted_bursts[position - 1]].time > bursts[i].time) {
			position--;
		}
		sorted_bursts.insert(position, i);
	}
}

void VFXEmitter::_bursts_changed(bool p_count_changed) {
	_sort_bursts();
	if (p_count_changed) {
		// The Inspector lists one entry per burst.
		notify_property_list_changed();
	}
	emit_changed();
}

int VFXEmitter::add_burst(double p_time, int p_count) {
	Burst burst;
	burst.time = MAX(p_time, 0.0);
	burst.count = MAX(p_count, 1);
	// After the last burst that is not later, so a sorted list stays sorted and the new burst
	// comes after every burst of the same time.
	int index = bursts.size();
	while (index > 0 && bursts[index - 1].time > burst.time) {
		index--;
	}
	bursts.insert(index, burst);
	_bursts_changed(true);
	return sorted_bursts.find(index);
}

void VFXEmitter::remove_burst(int p_index) {
	ERR_FAIL_INDEX(p_index, int(sorted_bursts.size()));
	bursts.remove_at(sorted_bursts[p_index]);
	_bursts_changed(true);
}

int VFXEmitter::get_burst_count() const {
	return bursts.size();
}

void VFXEmitter::set_burst_count(int p_count) {
	p_count = MAX(p_count, 0);
	if (p_count == bursts.size()) {
		return;
	}
	// New entries are default-constructed bursts.
	bursts.resize(p_count);
	_bursts_changed(true);
}

double VFXEmitter::get_burst_time(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, int(sorted_bursts.size()), 0.0);
	return bursts[sorted_bursts[p_index]].time;
}

int VFXEmitter::get_burst_amount(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, int(sorted_bursts.size()), 0);
	return bursts[sorted_bursts[p_index]].count;
}

int VFXEmitter::get_burst_particles_in_range(double p_from_exclusive, double p_to_inclusive) const {
	int total = 0;
	for (const Burst &burst : bursts) {
		if (burst.time > p_from_exclusive && burst.time <= p_to_inclusive) {
			total += burst.count;
		}
	}
	return total;
}

void VFXEmitter::set_bursts(const Array &p_bursts) {
	const int old_count = bursts.size();
	bursts.clear();
	for (int i = 0; i < p_bursts.size(); i++) {
		ERR_CONTINUE_MSG(p_bursts[i].get_type() != Variant::DICTIONARY, "A burst must be a Dictionary with \"time\" and \"count\".");
		const Dictionary entry = p_bursts[i];
		Burst burst;
		burst.time = MAX(double(entry.get("time", 0.0)), 0.0);
		burst.count = MAX(int(entry.get("count", 1)), 1);
		bursts.push_back(burst);
	}
	_bursts_changed(bursts.size() != old_count);
}

bool VFXEmitter::_parse_burst_property(const StringName &p_name, int &r_index, bool &r_time) const {
	const String property = p_name;
	if (!property.begins_with(BURST_PREFIX)) {
		return false;
	}
	const int slash = property.find_char('/');
	if (slash == -1) {
		return false;
	}
	const String index = property.substr(BURST_PREFIX_LENGTH, slash - BURST_PREFIX_LENGTH);
	const String field = property.substr(slash + 1);
	if (!index.is_valid_int() || (field != "time" && field != "count")) {
		return false;
	}
	r_index = index.to_int();
	r_time = field == "time";
	return r_index >= 0 && r_index < bursts.size();
}

bool VFXEmitter::_set(const StringName &p_name, const Variant &p_value) {
	int index = 0;
	bool time = false;
	if (!_parse_burst_property(p_name, index, time)) {
		return false;
	}
	// The list keeps its order: editing a time does not move the burst under the cursor, and the
	// Inspector's undo finds it where it was.
	Burst &burst = bursts.write[index];
	if (time) {
		const double value = MAX(double(p_value), 0.0);
		if (burst.time != value) {
			burst.time = value;
			_bursts_changed(false);
		}
	} else {
		const int value = MAX(int(p_value), 1);
		if (burst.count != value) {
			burst.count = value;
			_bursts_changed(false);
		}
	}
	return true;
}

bool VFXEmitter::_get(const StringName &p_name, Variant &r_ret) const {
	int index = 0;
	bool time = false;
	if (!_parse_burst_property(p_name, index, time)) {
		return false;
	}
	if (time) {
		r_ret = bursts[index].time;
	} else {
		r_ret = bursts[index].count;
	}
	return true;
}

void VFXEmitter::_get_property_list(List<PropertyInfo> *p_list) const {
	// The entries of the "Bursts" array of the Inspector (see `burst_count`). Not saved: `bursts`
	// is the saved form.
	for (int i = 0; i < bursts.size(); i++) {
		const String prefix = BURST_PREFIX + itos(i) + "/";
		p_list->push_back(PropertyInfo(Variant::FLOAT, prefix + "time", PROPERTY_HINT_RANGE, "0,600,0.01,or_greater,suffix:s", PROPERTY_USAGE_EDITOR));
		p_list->push_back(PropertyInfo(Variant::INT, prefix + "count", PROPERTY_HINT_RANGE, "1,10000,1,or_greater", PROPERTY_USAGE_EDITOR));
	}
}

Array VFXEmitter::get_bursts() const {
	Array ret;
	ret.resize(bursts.size());
	for (int i = 0; i < bursts.size(); i++) {
		Dictionary entry;
		entry["time"] = bursts[i].time;
		entry["count"] = bursts[i].count;
		ret[i] = entry;
	}
	return ret;
}

Vector<Ref<VFXBlock>> &VFXEmitter::_get_blocks(VFXBlock::Stage p_stage) {
	return p_stage == VFXBlock::STAGE_INIT ? init_blocks : update_blocks;
}

const Vector<Ref<VFXBlock>> &VFXEmitter::get_blocks(VFXBlock::Stage p_stage) const {
	return p_stage == VFXBlock::STAGE_INIT ? init_blocks : update_blocks;
}

bool VFXEmitter::_has_block(const Ref<VFXBlock> &p_block) const {
	return init_blocks.has(p_block) || update_blocks.has(p_block);
}

bool VFXEmitter::add_block(VFXBlock::Stage p_stage, const Ref<VFXBlock> &p_block, int p_position) {
	ERR_FAIL_COND_V(p_stage != VFXBlock::STAGE_INIT && p_stage != VFXBlock::STAGE_UPDATE, false);
	ERR_FAIL_COND_V(p_block.is_null(), false);
	if (!(p_block->get_supported_stages() & p_stage)) {
		return false;
	}
	ERR_FAIL_COND_V_MSG(_has_block(p_block), false, "The block is already in this emitter.");
	Vector<Ref<VFXBlock>> &blocks = _get_blocks(p_stage);
	ERR_FAIL_COND_V(p_position < -1 || p_position > blocks.size(), false);

	if (p_position == -1) {
		p_position = blocks.size();
	}
	blocks.insert(p_position, p_block);
	p_block->connect_changed(callable_mp(this, &VFXEmitter::_child_changed));
	emit_changed();
	return true;
}

void VFXEmitter::remove_block(VFXBlock::Stage p_stage, int p_index) {
	ERR_FAIL_COND(p_stage != VFXBlock::STAGE_INIT && p_stage != VFXBlock::STAGE_UPDATE);
	Vector<Ref<VFXBlock>> &blocks = _get_blocks(p_stage);
	ERR_FAIL_INDEX(p_index, blocks.size());
	blocks[p_index]->disconnect_changed(callable_mp(this, &VFXEmitter::_child_changed));
	blocks.remove_at(p_index);
	emit_changed();
}

void VFXEmitter::move_block(VFXBlock::Stage p_stage, int p_from, int p_to) {
	ERR_FAIL_COND(p_stage != VFXBlock::STAGE_INIT && p_stage != VFXBlock::STAGE_UPDATE);
	Vector<Ref<VFXBlock>> &blocks = _get_blocks(p_stage);
	ERR_FAIL_INDEX(p_from, blocks.size());
	ERR_FAIL_INDEX(p_to, blocks.size());
	if (p_from == p_to) {
		return;
	}
	Ref<VFXBlock> block = blocks[p_from];
	blocks.remove_at(p_from);
	blocks.insert(p_to, block);
	emit_changed();
}

void VFXEmitter::_set_blocks(VFXBlock::Stage p_stage, const TypedArray<VFXBlock> &p_blocks) {
	Vector<Ref<VFXBlock>> &blocks = _get_blocks(p_stage);
	for (const Ref<VFXBlock> &block : blocks) {
		block->disconnect_changed(callable_mp(this, &VFXEmitter::_child_changed));
	}
	blocks.clear();

	for (int i = 0; i < p_blocks.size(); i++) {
		Ref<VFXBlock> block = p_blocks[i];
		if (block.is_null()) {
			// The empty entry the Inspector's "Add Element" makes: dropped, without an error.
			continue;
		}
		ERR_CONTINUE_MSG(!(block->get_supported_stages() & p_stage), vformat("The block \"%s\" does not support this stage.", block->get_block_name()));
		ERR_CONTINUE_MSG(_has_block(block), "The block is already in this emitter.");
		blocks.push_back(block);
		block->connect_changed(callable_mp(this, &VFXEmitter::_child_changed));
	}
	emit_changed();
}

TypedArray<VFXBlock> VFXEmitter::_get_block_array(VFXBlock::Stage p_stage) const {
	const Vector<Ref<VFXBlock>> &blocks = get_blocks(p_stage);
	TypedArray<VFXBlock> ret;
	ret.resize(blocks.size());
	for (int i = 0; i < blocks.size(); i++) {
		ret[i] = blocks[i];
	}
	return ret;
}

void VFXEmitter::set_init_blocks(const TypedArray<VFXBlock> &p_blocks) {
	_set_blocks(VFXBlock::STAGE_INIT, p_blocks);
}

TypedArray<VFXBlock> VFXEmitter::get_init_blocks() const {
	return _get_block_array(VFXBlock::STAGE_INIT);
}

void VFXEmitter::set_update_blocks(const TypedArray<VFXBlock> &p_blocks) {
	_set_blocks(VFXBlock::STAGE_UPDATE, p_blocks);
}

TypedArray<VFXBlock> VFXEmitter::get_update_blocks() const {
	return _get_block_array(VFXBlock::STAGE_UPDATE);
}

void VFXEmitter::set_output(const Ref<VFXOutput> &p_output) {
	if (output == p_output) {
		return;
	}
	if (output.is_valid()) {
		output->disconnect_changed(callable_mp(this, &VFXEmitter::_child_changed));
	}
	output = p_output;
	if (output.is_valid()) {
		output->connect_changed(callable_mp(this, &VFXEmitter::_child_changed));
	}
	emit_changed();
}

Ref<VFXOutput> VFXEmitter::get_output() const {
	return output;
}

void VFXEmitter::set_event_target(int p_target) {
	if (assign(event_target, p_target)) {
		emit_changed();
	}
}

int VFXEmitter::get_event_target() const {
	return event_target;
}

void VFXEmitter::set_event_trigger(EventTrigger p_trigger) {
	ERR_FAIL_INDEX(p_trigger, 3);
	if (assign(event_trigger, p_trigger)) {
		emit_changed();
	}
}

VFXEmitter::EventTrigger VFXEmitter::get_event_trigger() const {
	return event_trigger;
}

void VFXEmitter::set_event_count(int p_count) {
	if (assign(event_count, MAX(p_count, MIN_EVENT_COUNT))) {
		emit_changed();
	}
}

int VFXEmitter::get_event_count() const {
	return event_count;
}

void VFXEmitter::set_event_interval(double p_interval) {
	if (assign(event_interval, MAX(p_interval, MIN_EVENT_INTERVAL))) {
		emit_changed();
	}
}

double VFXEmitter::get_event_interval() const {
	return event_interval;
}

void VFXEmitter::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_emitter_name", "name"), &VFXEmitter::set_emitter_name);
	ClassDB::bind_method(D_METHOD("get_emitter_name"), &VFXEmitter::get_emitter_name);
	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &VFXEmitter::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &VFXEmitter::is_enabled);
	ClassDB::bind_method(D_METHOD("set_capacity", "capacity"), &VFXEmitter::set_capacity);
	ClassDB::bind_method(D_METHOD("get_capacity"), &VFXEmitter::get_capacity);
	ClassDB::bind_method(D_METHOD("set_lifetime", "lifetime"), &VFXEmitter::set_lifetime);
	ClassDB::bind_method(D_METHOD("get_lifetime"), &VFXEmitter::get_lifetime);
	ClassDB::bind_method(D_METHOD("set_local_coords", "local_coords"), &VFXEmitter::set_local_coords);
	ClassDB::bind_method(D_METHOD("is_local_coords"), &VFXEmitter::is_local_coords);
	ClassDB::bind_method(D_METHOD("set_start_delay", "start_delay"), &VFXEmitter::set_start_delay);
	ClassDB::bind_method(D_METHOD("get_start_delay"), &VFXEmitter::get_start_delay);
	ClassDB::bind_method(D_METHOD("set_duration", "duration"), &VFXEmitter::set_duration);
	ClassDB::bind_method(D_METHOD("get_duration"), &VFXEmitter::get_duration);
	ClassDB::bind_method(D_METHOD("set_spawn_mode", "spawn_mode"), &VFXEmitter::set_spawn_mode);
	ClassDB::bind_method(D_METHOD("get_spawn_mode"), &VFXEmitter::get_spawn_mode);
	ClassDB::bind_method(D_METHOD("set_rate", "rate"), &VFXEmitter::set_rate);
	ClassDB::bind_method(D_METHOD("get_rate"), &VFXEmitter::get_rate);

	ClassDB::bind_method(D_METHOD("add_burst", "time", "count"), &VFXEmitter::add_burst);
	ClassDB::bind_method(D_METHOD("remove_burst", "index"), &VFXEmitter::remove_burst);
	ClassDB::bind_method(D_METHOD("get_burst_count"), &VFXEmitter::get_burst_count);
	ClassDB::bind_method(D_METHOD("set_burst_count", "count"), &VFXEmitter::set_burst_count);
	ClassDB::bind_method(D_METHOD("get_burst_time", "index"), &VFXEmitter::get_burst_time);
	ClassDB::bind_method(D_METHOD("get_burst_amount", "index"), &VFXEmitter::get_burst_amount);
	ClassDB::bind_method(D_METHOD("get_burst_particles_in_range", "from_exclusive", "to_inclusive"), &VFXEmitter::get_burst_particles_in_range);
	ClassDB::bind_method(D_METHOD("set_bursts", "bursts"), &VFXEmitter::set_bursts);
	ClassDB::bind_method(D_METHOD("get_bursts"), &VFXEmitter::get_bursts);

	ClassDB::bind_method(D_METHOD("add_block", "stage", "block", "position"), &VFXEmitter::add_block, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("remove_block", "stage", "index"), &VFXEmitter::remove_block);
	ClassDB::bind_method(D_METHOD("move_block", "stage", "from", "to"), &VFXEmitter::move_block);
	ClassDB::bind_method(D_METHOD("set_init_blocks", "blocks"), &VFXEmitter::set_init_blocks);
	ClassDB::bind_method(D_METHOD("get_init_blocks"), &VFXEmitter::get_init_blocks);
	ClassDB::bind_method(D_METHOD("set_update_blocks", "blocks"), &VFXEmitter::set_update_blocks);
	ClassDB::bind_method(D_METHOD("get_update_blocks"), &VFXEmitter::get_update_blocks);

	ClassDB::bind_method(D_METHOD("add_operator", "operator", "id"), &VFXEmitter::add_operator, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("remove_operator", "id"), &VFXEmitter::remove_operator);
	ClassDB::bind_method(D_METHOD("get_operator", "id"), &VFXEmitter::get_operator);
	ClassDB::bind_method(D_METHOD("has_operator", "id"), &VFXEmitter::has_operator);
	ClassDB::bind_method(D_METHOD("find_operator", "operator"), &VFXEmitter::find_operator);
	ClassDB::bind_method(D_METHOD("get_operator_ids"), &VFXEmitter::get_operator_ids);
	ClassDB::bind_method(D_METHOD("set_operators", "operators"), &VFXEmitter::set_operators);
	ClassDB::bind_method(D_METHOD("get_operators"), &VFXEmitter::get_operators);
	ClassDB::bind_method(D_METHOD("set_next_operator_id", "id"), &VFXEmitter::set_next_operator_id);
	ClassDB::bind_method(D_METHOD("get_next_operator_id"), &VFXEmitter::get_next_operator_id);

	ClassDB::bind_method(D_METHOD("set_output", "output"), &VFXEmitter::set_output);
	ClassDB::bind_method(D_METHOD("get_output"), &VFXEmitter::get_output);

	ClassDB::bind_method(D_METHOD("set_event_target", "target"), &VFXEmitter::set_event_target);
	ClassDB::bind_method(D_METHOD("get_event_target"), &VFXEmitter::get_event_target);
	ClassDB::bind_method(D_METHOD("set_event_trigger", "trigger"), &VFXEmitter::set_event_trigger);
	ClassDB::bind_method(D_METHOD("get_event_trigger"), &VFXEmitter::get_event_trigger);
	ClassDB::bind_method(D_METHOD("set_event_count", "count"), &VFXEmitter::set_event_count);
	ClassDB::bind_method(D_METHOD("get_event_count"), &VFXEmitter::get_event_count);
	ClassDB::bind_method(D_METHOD("set_event_interval", "interval"), &VFXEmitter::set_event_interval);
	ClassDB::bind_method(D_METHOD("get_event_interval"), &VFXEmitter::get_event_interval);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "emitter_name"), "set_emitter_name", "get_emitter_name");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "capacity", PROPERTY_HINT_RANGE, "1,100000,1,or_greater"), "set_capacity", "get_capacity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lifetime", PROPERTY_HINT_RANGE, "0.01,600,0.01,or_greater,suffix:s"), "set_lifetime", "get_lifetime");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "local_coords"), "set_local_coords", "is_local_coords");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "start_delay", PROPERTY_HINT_RANGE, "0,600,0.01,or_greater,suffix:s"), "set_start_delay", "get_start_delay");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "duration", PROPERTY_HINT_RANGE, "0,600,0.01,or_greater,suffix:s"), "set_duration", "get_duration");

	ADD_GROUP("Spawn", "");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "spawn_mode", PROPERTY_HINT_ENUM, "Rate,Burst,Event"), "set_spawn_mode", "get_spawn_mode");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rate", PROPERTY_HINT_RANGE, "0,10000,0.01,or_greater,suffix:/s"), "set_rate", "get_rate");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "bursts", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_bursts", "get_bursts");
	// Edited in the Inspector as an array of `burst_<n>/time` and `burst_<n>/count`, with undo.
	ADD_ARRAY_COUNT_WITH_USAGE_FLAGS("Bursts", "burst_count", "set_burst_count", "get_burst_count", BURST_PREFIX, PROPERTY_USAGE_EDITOR);

	ADD_GROUP("Blocks", "");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "init_blocks", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("VFXBlock")), "set_init_blocks", "get_init_blocks");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "update_blocks", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("VFXBlock")), "set_update_blocks", "get_update_blocks");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "output", PROPERTY_HINT_RESOURCE_TYPE, "VFXOutput"), "set_output", "get_output");
	// The operators the blocks link to, by id; edited in the graph, not the Inspector.
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "operators", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_operators", "get_operators");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "next_operator_id", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_next_operator_id", "get_next_operator_id");

	ADD_SIGNAL(MethodInfo("operator_constant_changed", PropertyInfo(Variant::INT, "operator_id"), PropertyInfo(Variant::STRING_NAME, "port")));

	ADD_GROUP("Events", "event_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "event_target", PROPERTY_HINT_RANGE, "-1,64,1,or_greater"), "set_event_target", "get_event_target");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "event_trigger", PROPERTY_HINT_ENUM, "On Death,On Collision,Interval"), "set_event_trigger", "get_event_trigger");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "event_count", PROPERTY_HINT_RANGE, "1,1000,1,or_greater"), "set_event_count", "get_event_count");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "event_interval", PROPERTY_HINT_RANGE, "0.01,60,0.01,or_greater,suffix:s"), "set_event_interval", "get_event_interval");

	BIND_ENUM_CONSTANT(SPAWN_RATE);
	BIND_ENUM_CONSTANT(SPAWN_BURST);
	BIND_ENUM_CONSTANT(SPAWN_EVENT);

	BIND_ENUM_CONSTANT(EVENT_ON_DEATH);
	BIND_ENUM_CONSTANT(EVENT_ON_COLLISION);
	BIND_ENUM_CONSTANT(EVENT_INTERVAL);
}

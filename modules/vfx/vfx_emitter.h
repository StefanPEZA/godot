/**************************************************************************/
/*  vfx_emitter.h                                                         */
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

#include "vfx_block.h"
#include "vfx_operator.h"
#include "vfx_output.h"

#include "core/object/object_id.h"
#include "core/templates/local_vector.h"
#include "core/templates/rb_map.h"
#include "core/templates/vector.h"
#include "core/variant/typed_array.h"

// One particle stream of an effect: spawn settings, the init and update block lists, the
// operators the blocks can link to and the output. Forwards the `changed` signal of its blocks,
// operators and output, and emits it once per edit of its own. An edit of an operator's constant
// is forwarded as `operator_constant_changed(operator_id, port)` instead, and is not a `changed`.
class VFXEmitter : public Resource {
	GDCLASS(VFXEmitter, Resource);

public:
	enum SpawnMode {
		SPAWN_RATE,
		SPAWN_BURST,
		SPAWN_EVENT,
	};

	enum EventTrigger {
		EVENT_ON_DEATH,
		EVENT_ON_COLLISION,
		EVENT_INTERVAL,
	};

private:
	// What a burst added in the Inspector starts as.
	struct Burst {
		double time = 0.0;
		int count = 10;
	};

	static constexpr const char *BURST_PREFIX = "burst_";
	static constexpr int BURST_PREFIX_LENGTH = 6;

	String emitter_name;
	bool enabled = true;
	int capacity = 256;
	double lifetime = 1.0;
	bool local_coords = false;
	double start_delay = 0.0;
	double duration = 0.0;
	SpawnMode spawn_mode = SPAWN_RATE;
	double rate = 16.0;
	// In the order of the list (the Inspector's and the saved one), which editing a time does not
	// change. The burst API sees them through `sorted_bursts`.
	Vector<Burst> bursts;
	LocalVector<int> sorted_bursts; // Indices into `bursts`, by time; equal times in list order.
	Vector<Ref<VFXBlock>> init_blocks;
	Vector<Ref<VFXBlock>> update_blocks;
	Ref<VFXOutput> output;
	int event_target = -1;
	EventTrigger event_trigger = EVENT_ON_DEATH;
	int event_count = 1;
	double event_interval = 0.1;
	// By id, so iteration is in ascending id order.
	RBMap<int, Ref<VFXOperator>> operators;
	int next_operator_id = 1;

	void _child_changed();
	void _operator_constant_changed(const StringName &p_port, ObjectID p_operator);
	Callable _operator_constant_callable(const Ref<VFXOperator> &p_operator);
	void _connect_operator(const Ref<VFXOperator> &p_operator);
	void _disconnect_operator(const Ref<VFXOperator> &p_operator);
	void _sort_bursts();
	// Re-sorts, refreshes the Inspector's list if the count changed, and emits `changed`.
	void _bursts_changed(bool p_count_changed);
	// Parses `burst_<n>/time` or `burst_<n>/count` with n a burst of the list.
	bool _parse_burst_property(const StringName &p_name, int &r_index, bool &r_time) const;
	Vector<Ref<VFXBlock>> &_get_blocks(VFXBlock::Stage p_stage);
	bool _has_block(const Ref<VFXBlock> &p_block) const;
	void _set_blocks(VFXBlock::Stage p_stage, const TypedArray<VFXBlock> &p_blocks);
	TypedArray<VFXBlock> _get_block_array(VFXBlock::Stage p_stage) const;

protected:
	static void _bind_methods();
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
	void _get_property_list(List<PropertyInfo> *p_list) const;

public:
	static constexpr int MIN_CAPACITY = 1;
	static constexpr double MIN_LIFETIME = 0.01;
	static constexpr int MIN_EVENT_COUNT = 1;
	static constexpr double MIN_EVENT_INTERVAL = 0.01;

	void set_emitter_name(const String &p_name);
	String get_emitter_name() const;

	void set_enabled(bool p_enabled);
	bool is_enabled() const;

	void set_capacity(int p_capacity);
	int get_capacity() const;

	void set_lifetime(double p_lifetime);
	double get_lifetime() const;

	void set_local_coords(bool p_local_coords);
	bool is_local_coords() const;

	void set_start_delay(double p_start_delay);
	double get_start_delay() const;

	// 0 = the duration of the system.
	void set_duration(double p_duration);
	double get_duration() const;

	void set_spawn_mode(SpawnMode p_mode);
	SpawnMode get_spawn_mode() const;

	void set_rate(double p_rate);
	double get_rate() const;

	// The burst API indexes the bursts sorted by time. Returns the sorted index of the new burst;
	// among bursts of the same time it goes last. The time is clamped to >= 0 and the count to
	// >= 1. In a list that is sorted (as one built only by add_burst() is) it is also inserted
	// at that index.
	int add_burst(double p_time, int p_count);
	void remove_burst(int p_index);
	int get_burst_count() const;
	// Appends default bursts (time 0, 10 particles) or drops the last ones of the list; the
	// Inspector's "Bursts" array.
	void set_burst_count(int p_count);
	double get_burst_time(int p_index) const;
	int get_burst_amount(int p_index) const;
	// The sum of the counts of the bursts with `p_from_exclusive < time <= p_to_inclusive`.
	int get_burst_particles_in_range(double p_from_exclusive, double p_to_inclusive) const;
	// Array of { "time": float, "count": int } in list order; the saved form of the burst list.
	void set_bursts(const Array &p_bursts);
	Array get_bursts() const;

	// A position of -1 appends. Returns false, changing nothing, if the block does not support
	// the stage. A null block, one already in this emitter (either list) and a position outside
	// `[0, size]` are errors.
	bool add_block(VFXBlock::Stage p_stage, const Ref<VFXBlock> &p_block, int p_position = -1);
	void remove_block(VFXBlock::Stage p_stage, int p_index);
	void move_block(VFXBlock::Stage p_stage, int p_from, int p_to);
	// Null entries (the Inspector's "Add Element" makes one) are skipped; repeated and unsupported
	// ones are skipped with an error.
	void set_init_blocks(const TypedArray<VFXBlock> &p_blocks);
	TypedArray<VFXBlock> get_init_blocks() const;
	void set_update_blocks(const TypedArray<VFXBlock> &p_blocks);
	TypedArray<VFXBlock> get_update_blocks() const;
	// Direct access for the compiler and the instance; does not refcount per call.
	const Vector<Ref<VFXBlock>> &get_blocks(VFXBlock::Stage p_stage) const;

	// Ids start at 1 and are never reused. Returns the id, or -1 with an error for a null operator,
	// one already in this emitter, an id below 1 or one in use. The default id is the next one; an
	// explicit id at or past it moves the next id to id + 1.
	int add_operator(const Ref<VFXOperator> &p_operator, int p_id = -1);
	// Does not touch the links (of blocks and other operators) that point at it.
	void remove_operator(int p_id);
	// Null if there is none with the id.
	Ref<VFXOperator> get_operator(int p_id) const;
	bool has_operator(int p_id) const;
	// The id of the operator in this emitter, or -1.
	int find_operator(const Ref<VFXOperator> &p_operator) const;
	// In ascending order.
	PackedInt32Array get_operator_ids() const;
	// Id -> operator, ascending; the saved form. Entries that are not an id >= 1 mapped to an
	// operator that is not already in the emitter are skipped with an error. Raises the next id
	// past the largest id.
	void set_operators(const Dictionary &p_operators);
	Dictionary get_operators() const;
	// Never below the largest id + 1.
	void set_next_operator_id(int p_id);
	int get_next_operator_id() const;

	void set_output(const Ref<VFXOutput> &p_output);
	Ref<VFXOutput> get_output() const;

	// The index of the emitter in the system that this emitter's events spawn particles in, or
	// -1. Kept in step by VFXSystem when emitters are removed or moved.
	void set_event_target(int p_target);
	int get_event_target() const;

	void set_event_trigger(EventTrigger p_trigger);
	EventTrigger get_event_trigger() const;

	void set_event_count(int p_count);
	int get_event_count() const;

	void set_event_interval(double p_interval);
	double get_event_interval() const;
};

VARIANT_ENUM_CAST(VFXEmitter::SpawnMode);
VARIANT_ENUM_CAST(VFXEmitter::EventTrigger);

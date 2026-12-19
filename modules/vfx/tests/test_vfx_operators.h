/**************************************************************************/
/*  test_vfx_operators.h                                                  */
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

#include "../vfx_operator.h"
#include "../vfx_operators_input.h"
#include "../vfx_operators_math.h"
#include "../vfx_operators_sampling.h"
#include "test_vfx.h"

#include "core/templates/hash_map.h"
#include "core/templates/hashfuncs.h"

#ifdef TOOLS_ENABLED
#include "../editor/vfx_binding_inspector.h"
#include "../editor/vfx_graph.h"
#include "../editor/vfx_graph_operators.h"
#include "../editor/vfx_operator_menu.h"
#include "../editor/vfx_parameter_panel.h"

#include "scene/gui/button.h"
#include "scene/gui/graph_node.h"
#include "scene/gui/label.h"
#include "scene/gui/popup_menu.h"
#include "scene/scene_string_names.h"
#endif

namespace TestVFXOperators {

using namespace TestVFX;

// The system whose generated source the operators must never change: an emitter without
// operators compiles to the very source phase 1 produced.
static Ref<VFXSystem> make_golden_system() {
	Ref<VFXSystem> system;
	system.instantiate();
	system->add_parameter("speed", VFXSystem::PARAM_FLOAT, 2.0);

	Ref<VFXEmitter> source = make_emitter(VFXEmitter::SPAWN_RATE, 2.0);
	Ref<VFXOutputBillboard> source_output;
	source_output.instantiate();
	source->set_output(source_output);

	Ref<VFXBlockPositionShape> shape;
	shape.instantiate();
	shape->set_shape(VFXBlockPositionShape::SHAPE_SPHERE);
	Ref<VFXBlockVelocity> velocity;
	velocity.instantiate();
	velocity->set_mode(VFXBlockVelocity::MODE_CONE);
	velocity->bind_property("speed_max", "speed");
	Ref<VFXBlockLifetime> lifetime;
	lifetime.instantiate();
	Ref<VFXBlockSize> size;
	size.instantiate();
	Ref<VFXBlockColor> color;
	color.instantiate();
	Ref<VFXBlockRotation> rotation;
	rotation.instantiate();
	source->add_block(VFXBlock::STAGE_INIT, shape);
	source->add_block(VFXBlock::STAGE_INIT, velocity);
	source->add_block(VFXBlock::STAGE_INIT, lifetime);
	source->add_block(VFXBlock::STAGE_INIT, size);
	source->add_block(VFXBlock::STAGE_INIT, color);
	source->add_block(VFXBlock::STAGE_INIT, rotation);

	Ref<VFXBlockForce> force;
	force.instantiate();
	Ref<VFXBlockDrag> drag;
	drag.instantiate();
	Ref<VFXBlockTurbulence> turbulence;
	turbulence.instantiate();
	Ref<VFXBlockAttract> attract;
	attract.instantiate();
	Ref<VFXBlockColorOverLife> color_over_life;
	color_over_life.instantiate();
	color_over_life->set_gradient(make_gradient());
	Ref<VFXBlockSizeOverLife> size_over_life;
	size_over_life.instantiate();
	size_over_life->set_curve(make_curve());
	Ref<VFXBlockAngularVelocity> angular_velocity;
	angular_velocity.instantiate();
	Ref<VFXBlockOrientAlongVelocity> orient;
	orient.instantiate();
	Ref<VFXBlockCollide> collide;
	collide.instantiate();
	collide->set_response(VFXBlockCollide::RESPONSE_BOUNCE);
	Ref<VFXBlockSetAttribute> heat;
	heat.instantiate();
	heat->set_attribute_name("heat");
	heat->set_type(VFXBlockSetAttribute::TYPE_VECTOR3);
	heat->set_value(Vector3(1, 2, 3));
	Ref<VFXBlockCustomCode> custom;
	custom.instantiate();
	custom->set_code("COLOR.a *= 0.5;");
	source->add_block(VFXBlock::STAGE_UPDATE, force);
	source->add_block(VFXBlock::STAGE_UPDATE, drag);
	source->add_block(VFXBlock::STAGE_UPDATE, turbulence);
	source->add_block(VFXBlock::STAGE_UPDATE, attract);
	source->add_block(VFXBlock::STAGE_UPDATE, color_over_life);
	source->add_block(VFXBlock::STAGE_UPDATE, size_over_life);
	source->add_block(VFXBlock::STAGE_UPDATE, angular_velocity);
	source->add_block(VFXBlock::STAGE_UPDATE, orient);
	source->add_block(VFXBlock::STAGE_UPDATE, collide);
	source->add_block(VFXBlock::STAGE_UPDATE, heat);
	source->add_block(VFXBlock::STAGE_UPDATE, custom);

	source->set_event_trigger(VFXEmitter::EVENT_ON_DEATH);
	source->set_event_count(3);
	source->set_event_target(1);

	Ref<VFXEmitter> sub = make_emitter(VFXEmitter::SPAWN_EVENT, 1.0);
	Ref<VFXOutputBillboard> sub_output;
	sub_output.instantiate();
	sub->set_output(sub_output);
	Ref<VFXBlockForce> sub_force;
	sub_force.instantiate();
	sub->add_block(VFXBlock::STAGE_UPDATE, sub_force);

	system->add_emitter(source);
	system->add_emitter(sub);
	return system;
}

TEST_CASE("[SceneTree][VFX] Operators: phase 1 source is unchanged") {
	// Earlier tests (e.g. the logger test) may have removed the user data directory.
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir());
	const String path = OS::get_singleton()->get_user_data_dir().path_join("vfx_golden.tres");
	Ref<VFXSystem> loaded;
	String saved;
	{
		Ref<VFXSystem> system = make_golden_system();
		const Error save_error = ResourceSaver::save(system, path);
		CHECK(save_error == OK);
		if (save_error == OK) {
			saved = FileAccess::get_file_as_string(path);
			loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		}
	}
	// Everything the test reads is in memory now: the file goes before any check can return.
	if (FileAccess::exists(path)) {
		CHECK(DirAccess::remove_absolute(path) == OK);
	}
	VFX_REQUIRE(loaded.is_valid());
	VFX_REQUIRE(loaded->get_emitter_count() == 2);

	// Recorded from the phase 1 compiler. A change here means an emitter without operators no
	// longer compiles to the source it did.
	const char *expected[2] = {
		"fdda3f62ced3441885f2b7720a8d4861f947f5e9c2a6d1f658f601254fc6a0f7",
		"bb0350ad9917d3e70b2f4ce05bf86d8618efc9436cf6156f2fc11e0c15d1c94f",
	};
	for (int i = 0; i < 2; i++) {
		const VFXCompileResult result = VFXCompiler::compile(loaded, i);
		CHECK(result.errors.is_empty());
		const String hash = result.code.sha256_text();
		CHECK(hash == String(expected[i]));
		if (hash != String(expected[i])) {
			MESSAGE("Emitter ", i, " hash ", hash, "\n", result.code);
		}
	}

	CHECK(!saved.is_empty());
	CHECK(!saved.contains("links ="));
	CHECK(!saved.contains("operators ="));
}

// Not registered with ClassDB, like TestBlock. Its ports are whatever the test puts in `inputs`
// and `outputs`; each output is the first input converted to the output's type, or the
// parameter `parameter` when it is set.
class TestOperator : public VFXOperator {
	GDCLASS(TestOperator, VFXOperator);

public:
	LocalVector<Port> inputs;
	LocalVector<Port> outputs;
	uint32_t stages = VFXBlock::STAGE_INIT | VFXBlock::STAGE_UPDATE;
	StringName parameter;
	// How many times the operator was generated, and the id the builder gave it the last time.
	mutable int generate_count = 0;
	mutable int generated_as = -1;
	// Reads every input, all Float, as their sum instead of the first one.
	bool sum_inputs = false;
	// Each output is the source as it is, not converted to the output's type.
	bool bare = false;

	virtual String get_operator_name() const override { return "Test Operator"; }
	virtual void get_input_ports(LocalVector<Port> &r_ports) const override { r_ports = inputs; }
	virtual void get_output_ports(LocalVector<Port> &r_ports) const override { r_ports = outputs; }
	virtual uint32_t get_supported_stages() const override { return stages; }
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const override {
		generate_count++;
		generated_as = p_builder.get_operator_id();
		String source = "0.0";
		if (parameter != StringName()) {
			source = p_builder.parameter_uniform(parameter);
			if (source.is_empty()) {
				source = "0.0";
			}
		} else if (sum_inputs && !p_inputs.is_empty()) {
			source = "(";
			for (uint32_t i = 0; i < p_inputs.size(); i++) {
				source += (i > 0 ? " + " : "") + p_inputs[i];
			}
			source += ")";
		} else if (!inputs.is_empty() && !p_inputs.is_empty()) {
			source = inputs[0].type == PORT_FLOAT ? p_inputs[0] : p_inputs[0] + ".x";
		}
		for (const Port &output : outputs) {
			r_outputs.push_back(bare ? source : get_glsl_type(output.type) + "(" + source + ")");
		}
	}
	virtual bool rename_parameter(const StringName &p_from, const StringName &p_to) override {
		if (parameter != p_from) {
			return false;
		}
		parameter = p_to;
		emit_changed();
		return true;
	}
};

// One Float input `a` (default 0.5) and one Float output `result`.
static Ref<TestOperator> make_test_operator() {
	Ref<TestOperator> op;
	op.instantiate();
	VFXOperator::Port input;
	input.name = "a";
	input.type = VFXOperator::PORT_FLOAT;
	input.default_value = Vector4(0.5, 0, 0, 0);
	op->inputs.push_back(input);
	VFXOperator::Port output;
	output.name = "result";
	output.type = VFXOperator::PORT_FLOAT;
	op->outputs.push_back(output);
	return op;
}

TEST_CASE("[VFX] Operators: constants keep four components and emit only constant_changed") {
	Ref<TestOperator> op = make_test_operator();
	SIGNAL_WATCH(op.ptr(), "constant_changed");
	SIGNAL_WATCH(op.ptr(), "changed");

	CHECK(op->get_input_constant("a") == Vector4(0.5, 0, 0, 0));
	op->set_input_constant("a", Vector4(1, 2, 3, 4));
	SIGNAL_CHECK("constant_changed", { { StringName("a") } });
	SIGNAL_CHECK_FALSE("changed");
	CHECK(op->get_input_constant("a") == Vector4(1, 2, 3, 4));

	// The same value again is not an edit.
	op->set_input_constant("a", Vector4(1, 2, 3, 4));
	SIGNAL_CHECK_FALSE("constant_changed");
	SIGNAL_CHECK_FALSE("changed");

	// A port the operator does not have has no constant.
	CHECK(op->get_input_constant("b") == Vector4());

	// Changing the type of the port and back loses nothing.
	op->inputs[0].type = VFXOperator::PORT_VECTOR3;
	CHECK(op->get_input_constant("a") == Vector4(1, 2, 3, 4));
	op->inputs[0].type = VFXOperator::PORT_FLOAT;
	CHECK(op->get_input_constant("a") == Vector4(1, 2, 3, 4));

	// The Inspector property is typed by the port and writes only the components it shows.
	CHECK(op->get("inputs/a") == Variant(1.0));
	op->set("inputs/a", 7.0);
	CHECK(op->get_input_constant("a") == Vector4(7, 2, 3, 4));
	SIGNAL_CHECK("constant_changed", { { StringName("a") } });
	SIGNAL_CHECK_FALSE("changed");
	op->inputs[0].type = VFXOperator::PORT_VECTOR2;
	op->set("inputs/a", Vector2(5, 6));
	CHECK(op->get_input_constant("a") == Vector4(5, 6, 3, 4));
	op->inputs[0].type = VFXOperator::PORT_COLOR;
	CHECK(op->get("inputs/a") == Variant(Color(5, 6, 3, 4)));

	// An unset constant is the default of the port.
	Ref<TestOperator> fresh = make_test_operator();
	CHECK(fresh->get_input_constant("a") == Vector4(0.5, 0, 0, 0));

	// The saved form keeps the insertion order.
	Ref<TestOperator> two = make_test_operator();
	VFXOperator::Port second;
	second.name = "b";
	two->inputs.push_back(second);
	two->set_input_constant("b", Vector4(1, 1, 1, 1));
	two->set_input_constant("a", Vector4(2, 2, 2, 2));
	const Array keys = two->get_constants().keys();
	VFX_REQUIRE(keys.size() == 2);
	CHECK(StringName(keys[0]) == StringName("b"));
	CHECK(StringName(keys[1]) == StringName("a"));
	Ref<TestOperator> copy = make_test_operator();
	copy->set_constants(two->get_constants());
	CHECK(copy->get_input_constant("a") == Vector4(2, 2, 2, 2));
	CHECK(copy->get_input_constant("b") == Vector4(1, 1, 1, 1));

	SIGNAL_UNWATCH(op.ptr(), "constant_changed");
	SIGNAL_UNWATCH(op.ptr(), "changed");
}

TEST_CASE("[VFX] Operators: inputs revert to the port default") {
	Ref<VFXOperatorBinary> binary;
	binary.instantiate();
	CHECK(binary->property_can_revert("inputs/b"));
	CHECK(binary->property_get_revert("inputs/b") == Variant(1.0));
	// `a` defaults to 0.
	CHECK(binary->property_can_revert("inputs/a"));
	CHECK(binary->property_get_revert("inputs/a") == Variant(0.0));
	binary->set_type(VFXOperator::PORT_VECTOR3);
	CHECK(binary->property_get_revert("inputs/b") == Variant(Vector3(1, 1, 1)));

	// A linked input shows no constant to revert.
	binary->set_input_link("a", 3, "result");
	CHECK_FALSE(binary->property_can_revert("inputs/a"));
	CHECK(binary->property_can_revert("inputs/b"));
	binary->clear_input_link("a");
	CHECK(binary->property_can_revert("inputs/a"));

	// A required input has no constant either, nor does a port or a property that is not one.
	Ref<VFXOperatorUnary> unary;
	unary.instantiate();
	CHECK_FALSE(unary->property_can_revert("inputs/x"));
	CHECK_FALSE(binary->property_can_revert("inputs/zz"));
	CHECK_FALSE(binary->property_can_revert("operation"));
	CHECK_FALSE(binary->property_can_revert("inputs/"));

	Ref<VFXOperatorCompose> compose;
	compose.instantiate();
	compose->set_type(VFXOperator::PORT_VECTOR4);
	CHECK(compose->property_can_revert("inputs/w"));
	CHECK(compose->property_get_revert("inputs/w") == Variant(1.0));

	// Reverting is a set of the default, so it is an edit of the constant only.
	binary->set("inputs/b", Vector3(5, 6, 7));
	binary->set("inputs/b", binary->property_get_revert("inputs/b"));
	CHECK(binary->get("inputs/b") == Variant(Vector3(1, 1, 1)));
}

TEST_CASE("[VFX] Operators: links on operators and blocks") {
	Ref<TestOperator> op = make_test_operator();
	SIGNAL_WATCH(op.ptr(), "changed");
	SIGNAL_WATCH(op.ptr(), "constant_changed");
	CHECK(is_shown(op.ptr(), "inputs/a"));

	op->set_input_link("a", 3, "result");
	SIGNAL_CHECK("changed", { {} });
	SIGNAL_CHECK_FALSE("constant_changed");
	int id = 0;
	StringName output;
	CHECK(op->get_input_link("a", id, output));
	CHECK(id == 3);
	CHECK(output == StringName("result"));
	CHECK(!op->get_input_link("b", id, output));
	CHECK(!is_shown(op.ptr(), "inputs/a"));
	// The constant stays saved while the input is linked.
	CHECK(op->get_input_constant("a") == Vector4(0.5, 0, 0, 0));

	op->clear_input_link("a");
	SIGNAL_CHECK("changed", { {} });
	CHECK(!op->get_input_link("a", id, output));
	CHECK(is_shown(op.ptr(), "inputs/a"));
	// Clearing what is not linked is not an edit.
	op->clear_input_link("a");
	SIGNAL_CHECK_FALSE("changed");

	// A required port has no constant to show.
	op->inputs[0].required = true;
	CHECK(!is_shown(op.ptr(), "inputs/a"));
	op->inputs[0].required = false;

	// Entries that are not a valid link are skipped.
	Dictionary links;
	links["a"] = Array({ 2, StringName("result") });
	links["bad_id"] = Array({ 0, StringName("result") });
	links["bad_output"] = Array({ 4, StringName() });
	ERR_PRINT_OFF;
	op->set_links(links);
	ERR_PRINT_ON;
	CHECK(op->get_links().size() == 1);
	CHECK(op->get_input_link("a", id, output));
	CHECK(id == 2);
	CHECK(!op->get_input_link("bad_id", id, output));
	CHECK(!op->get_input_link("bad_output", id, output));

	// The watcher keys its records by signal name only: the operator is done.
	SIGNAL_UNWATCH(op.ptr(), "changed");
	SIGNAL_UNWATCH(op.ptr(), "constant_changed");
	SIGNAL_DISCARD("changed");

	// Blocks keep links in the order they were made.
	Ref<TestBlock> block = make_block();
	SIGNAL_WATCH(block.ptr(), "changed");
	CHECK(!block->is_linked("amount"));
	block->link_property("amount", 2, "result");
	SIGNAL_CHECK("changed", { {} });
	CHECK(block->is_linked("amount"));
	CHECK(block->get_link("amount", id, output));
	CHECK(id == 2);
	CHECK(output == StringName("result"));
	block->link_property("zeta", 5, "out");
	block->link_property("alpha", 6, "out");
	const Array keys = block->get_links().keys();
	VFX_REQUIRE(keys.size() == 3);
	CHECK(StringName(keys[0]) == StringName("amount"));
	CHECK(StringName(keys[1]) == StringName("zeta"));
	CHECK(StringName(keys[2]) == StringName("alpha"));
	SIGNAL_DISCARD("changed");
	block->unlink_property("zeta");
	SIGNAL_CHECK("changed", { {} });
	CHECK(!block->is_linked("zeta"));
	block->unlink_property("zeta");
	SIGNAL_CHECK_FALSE("changed");
	CHECK(is_stored(block.ptr(), "links"));

	// A linked property stays visible although the block does not use it.
	Ref<VFXBlockPositionShape> shape;
	shape.instantiate();
	shape->set_shape(VFXBlockPositionShape::SHAPE_POINT);
	CHECK(!is_shown(shape.ptr(), "radius"));
	shape->link_property("radius", 1, "result");
	CHECK(is_shown(shape.ptr(), "radius"));
	shape->unlink_property("radius");
	CHECK(!is_shown(shape.ptr(), "radius"));

	SIGNAL_UNWATCH(block.ptr(), "changed");
}

// A TestOperator with its ports from the start, registered by the tests that save and load it.
class RoundTripOperator : public TestOperator {
	GDCLASS(RoundTripOperator, TestOperator);

public:
	RoundTripOperator() {
		VFXOperator::Port input;
		input.name = "a";
		input.type = VFXOperator::PORT_FLOAT;
		input.default_value = Vector4(0.5, 0, 0, 0);
		inputs.push_back(input);
		VFXOperator::Port output;
		output.name = "result";
		output.type = VFXOperator::PORT_FLOAT;
		outputs.push_back(output);
	}
};

// What SIGNAL_CHECK expects for one operator_constant_changed of the port `a` of the system.
static Array forwarded(const Ref<VFXEmitter> &p_emitter, int p_id) {
	Array args;
	args.push_back(p_emitter);
	args.push_back(p_id);
	args.push_back(StringName("a"));
	Array ret;
	ret.push_back(args);
	return ret;
}

TEST_CASE("[VFX] Operators: emitter ids") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> emitter = make_emitter();
	system->add_emitter(emitter);

	CHECK(emitter->get_next_operator_id() == 1);
	Ref<TestOperator> first = make_test_operator();
	Ref<TestOperator> second = make_test_operator();
	Ref<TestOperator> third = make_test_operator();
	CHECK(emitter->add_operator(first) == 1);
	CHECK(emitter->add_operator(second) == 2);
	CHECK(emitter->add_operator(third) == 3);
	CHECK(emitter->get_operator(2) == second);
	CHECK(emitter->find_operator(third) == 3);
	CHECK(emitter->has_operator(1));
	CHECK(!emitter->has_operator(4));
	CHECK(emitter->get_operator(4).is_null());

	// Ids are never reused.
	emitter->remove_operator(3);
	CHECK(emitter->find_operator(third) == -1);
	Ref<TestOperator> fourth = make_test_operator();
	CHECK(emitter->add_operator(fourth) == 4);
	CHECK(emitter->get_next_operator_id() == 5);

	// An id in use, a bad id, a null operator and an operator that is already in are errors.
	Ref<TestOperator> extra = make_test_operator();
	ERR_PRINT_OFF;
	CHECK(emitter->add_operator(extra, 2) == -1);
	CHECK(emitter->add_operator(extra, 0) == -1);
	CHECK(emitter->add_operator(extra, -5) == -1);
	CHECK(emitter->add_operator(Ref<VFXOperator>()) == -1);
	CHECK(emitter->add_operator(first) == -1);
	CHECK(emitter->add_operator(first, 9) == -1);
	ERR_PRINT_ON;
	CHECK(emitter->find_operator(extra) == -1);
	CHECK(emitter->get_next_operator_id() == 5);

	// An explicit id that is free is allowed, even a lower one once its holder is gone.
	emitter->remove_operator(2);
	CHECK(emitter->add_operator(extra, 2) == 2);
	CHECK(emitter->get_next_operator_id() == 5);
	const PackedInt32Array ids = emitter->get_operator_ids();
	VFX_REQUIRE(ids.size() == 3);
	CHECK(ids[0] == 1);
	CHECK(ids[1] == 2);
	CHECK(ids[2] == 4);

	// An explicit id past the next one moves it.
	Ref<TestOperator> far = make_test_operator();
	CHECK(emitter->add_operator(far, 10) == 10);
	CHECK(emitter->get_next_operator_id() == 11);
	emitter->remove_operator(10);
	CHECK(emitter->get_next_operator_id() == 11);

	// The next id is never below the largest id + 1.
	emitter->set_next_operator_id(1);
	CHECK(emitter->get_next_operator_id() == 5);
	emitter->set_next_operator_id(20);
	CHECK(emitter->get_next_operator_id() == 20);

	// Adding or removing is one `changed` on the emitter and on the system.
	Ref<TestOperator> added = make_test_operator();
	SIGNAL_WATCH(emitter.ptr(), "changed");
	emitter->add_operator(added);
	SIGNAL_CHECK("changed", { {} });
	emitter->remove_operator(emitter->find_operator(added));
	SIGNAL_CHECK("changed", { {} });
	SIGNAL_UNWATCH(emitter.ptr(), "changed");

	SIGNAL_WATCH(system.ptr(), "changed");
	const int id = emitter->add_operator(added);
	SIGNAL_CHECK("changed", { {} });
	emitter->remove_operator(id);
	SIGNAL_CHECK("changed", { {} });
	SIGNAL_UNWATCH(system.ptr(), "changed");
}

TEST_CASE("[VFX] Operators: signals are forwarded") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> emitter = make_emitter();
	system->add_emitter(emitter);
	Ref<TestOperator> op = make_test_operator();
	emitter->add_operator(op);

	const Ref<Shader> shader = system->get_emitter_shader(0);
	VFX_REQUIRE(shader.is_valid());
	const String code = shader->get_code();
	MessageQueue::get_singleton()->flush();

	SIGNAL_WATCH(system.ptr(), "changed");
	SIGNAL_WATCH(system.ptr(), "operator_constant_changed");

	// A structural edit is a `changed` on the system, once.
	op->set_input_link("a", 9, "result");
	SIGNAL_CHECK("changed", { {} });
	SIGNAL_CHECK_FALSE("operator_constant_changed");

	// A constant edit is not.
	op->set_input_constant("a", Vector4(2, 0, 0, 0));
	SIGNAL_CHECK("operator_constant_changed", forwarded(emitter, 1));
	SIGNAL_CHECK_FALSE("changed");

	// Nothing recompiles because of it.
	MessageQueue::get_singleton()->flush();
	CHECK(system->get_emitter_shader(0) == shader);
	CHECK(shader->get_code() == code);

	// The id is the operator's own.
	Ref<TestOperator> other = make_test_operator();
	emitter->add_operator(other, 7);
	SIGNAL_DISCARD("changed");
	other->set_input_constant("a", Vector4(3, 0, 0, 0));
	SIGNAL_CHECK("operator_constant_changed", forwarded(emitter, 7));
	SIGNAL_CHECK_FALSE("changed");

	// A removed operator no longer reaches the system, by constant or otherwise.
	emitter->remove_operator(1);
	SIGNAL_CHECK("changed", { {} });
	op->set_input_constant("a", Vector4(4, 0, 0, 0));
	SIGNAL_CHECK_FALSE("operator_constant_changed");
	op->set_input_link("a", 8, "result");
	SIGNAL_CHECK_FALSE("changed");

	// The same when the operators are replaced.
	Dictionary replacement;
	replacement[3] = op;
	emitter->set_operators(replacement);
	SIGNAL_CHECK("changed", { {} });
	other->set_input_constant("a", Vector4(5, 0, 0, 0));
	SIGNAL_CHECK_FALSE("operator_constant_changed");
	op->set_input_constant("a", Vector4(6, 0, 0, 0));
	SIGNAL_CHECK("operator_constant_changed", forwarded(emitter, 3));
	CHECK(emitter->get_next_operator_id() == 8);

	// A removed emitter no longer forwards either.
	system->remove_emitter(0);
	SIGNAL_DISCARD("changed");
	op->set_input_constant("a", Vector4(7, 0, 0, 0));
	SIGNAL_CHECK_FALSE("operator_constant_changed");

	SIGNAL_UNWATCH(system.ptr(), "changed");
	SIGNAL_UNWATCH(system.ptr(), "operator_constant_changed");
}

TEST_CASE("[SceneTree][VFX] Operators: emitters round trip and duplicate") {
	GDREGISTER_CLASS(RoundTripOperator);

	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir());
	const String path = OS::get_singleton()->get_user_data_dir().path_join("vfx_operators_round_trip.tres");
	Ref<VFXSystem> loaded;
	String saved;
	{
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> emitter;
		emitter.instantiate();
		Ref<VFXOutputBillboard> output;
		output.instantiate();
		emitter->set_output(output);
		Ref<RoundTripOperator> first;
		first.instantiate();
		Ref<RoundTripOperator> second;
		second.instantiate();
		emitter->add_operator(first);
		emitter->add_operator(second, 4);
		first->set_input_constant("a", Vector4(3, 4, 5, 6));
		second->set_input_link("a", 1, "result");
		system->add_emitter(emitter);

		const Error save_error = ResourceSaver::save(system, path);
		CHECK(save_error == OK);
		if (save_error == OK) {
			saved = FileAccess::get_file_as_string(path);
			loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		}
	}
	if (FileAccess::exists(path)) {
		CHECK(DirAccess::remove_absolute(path) == OK);
	}
	CHECK(!saved.is_empty());
	VFX_REQUIRE(loaded.is_valid());
	VFX_REQUIRE(loaded->get_emitter_count() == 1);

	const Ref<VFXEmitter> emitter = loaded->get_emitter(0);
	const PackedInt32Array ids = emitter->get_operator_ids();
	VFX_REQUIRE(ids.size() == 2);
	CHECK(ids[0] == 1);
	CHECK(ids[1] == 4);
	CHECK(emitter->get_next_operator_id() == 5);
	const Ref<VFXOperator> first = emitter->get_operator(1);
	const Ref<VFXOperator> second = emitter->get_operator(4);
	VFX_REQUIRE(first.is_valid());
	VFX_REQUIRE(second.is_valid());
	CHECK(first->get_input_constant("a") == Vector4(3, 4, 5, 6));
	int linked_id = 0;
	StringName linked_output;
	CHECK(second->get_input_link("a", linked_id, linked_output));
	CHECK(linked_id == 1);
	CHECK(linked_output == StringName("result"));

	// A loaded emitter forwards the edits of its operators.
	SIGNAL_WATCH(loaded.ptr(), "operator_constant_changed");
	first->set_input_constant("a", Vector4(1, 1, 1, 1));
	SIGNAL_CHECK("operator_constant_changed", forwarded(emitter, 1));
	first->set_input_constant("a", Vector4(3, 4, 5, 6));
	SIGNAL_UNWATCH(loaded.ptr(), "operator_constant_changed");

	// What VFXGraph::duplicate_emitter makes: the operators are copied under the same ids.
	Ref<VFXEmitter> copy = emitter->duplicate();
	Dictionary operators;
	for (const int id : emitter->get_operator_ids()) {
		operators[id] = emitter->get_operator(id)->duplicate_deep(RESOURCE_DEEP_DUPLICATE_INTERNAL);
	}
	copy->set_operators(operators);
	copy->set_next_operator_id(emitter->get_next_operator_id());

	const PackedInt32Array copy_ids = copy->get_operator_ids();
	VFX_REQUIRE(copy_ids.size() == 2);
	CHECK(copy_ids[0] == 1);
	CHECK(copy_ids[1] == 4);
	CHECK(copy->get_next_operator_id() == 5);
	CHECK(copy->get_operator(1) != first);
	CHECK(copy->get_operator(4) != second);
	CHECK(copy->get_operator(1)->get_input_constant("a") == Vector4(3, 4, 5, 6));
	CHECK(copy->get_operator(4)->get_input_link("a", linked_id, linked_output));
	CHECK(linked_id == 1);

	copy->get_operator(1)->set_input_constant("a", Vector4(9, 9, 9, 9));
	CHECK(first->get_input_constant("a") == Vector4(3, 4, 5, 6));
	CHECK(copy->get_operator(1)->get_input_constant("a") == Vector4(9, 9, 9, 9));
}

TEST_CASE("[VFX] Operators: renames and validation") {
	Ref<VFXSystem> system;
	system.instantiate();
	system->add_parameter("speed", VFXSystem::PARAM_FLOAT, 1.0);
	system->add_parameter("other", VFXSystem::PARAM_FLOAT, 1.0);

	Ref<VFXEmitter> first = make_emitter();
	Ref<VFXEmitter> second = make_emitter();
	Ref<TestOperator> reads_speed = make_test_operator();
	reads_speed->parameter = "speed";
	Ref<TestOperator> reads_other = make_test_operator();
	reads_other->parameter = "other";
	Ref<TestOperator> in_second = make_test_operator();
	in_second->parameter = "speed";
	Ref<TestBlock> block = make_block();
	block->bind_property("amount", "speed");
	first->add_operator(reads_speed);
	first->add_operator(reads_other);
	second->add_operator(in_second);
	first->add_block(VFXBlock::STAGE_UPDATE, block);
	system->add_emitter(first);
	system->add_emitter(second);

	SIGNAL_WATCH(system.ptr(), "changed");
	CHECK(system->rename_parameter("speed", "pace") == OK);
	// The blocks and every operator of every emitter, and one `changed` for all of it.
	SIGNAL_CHECK("changed", { {} });
	CHECK(reads_speed->parameter == StringName("pace"));
	CHECK(in_second->parameter == StringName("pace"));
	CHECK(reads_other->parameter == StringName("other"));
	CHECK(StringName(block->get_bindings()["amount"]) == StringName("pace"));
	SIGNAL_UNWATCH(system.ptr(), "changed");

	// A property that is linked is not read from its binding, so a missing parameter is no error.
	Ref<TestBlock> linked = make_block();
	linked->bind_property("amount", "gone");
	second->add_block(VFXBlock::STAGE_INIT, linked);
	CHECK(has_error_containing(system->validate_emitter(1), "Missing parameter: gone."));
	linked->link_property("amount", 1, "result");
	CHECK(!has_error_containing(system->validate_emitter(1), "Missing parameter"));
	linked->unlink_property("amount");
	CHECK(has_error_containing(system->validate_emitter(1), "Missing parameter: gone."));
}

// A Test Block in `p_stage` of the emitter that writes its `amount` into VELOCITY.y.
static Ref<TestBlock> add_reading_block(const Ref<VFXEmitter> &p_emitter, VFXBlock::Stage p_stage) {
	Ref<TestBlock> block = make_block();
	block->write_velocity = true;
	p_emitter->add_block(p_stage, block);
	return block;
}

// Whether the error is about exactly these operators, in this order, and no block.
static bool is_about_operators(const VFXCompileError &p_entry, const LocalVector<int> &p_ids) {
	if (p_entry.source != VFXCompileError::SOURCE_OPERATORS || !p_entry.blocks.is_empty() || p_entry.operators.size() != p_ids.size()) {
		return false;
	}
	for (uint32_t i = 0; i < p_ids.size(); i++) {
		if (p_entry.operators[i] != p_ids[i]) {
			return false;
		}
	}
	return true;
}

// The graph most operator tests start from: the block's `amount` reads operator 1, whose input
// `a` reads operator 2, whose input `a` is the constant 3.
struct LinkedGraph {
	Ref<VFXSystem> system;
	Ref<VFXEmitter> emitter;
	Ref<TestBlock> block;
	Ref<TestOperator> first;
	Ref<TestOperator> second;

	explicit LinkedGraph(VFXBlock::Stage p_stage) {
		system.instantiate();
		emitter = make_emitter();
		system->add_emitter(emitter);
		block = add_reading_block(emitter, p_stage);
		first = make_test_operator();
		second = make_test_operator();
		emitter->add_operator(first, 1);
		emitter->add_operator(second, 2);
		first->set_input_link("a", 2, "result");
		second->set_input_constant("a", Vector4(3, 0, 0, 0));
		block->link_property("amount", 1, "result");
	}
};

TEST_CASE("[SceneTree][VFX] Operators: a linked property reads its operators") {
	LinkedGraph graph(VFXBlock::STAGE_UPDATE);
	// The link wins over a binding (only a hand-edited file has both), which is not even checked.
	graph.block->bind_property("amount", "gone");
	// A constant hidden by a link is not read.
	graph.first->set_input_constant("a", Vector4(7, 0, 0, 0));
	// Parameter and texture uniforms come before the operator constants.
	graph.system->add_parameter("speed", VFXSystem::PARAM_FLOAT, 2.0);
	Ref<PlaceholderTexture2D> texture;
	texture.instantiate();
	Ref<TestBlock> plain = make_block();
	plain->write_velocity = true;
	plain->sample_texture = true;
	plain->set_texture(texture);
	plain->bind_property("amount", "speed");
	graph.emitter->add_block(VFXBlock::STAGE_UPDATE, plain);

	const VFXCompileResult result = VFXCompiler::compile(graph.system, 0);
	CHECK(result.errors.is_empty());
	// Each output in a local of the block's scope, named after the operator and the port.
	CHECK(result.code.contains("\t\tfloat vfx_o2_result_0;\n\t\tvfx_o2_result_0 = float(o2_a);\n\t\tfloat vfx_o1_result_1;\n\t\tvfx_o1_result_1 = float(vfx_o2_result_0);\n\t\tVELOCITY.y = vfx_o1_result_1;\n"));
	CHECK(result.code.contains("uniform float p_speed;\nuniform sampler2D t_0;\nuniform float o2_a;\n\n"));
	CHECK(!result.code.contains("o1_a"));
	CHECK(!result.code.contains("3.0"));
	CHECK(!result.code.contains("7.0"));
	CHECK(is_valid_shader(result.code));
	CHECK(graph.first->generated_as == 1);
	CHECK(graph.second->generated_as == 2);
	VFX_REQUIRE(result.constants.size() == 1);
	CHECK(result.constants[0].uniform == "o2_a");
	CHECK(result.constants[0].operator_id == 2);
	CHECK(result.constants[0].port == StringName("a"));
	CHECK(result.constants[0].type == VFXOperator::PORT_FLOAT);
	CHECK(result.constants[0].value == Vector4(3, 0, 0, 0));

	// A pure function of the emitter.
	CHECK(VFXCompiler::compile(graph.system, 0).code == result.code);

	// What operators use outside of the walk.
	VFXCodeBuilder builder(graph.system.ptr(), graph.emitter.ptr());
	CHECK(builder.get_system() == graph.system.ptr());
	CHECK(builder.get_operator_id() == -1);
	CHECK(builder.parameter_uniform("speed") == "p_speed");
	CHECK(builder.parameter_uniform("gone") == "");
	VFX_REQUIRE(builder.get_errors().size() == 1);
	CHECK(builder.get_errors()[0] == "Missing parameter gone.");
	CHECK(builder.texture_uniform(texture, true) == "t_0");
	CHECK(builder.texture_uniform(texture, false) == "t_0");
	CHECK(builder.texture_uniform(Ref<Texture2D>(), false) == "t_1");
}

TEST_CASE("[SceneTree][VFX] Operators: conversions") {
	LinkedGraph graph(VFXBlock::STAGE_UPDATE);

	SUBCASE("A Float widens to a vector") {
		graph.first->inputs[0].type = VFXOperator::PORT_VECTOR3;
		const VFXCompileResult result = VFXCompiler::compile(graph.system, 0);
		CHECK(result.errors.is_empty());
		CHECK(result.code.contains("\t\tvfx_o1_result_1 = float(vec3(vfx_o2_result_0).x);\n"));
		CHECK(is_valid_shader(result.code));
	}

	SUBCASE("A Color is a Vector4 and back") {
		graph.second->inputs[0].type = VFXOperator::PORT_COLOR;
		graph.second->outputs[0].type = VFXOperator::PORT_COLOR;
		graph.first->inputs[0].type = VFXOperator::PORT_VECTOR4;
		VFXCompileResult result = VFXCompiler::compile(graph.system, 0);
		CHECK(result.errors.is_empty());
		CHECK(result.code.contains("uniform vec4 o2_a : source_color;\n"));
		CHECK(result.code.contains("\t\tvec4 vfx_o2_result_0;\n\t\tvfx_o2_result_0 = vec4(o2_a.x);\n"));
		CHECK(result.code.contains("\t\tvfx_o1_result_1 = float(vfx_o2_result_0.x);\n"));
		CHECK(is_valid_shader(result.code));
		VFX_REQUIRE(result.constants.size() == 1);
		CHECK(result.constants[0].type == VFXOperator::PORT_COLOR);

		graph.second->outputs[0].type = VFXOperator::PORT_VECTOR4;
		graph.first->inputs[0].type = VFXOperator::PORT_COLOR;
		result = VFXCompiler::compile(graph.system, 0);
		CHECK(result.errors.is_empty());
		CHECK(is_valid_shader(result.code));
	}

	SUBCASE("A Vector3 does not narrow into an operator's Float input") {
		graph.second->outputs[0].type = VFXOperator::PORT_VECTOR3;
		const VFXCompileResult result = VFXCompiler::compile(graph.system, 0);
		VFX_REQUIRE(result.error_entries.size() == 1);
		CHECK(result.error_entries[0].message == "Test Operator: Input a expects a Float but Test Operator.result is a Vector3.");
		CHECK(is_about_operators(result.error_entries[0], { 1 }));
		// A zero stands in, so the rest of the code is still well-typed.
		CHECK(is_valid_shader(result.code));
	}

	SUBCASE("A Vector3 does not narrow into a block's Float property") {
		graph.block->link_property("amount", 2, "result");
		graph.second->outputs[0].type = VFXOperator::PORT_VECTOR3;
		const VFXCompileResult result = VFXCompiler::compile(graph.system, 0);
		VFX_REQUIRE(result.error_entries.size() == 1);
		CHECK(result.error_entries[0].message == "Test Block: amount expects a Float but Test Operator.result is a Vector3.");
		CHECK(result.error_entries[0].source == VFXCompileError::SOURCE_BLOCKS);
		CHECK(result.error_entries[0].operators.is_empty());
		VFX_REQUIRE(result.error_entries[0].blocks.size() == 1);
		CHECK(has_block_source(result.error_entries[0], VFXBlock::STAGE_UPDATE, 0, graph.block));
		CHECK(is_valid_shader(result.code));
	}
}

TEST_CASE("[SceneTree][VFX] Operators: a shared operator is generated once per value() call") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> emitter = make_emitter();
	system->add_emitter(emitter);
	Ref<TestBlock> block = add_reading_block(emitter, VFXBlock::STAGE_UPDATE);

	// 4 = f(2, 3), and both 2 and 3 read 1.
	Ref<TestOperator> ops[4];
	for (int i = 0; i < 4; i++) {
		ops[i] = make_test_operator();
		emitter->add_operator(ops[i], i + 1);
	}
	VFXOperator::Port b;
	b.name = "b";
	ops[3]->inputs.push_back(b);
	ops[1]->set_input_link("a", 1, "result");
	ops[2]->set_input_link("a", 1, "result");
	ops[3]->set_input_link("a", 2, "result");
	ops[3]->set_input_link("b", 3, "result");
	block->link_property("amount", 4, "result");

	VFXCompileResult result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.is_empty());
	CHECK(is_valid_shader(result.code));
	for (int i = 0; i < 4; i++) {
		CHECK(ops[i]->generate_count == 1);
	}
	CHECK(result.code.count("uniform float o1_a;") == 1);

	// Each compile, and each value() call, generates it again.
	result = VFXCompiler::compile(system, 0);
	CHECK(ops[0]->generate_count == 2);
	Ref<TestBlock> another = add_reading_block(emitter, VFXBlock::STAGE_UPDATE);
	another->link_property("amount", 4, "result");
	result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.is_empty());
	CHECK(is_valid_shader(result.code));
	CHECK(ops[0]->generate_count == 4);
	CHECK(ops[3]->generate_count == 4);
	// The uniform is declared once per shader.
	CHECK(result.code.count("uniform float o1_a;") == 1);
	CHECK(result.constants.size() == 1);
}

TEST_CASE("[SceneTree][VFX] Operators: a shared output is evaluated once") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> emitter = make_emitter();
	system->add_emitter(emitter);
	Ref<TestBlock> block = add_reading_block(emitter, VFXBlock::STAGE_UPDATE);

	// 2 and 3 read 1, 4 = 2 + 3, and 5 = 4 + 4: pasted expressions would double at each level.
	Ref<TestOperator> ops[5];
	for (int i = 0; i < 5; i++) {
		ops[i] = make_test_operator();
		emitter->add_operator(ops[i], i + 1);
	}
	VFXOperator::Port b;
	b.name = "b";
	for (int i = 3; i < 5; i++) {
		ops[i]->inputs.push_back(b);
		ops[i]->sum_inputs = true;
	}
	ops[1]->set_input_link("a", 1, "result");
	ops[2]->set_input_link("a", 1, "result");
	ops[3]->set_input_link("a", 2, "result");
	ops[3]->set_input_link("b", 3, "result");
	ops[4]->set_input_link("a", 4, "result");
	ops[4]->set_input_link("b", 4, "result");
	block->link_property("amount", 5, "result");

	const VFXCompileResult result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.is_empty());
	CHECK(is_valid_shader(result.code));
	CHECK(result.code.count("float(o1_a)") == 1);
	CHECK(result.code.count("vfx_o4_result_3 = ") == 1);
	CHECK(result.code.contains("\t\tvfx_o4_result_3 = float((vfx_o2_result_1 + vfx_o3_result_2));\n"));
	CHECK(result.code.contains("\t\tvfx_o5_result_4 = float((vfx_o4_result_3 + vfx_o4_result_3));\n"));
	CHECK(result.code.contains("\t\tVELOCITY.y = vfx_o5_result_4;\n"));
	for (int i = 0; i < 5; i++) {
		CHECK(ops[i]->generate_count == 1);
	}

	// An output that is already a plain identifier, such as a uniform, needs no local.
	Ref<TestOperator> plain = make_test_operator();
	plain->parameter = "speed";
	system->add_parameter("speed", VFXSystem::PARAM_FLOAT, 1.0);
	emitter->add_operator(plain, 6);
	block->link_property("amount", 6, "result");
	const String code = VFXCompiler::compile(system, 0).code;
	CHECK(code.contains("\t\tfloat vfx_o6_result_0;\n\t\tvfx_o6_result_0 = float(p_speed);\n"));
	plain->bare = true;
	const String bare_code = VFXCompiler::compile(system, 0).code;
	CHECK(bare_code.contains("\t\tVELOCITY.y = p_speed;\n"));
	CHECK(!bare_code.contains("vfx_o6_result"));
}

TEST_CASE("[SceneTree][VFX] Operators: graph errors keep the last good shader") {
	MessageQueue::get_singleton()->flush();
	LinkedGraph graph(VFXBlock::STAGE_INIT);
	Ref<VFXSystem> system = graph.system;

	String good;
	// Compiles the graph as it is now through the system: it must be good.
	const auto compile_good = [&]() {
		const Ref<Shader> shader = system->get_emitter_shader(0);
		MessageQueue::get_singleton()->flush();
		CHECK(system->get_emitter_errors(0).is_empty());
		CHECK(shader.is_valid());
		good = shader.is_valid() ? shader->get_code() : String();
		CHECK(good.contains("o2_a"));
	};
	// The errors of the broken graph, checking that the shader is still the good one.
	const auto broken_entries = [&]() {
		MessageQueue::get_singleton()->flush();
		LocalVector<VFXCompileError> entries = system->get_emitter_error_entries(0);
		const Ref<Shader> shader = system->get_emitter_shader(0);
		CHECK(shader.is_valid());
		CHECK((shader.is_valid() ? shader->get_code() : String()) == good);
		return entries;
	};

	SUBCASE("A cycle") {
		compile_good();
		// Two blocks reach it; it is still one error.
		Ref<TestBlock> another = add_reading_block(graph.emitter, VFXBlock::STAGE_INIT);
		another->link_property("amount", 1, "result");
		graph.second->set_input_link("a", 1, "result");
		const LocalVector<VFXCompileError> entries = broken_entries();
		VFX_REQUIRE(entries.size() == 1);
		CHECK(entries[0].message == "Operators form a cycle: Test Operator, Test Operator.");
		CHECK(is_about_operators(entries[0], { 1, 2 }));
	}

	SUBCASE("A cycle entered at different operators") {
		compile_good();
		// The first block enters it at 1, this one at 2: still one error, as first reported.
		Ref<TestBlock> another = add_reading_block(graph.emitter, VFXBlock::STAGE_INIT);
		another->link_property("amount", 2, "result");
		graph.second->set_input_link("a", 1, "result");
		const LocalVector<VFXCompileError> entries = broken_entries();
		VFX_REQUIRE(entries.size() == 1);
		CHECK(entries[0].message == "Operators form a cycle: Test Operator, Test Operator.");
		CHECK(is_about_operators(entries[0], { 1, 2 }));
		// In another stage too.
		Ref<TestBlock> updating = add_reading_block(graph.emitter, VFXBlock::STAGE_UPDATE);
		updating->link_property("amount", 2, "result");
		const LocalVector<VFXCompileError> more = broken_entries();
		VFX_REQUIRE(more.size() == 1);
		CHECK(is_about_operators(more[0], { 1, 2 }));
	}

	SUBCASE("A block linked to a missing operator") {
		compile_good();
		graph.block->link_property("amount", 9, "result");
		const LocalVector<VFXCompileError> entries = broken_entries();
		VFX_REQUIRE(entries.size() == 1);
		CHECK(entries[0].message == "Test Block: amount is linked to a missing operator.");
		CHECK(entries[0].source == VFXCompileError::SOURCE_BLOCKS);
		VFX_REQUIRE(entries[0].blocks.size() == 1);
		CHECK(has_block_source(entries[0], VFXBlock::STAGE_INIT, 0, graph.block));
	}

	SUBCASE("An input linked to a missing operator") {
		compile_good();
		graph.first->set_input_link("a", 9, "result");
		const LocalVector<VFXCompileError> entries = broken_entries();
		VFX_REQUIRE(entries.size() == 1);
		CHECK(entries[0].message == "Test Operator: Input a is linked to a missing operator.");
		CHECK(is_about_operators(entries[0], { 1 }));
	}

	SUBCASE("A block linked to a missing output") {
		compile_good();
		graph.block->link_property("amount", 1, "nope");
		const LocalVector<VFXCompileError> entries = broken_entries();
		VFX_REQUIRE(entries.size() == 1);
		CHECK(entries[0].message == "Test Block: amount is linked to Test Operator.nope, which does not exist.");
		CHECK(entries[0].source == VFXCompileError::SOURCE_BLOCKS);
		VFX_REQUIRE(entries[0].blocks.size() == 1);
		CHECK(has_block_source(entries[0], VFXBlock::STAGE_INIT, 0, graph.block));
	}

	SUBCASE("An input linked to a missing output") {
		compile_good();
		graph.first->set_input_link("a", 2, "nope");
		const LocalVector<VFXCompileError> entries = broken_entries();
		VFX_REQUIRE(entries.size() == 1);
		CHECK(entries[0].message == "Test Operator: Input a is linked to Test Operator.nope, which does not exist.");
		CHECK(is_about_operators(entries[0], { 1 }));
	}

	SUBCASE("A required input without a link") {
		// Two blocks reach it; it is still one error.
		Ref<TestBlock> another = add_reading_block(graph.emitter, VFXBlock::STAGE_INIT);
		another->link_property("amount", 1, "result");
		compile_good();
		graph.second->inputs[0].required = true;
		graph.second->emit_changed();
		const LocalVector<VFXCompileError> entries = broken_entries();
		VFX_REQUIRE(entries.size() == 1);
		CHECK(entries[0].message == "Test Operator: Input a must be connected.");
		CHECK(is_about_operators(entries[0], { 2 }));
	}

	SUBCASE("An operator read in a stage it is not available in") {
		compile_good();
		graph.second->stages = VFXBlock::STAGE_UPDATE;
		graph.second->emit_changed();
		const LocalVector<VFXCompileError> entries = broken_entries();
		VFX_REQUIRE(entries.size() == 1);
		CHECK(entries[0].message == "Test Operator: Not available in Initialize (read by Test Block.amount).");
		CHECK(is_about_operators(entries[0], { 2 }));
	}

	SUBCASE("A property that cannot be linked") {
		graph.block->sample_texture = true;
		compile_good();
		graph.block->link_property("texture", 1, "result");
		const LocalVector<VFXCompileError> entries = broken_entries();
		VFX_REQUIRE(entries.size() == 1);
		CHECK(entries[0].message == "Test Block: Property texture cannot be linked.");
		CHECK(entries[0].source == VFXCompileError::SOURCE_BLOCKS);
		VFX_REQUIRE(entries[0].blocks.size() == 1);
		CHECK(has_block_source(entries[0], VFXBlock::STAGE_INIT, 0, graph.block));
	}

	SUBCASE("An error the operator reports itself") {
		compile_good();
		graph.second->parameter = "gone";
		graph.second->emit_changed();
		const LocalVector<VFXCompileError> entries = broken_entries();
		VFX_REQUIRE(entries.size() == 1);
		CHECK(entries[0].message == "Test Operator: Missing parameter gone.");
		CHECK(is_about_operators(entries[0], { 2 }));
	}
}

TEST_CASE("[SceneTree][VFX] Operators: unreachable and disabled are not checked") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> emitter = make_emitter();
	system->add_emitter(emitter);
	add_reading_block(emitter, VFXBlock::STAGE_UPDATE);
	const String plain = VFXCompiler::compile(system, 0).code;

	// Broken twice over, and nothing reads it.
	Ref<TestOperator> broken = make_test_operator();
	broken->inputs[0].required = true;
	broken->stages = 0;
	emitter->add_operator(broken, 1);
	// A disabled block with links to a missing operator and to the broken one.
	Ref<TestBlock> disabled = add_reading_block(emitter, VFXBlock::STAGE_UPDATE);
	disabled->link_property("amount", 9, "result");
	disabled->link_property("texture", 1, "result");
	disabled->set_enabled(false);
	Ref<TestBlock> disabled_too = add_reading_block(emitter, VFXBlock::STAGE_INIT);
	disabled_too->link_property("amount", 1, "result");
	disabled_too->set_enabled(false);

	const VFXCompileResult result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.is_empty());
	CHECK(result.constants.is_empty());
	CHECK(broken->generate_count == 0);
	CHECK(result.code == plain);
}

TEST_CASE("[SceneTree][VFX] Operators: retype and recover") {
	MessageQueue::get_singleton()->flush();
	LinkedGraph graph(VFXBlock::STAGE_UPDATE);
	Ref<VFXSystem> system = graph.system;
	const Ref<Shader> shader = system->get_emitter_shader(0);
	MessageQueue::get_singleton()->flush();
	VFX_REQUIRE(shader.is_valid());
	CHECK(system->get_emitter_errors(0).is_empty());
	const String good = shader->get_code();

	graph.second->outputs[0].type = VFXOperator::PORT_VECTOR3;
	graph.second->emit_changed();
	MessageQueue::get_singleton()->flush();
	const LocalVector<VFXCompileError> entries = system->get_emitter_error_entries(0);
	VFX_REQUIRE(entries.size() == 1);
	CHECK(entries[0].message == "Test Operator: Input a expects a Float but Test Operator.result is a Vector3.");
	CHECK(is_about_operators(entries[0], { 1 }));
	CHECK(system->get_emitter_shader(0) == shader);
	CHECK(shader->get_code() == good);

	graph.second->outputs[0].type = VFXOperator::PORT_FLOAT;
	graph.second->emit_changed();
	MessageQueue::get_singleton()->flush();
	CHECK(system->get_emitter_errors(0).is_empty());
	CHECK(system->get_emitter_shader(0) == shader);
	CHECK(shader->get_code() == good);
	CHECK(graph.second->get_input_constant("a") == Vector4(3, 0, 0, 0));
	const VFXCompileResult result = VFXCompiler::compile(system, 0);
	VFX_REQUIRE(result.constants.size() == 1);
	CHECK(result.constants[0].value == Vector4(3, 0, 0, 0));
}

TEST_CASE("[SceneTree][VFX] Operators: remove and restore") {
	LinkedGraph graph(VFXBlock::STAGE_UPDATE);
	const VFXCompileResult before = VFXCompiler::compile(graph.system, 0);
	CHECK(before.errors.is_empty());

	graph.emitter->remove_operator(2);
	const VFXCompileResult removed = VFXCompiler::compile(graph.system, 0);
	VFX_REQUIRE(removed.error_entries.size() == 1);
	CHECK(removed.error_entries[0].message == "Test Operator: Input a is linked to a missing operator.");
	CHECK(is_about_operators(removed.error_entries[0], { 1 }));

	graph.emitter->add_operator(graph.second, 2);
	const VFXCompileResult after = VFXCompiler::compile(graph.system, 0);
	CHECK(after.errors.is_empty());
	CHECK(after.code == before.code);
	VFX_REQUIRE(after.constants.size() == 1);
	CHECK(after.constants[0].value == Vector4(3, 0, 0, 0));
}

// A system whose one emitter has a block reading operator 1, whose input `a` is the constant 2.
struct ConstantGraph {
	Ref<VFXSystem> system;
	Ref<VFXEmitter> emitter;
	Ref<TestBlock> block;
	Ref<TestOperator> op;

	ConstantGraph() {
		system.instantiate();
		emitter = make_emitter();
		system->add_emitter(emitter);
		block = add_reading_block(emitter, VFXBlock::STAGE_UPDATE);
		op = make_test_operator();
		emitter->add_operator(op, 1);
		op->set_input_constant("a", Vector4(2, 0, 0, 0));
		block->link_property("amount", 1, "result");
	}

	// A new operator `p_id` whose input `a` is the constant `p_value`, read by a new block.
	Ref<TestOperator> add_read_operator(int p_id, double p_value) {
		Ref<TestOperator> added = make_test_operator();
		added->set_input_constant("a", Vector4(p_value, 0, 0, 0));
		emitter->add_operator(added, p_id);
		add_reading_block(emitter, VFXBlock::STAGE_UPDATE)->link_property("amount", p_id, "result");
		return added;
	}
};

TEST_CASE("[SceneTree][VFX] Operators: constants reach the material") {
	MessageQueue::get_singleton()->flush();
	ConstantGraph graph;
	// A Color input, read by a second block.
	Ref<TestOperator> tint = make_test_operator();
	tint->inputs[0].name = "c";
	tint->inputs[0].type = VFXOperator::PORT_COLOR;
	graph.emitter->add_operator(tint, 2);
	tint->set_input_constant("c", Vector4(0.25, 0.5, 0.75, 1));
	add_reading_block(graph.emitter, VFXBlock::STAGE_UPDATE)->link_property("amount", 2, "result");

	// Created before the deferred recompile, which it does not wait for.
	VFXInstance3D *instance = add_instance(graph.system);
	Ref<ShaderMaterial> material = process_material(instance, 0);
	VFX_REQUIRE(material.is_valid());
	CHECK(material->get_shader_parameter("o1_a") == Variant(2.0));
	const Variant color = material->get_shader_parameter("o2_c");
	CHECK(color.get_type() == Variant::COLOR);
	CHECK(color == Variant(Color(0.25, 0.5, 0.75, 1)));

	// The system keeps what the last good shader reads.
	const LocalVector<VFXUsedConstant> snapshot = graph.system->get_emitter_constant_snapshot(0);
	VFX_REQUIRE(snapshot.size() == 2);
	CHECK(snapshot[0].uniform == "o1_a");
	CHECK(snapshot[0].operator_id == 1);
	CHECK(snapshot[0].port == StringName("a"));
	CHECK(snapshot[0].type == VFXOperator::PORT_FLOAT);
	CHECK(snapshot[0].value == Vector4(2, 0, 0, 0));
	CHECK(snapshot[1].uniform == "o2_c");
	CHECK(snapshot[1].type == VFXOperator::PORT_COLOR);

	// An instance created after it gets them too.
	MessageQueue::get_singleton()->flush();
	VFXInstance3D *later = add_instance(graph.system);
	VFX_REQUIRE(process_material(later, 0).is_valid());
	CHECK(process_material(later, 0)->get_shader_parameter("o1_a") == Variant(2.0));
	CHECK(process_material(later, 0)->get_shader_parameter("o2_c") == Variant(Color(0.25, 0.5, 0.75, 1)));
	memdelete(later);
	memdelete(instance);
}

TEST_CASE("[SceneTree][VFX] Operators: a constant edit does not recompile") {
	MessageQueue::get_singleton()->flush();
	ConstantGraph graph;
	VFXInstance3D *first = add_instance(graph.system);
	VFXInstance3D *second = add_instance(graph.system);
	MessageQueue::get_singleton()->flush();
	const Ref<Shader> shader = graph.system->get_emitter_shader(0);
	VFX_REQUIRE(shader.is_valid());
	const String code = shader->get_code();
	const int generated = graph.op->generate_count;
	VFX_REQUIRE(process_material(first, 0).is_valid());
	VFX_REQUIRE(process_material(second, 0).is_valid());
	CHECK(process_material(first, 0) != process_material(second, 0));

	SIGNAL_WATCH(graph.system.ptr(), "changed");
	SIGNAL_WATCH(graph.system.ptr(), "shaders_changed");
	graph.op->set_input_constant("a", Vector4(5, 0, 0, 0));
	// At once, not at the end of the frame.
	CHECK(process_material(first, 0)->get_shader_parameter("o1_a") == Variant(5.0));
	CHECK(process_material(second, 0)->get_shader_parameter("o1_a") == Variant(5.0));
	MessageQueue::get_singleton()->flush();
	SceneTree::get_singleton()->process(0.016);
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_CHECK_FALSE("shaders_changed");
	SIGNAL_UNWATCH(graph.system.ptr(), "changed");
	SIGNAL_UNWATCH(graph.system.ptr(), "shaders_changed");
	CHECK(graph.op->generate_count == generated);
	CHECK(graph.system->get_emitter_shader(0) == shader);
	CHECK(shader->get_code() == code);
	CHECK(process_material(first, 0)->get_shader_parameter("o1_a") == Variant(5.0));
	CHECK(process_material(second, 0)->get_shader_parameter("o1_a") == Variant(5.0));

	// An instance of another system, with an operator of the same id, is left alone.
	ConstantGraph other;
	VFXInstance3D *third = add_instance(other.system);
	graph.op->set_input_constant("a", Vector4(6, 0, 0, 0));
	VFX_REQUIRE(process_material(third, 0).is_valid());
	CHECK(process_material(third, 0)->get_shader_parameter("o1_a") == Variant(2.0));
	CHECK(process_material(first, 0)->get_shader_parameter("o1_a") == Variant(6.0));
	memdelete(third);
	memdelete(second);
	memdelete(first);
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[SceneTree][VFX] Operators: a constant edited while a recompile is pending") {
	MessageQueue::get_singleton()->flush();
	ConstantGraph graph;
	VFXInstance3D *instance = add_instance(graph.system);
	MessageQueue::get_singleton()->flush();
	const Ref<ShaderMaterial> material = process_material(instance, 0);
	VFX_REQUIRE(material.is_valid());
	const Ref<Shader> shader = graph.system->get_emitter_shader(0);
	VFX_REQUIRE(shader.is_valid());
	const String code = shader->get_code();

	SUBCASE("The structural edit compiles") {
		// A new operator constant, read by a new block: a recompile is queued.
		Ref<TestOperator> added = graph.add_read_operator(2, 3.0);
		graph.op->set_input_constant("a", Vector4(5, 0, 0, 0));
		added->set_input_constant("a", Vector4(6, 0, 0, 0));
		// The old uniform at once; the new one waits for the shader that reads it.
		CHECK(material->get_shader_parameter("o1_a") == Variant(5.0));
		CHECK(material->get_shader_parameter("o2_a").get_type() == Variant::NIL);
		MessageQueue::get_singleton()->flush();
		CHECK(shader->get_code() != code);
		CHECK(shader->get_code().contains("uniform float o2_a;"));
		CHECK(material->get_shader_parameter("o1_a") == Variant(5.0));
		CHECK(material->get_shader_parameter("o2_a") == Variant(6.0));
	}

	SUBCASE("The structural edit fails to compile") {
		Ref<TestOperator> added = graph.add_read_operator(2, 3.0);
		add_reading_block(graph.emitter, VFXBlock::STAGE_UPDATE)->link_property("amount", 9, "result");
		graph.op->set_input_constant("a", Vector4(5, 0, 0, 0));
		added->set_input_constant("a", Vector4(6, 0, 0, 0));
		CHECK(material->get_shader_parameter("o1_a") == Variant(5.0));
		MessageQueue::get_singleton()->flush();
		CHECK_FALSE(graph.system->get_emitter_errors(0).is_empty());
		CHECK(shader->get_code() == code);
		CHECK(material->get_shader_parameter("o1_a") == Variant(5.0));
		CHECK(material->get_shader_parameter("o2_a").get_type() == Variant::NIL);
		added->set_input_constant("a", Vector4(7, 0, 0, 0));
		CHECK(material->get_shader_parameter("o2_a").get_type() == Variant::NIL);
	}

	memdelete(instance);
}

TEST_CASE("[SceneTree][VFX] Operators: a removed operator keeps its value") {
	MessageQueue::get_singleton()->flush();
	ConstantGraph graph;
	VFXInstance3D *instance = add_instance(graph.system);
	MessageQueue::get_singleton()->flush();
	const Ref<ShaderMaterial> material = process_material(instance, 0);
	VFX_REQUIRE(material.is_valid());
	const String code = graph.system->get_emitter_shader(0)->get_code();
	graph.op->set_input_constant("a", Vector4(4, 0, 0, 0));
	CHECK(material->get_shader_parameter("o1_a") == Variant(4.0));

	// The block now reads a missing operator: the compile fails and the last good shader, which
	// still reads the constant, stays.
	graph.emitter->remove_operator(1);
	MessageQueue::get_singleton()->flush();
	CHECK_FALSE(graph.system->get_emitter_errors(0).is_empty());
	CHECK(graph.system->get_emitter_shader(0)->get_code() == code);
	CHECK(material->get_shader_parameter("o1_a") == Variant(4.0));
	// The snapshot has the latest value too, not the one of the compile.
	LocalVector<VFXUsedConstant> snapshot = graph.system->get_emitter_constant_snapshot(0);
	VFX_REQUIRE(snapshot.size() == 1);
	CHECK(snapshot[0].value == Vector4(4, 0, 0, 0));
	// A refresh (another emitter's recompile, say) keeps it.
	graph.system->emit_signal(SNAME("shaders_changed"));
	CHECK(material->get_shader_parameter("o1_a") == Variant(4.0));
	// Edits of the removed operator reach nobody, the snapshot included.
	graph.op->set_input_constant("a", Vector4(8, 0, 0, 0));
	CHECK(material->get_shader_parameter("o1_a") == Variant(4.0));
	snapshot = graph.system->get_emitter_constant_snapshot(0);
	VFX_REQUIRE(snapshot.size() == 1);
	CHECK(snapshot[0].value == Vector4(4, 0, 0, 0));

	// A new instance reads what the other one does.
	VFXInstance3D *later = add_instance(graph.system);
	const Ref<ShaderMaterial> later_material = process_material(later, 0);
	VFX_REQUIRE(later_material.is_valid());
	CHECK(later_material->get_shader_parameter("o1_a") == Variant(4.0));
	CHECK(material->get_shader_parameter("o1_a") == Variant(4.0));

	// Restored (an undo): both follow the operator again, with the value it was given meanwhile,
	// though the code is the same and nothing is announced.
	graph.emitter->add_operator(graph.op, 1);
	CHECK(material->get_shader_parameter("o1_a") == Variant(8.0));
	CHECK(later_material->get_shader_parameter("o1_a") == Variant(8.0));
	MessageQueue::get_singleton()->flush();
	CHECK(graph.system->get_emitter_errors(0).is_empty());
	graph.op->set_input_constant("a", Vector4(9, 0, 0, 0));
	CHECK(material->get_shader_parameter("o1_a") == Variant(9.0));
	CHECK(later_material->get_shader_parameter("o1_a") == Variant(9.0));
	memdelete(later);
	memdelete(instance);
}

TEST_CASE("[SceneTree][VFX] Operators: an instance never falls back to a stale constant") {
	MessageQueue::get_singleton()->flush();
	ConstantGraph graph;
	VFXInstance3D *instance = add_instance(graph.system);
	MessageQueue::get_singleton()->flush();
	const Ref<ShaderMaterial> material = process_material(instance, 0);
	VFX_REQUIRE(material.is_valid());
	graph.op->set_input_constant("a", Vector4(4, 0, 0, 0));
	CHECK(material->get_shader_parameter("o1_a") == Variant(4.0));

	// Removed: the compile fails and the material keeps 4. An edit of the removed operator reaches
	// nobody.
	graph.emitter->remove_operator(1);
	MessageQueue::get_singleton()->flush();
	graph.op->set_input_constant("a", Vector4(8, 0, 0, 0));
	CHECK(material->get_shader_parameter("o1_a") == Variant(4.0));

	// Put back, with the same code: nothing is announced, the system's snapshot holds 8 and the
	// material reads the live 8.
	graph.emitter->add_operator(graph.op, 1);
	MessageQueue::get_singleton()->flush();
	CHECK(graph.system->get_emitter_errors(0).is_empty());
	CHECK(material->get_shader_parameter("o1_a") == Variant(8.0));

	// Removed again: the instance keeps the latest value, not the older one it was given in between.
	graph.emitter->remove_operator(1);
	MessageQueue::get_singleton()->flush();
	CHECK_FALSE(graph.system->get_emitter_errors(0).is_empty());
	CHECK(material->get_shader_parameter("o1_a") == Variant(8.0));

	// The same as a new instance.
	VFXInstance3D *later = add_instance(graph.system);
	const Ref<ShaderMaterial> later_material = process_material(later, 0);
	VFX_REQUIRE(later_material.is_valid());
	CHECK(later_material->get_shader_parameter("o1_a") == Variant(8.0));
	memdelete(later);
	memdelete(instance);
}

// The system the input operators are read in: one parameter of every type an operator can read.
static Ref<VFXSystem> make_input_system() {
	Ref<VFXSystem> system;
	system.instantiate();
	system->add_parameter("speed", VFXSystem::PARAM_FLOAT, 2.0);
	system->add_parameter("count", VFXSystem::PARAM_INT, 3);
	system->add_parameter("offset", VFXSystem::PARAM_VECTOR2, Vector2(1, 2));
	system->add_parameter("origin", VFXSystem::PARAM_VECTOR3, Vector3(1, 2, 3));
	system->add_parameter("tint", VFXSystem::PARAM_COLOR, Color(1, 0.5, 0.25));
	return system;
}

// The parameter of make_input_system() that has this type, or "" for a type no operator reads.
static StringName input_parameter_of(int p_type) {
	switch (p_type) {
		case VFXSystem::PARAM_FLOAT:
			return "speed";
		case VFXSystem::PARAM_INT:
			return "count";
		case VFXSystem::PARAM_VECTOR2:
			return "offset";
		case VFXSystem::PARAM_VECTOR3:
			return "origin";
		case VFXSystem::PARAM_COLOR:
			return "tint";
		default:
			return StringName();
	}
}

// A Set Attribute block in `p_stage` that writes the output of the operator to a custom attribute
// of the output's type (a Color is written as a Vector4).
static Ref<VFXBlockSetAttribute> add_sink(const Ref<VFXEmitter> &p_emitter, VFXBlock::Stage p_stage, int p_operator, const StringName &p_output, VFXOperator::PortType p_type) {
	static const VFXBlockSetAttribute::Type types[] = {
		VFXBlockSetAttribute::TYPE_FLOAT,
		VFXBlockSetAttribute::TYPE_VECTOR2,
		VFXBlockSetAttribute::TYPE_VECTOR3,
		VFXBlockSetAttribute::TYPE_VECTOR4,
		VFXBlockSetAttribute::TYPE_VECTOR4,
	};
	Ref<VFXBlockSetAttribute> block;
	block.instantiate();
	block->set_attribute_name("sink_" + itos(p_operator) + "_" + String(p_output) + "_" + itos(p_emitter->get_blocks(p_stage).size()));
	block->set_type(types[p_type]);
	block->link_property("value", p_operator, p_output);
	p_emitter->add_block(p_stage, block);
	return block;
}

// An emitter in a system with an operator (id 1) read in `p_stage` by a sink for each of its
// outputs.
struct SinkGraph {
	Ref<VFXSystem> system;
	Ref<VFXEmitter> emitter;
	Ref<VFXOperator> op;

	SinkGraph(const Ref<VFXOperator> &p_operator, VFXBlock::Stage p_stage) {
		system = make_input_system();
		emitter = make_emitter();
		system->add_emitter(emitter);
		op = p_operator;
		emitter->add_operator(op, 1);
		LocalVector<VFXOperator::Port> outputs;
		op->get_output_ports(outputs);
		for (const VFXOperator::Port &output : outputs) {
			add_sink(emitter, p_stage, 1, output.name, output.type);
		}
	}
};

TEST_CASE("[SceneTree][VFX] Operators: every input operator compiles") {
	CHECK(ClassDB::class_exists("VFXOperatorConstant"));
	CHECK(ClassDB::class_exists("VFXOperatorParameter"));
	CHECK(ClassDB::class_exists("VFXOperatorAttribute"));
	CHECK(ClassDB::class_exists("VFXOperatorCollision"));
	CHECK(ClassDB::class_exists("VFXOperatorTime"));
	CHECK(ClassDB::class_exists("VFXOperatorRandom"));

	// Every operator with every value of its settings.
	LocalVector<Ref<VFXOperator>> operators;
	for (const int type : enum_values("VFXOperator", "PortType")) {
		Ref<VFXOperatorConstant> constant;
		constant.instantiate();
		constant->set_type(VFXOperator::PortType(type));
		operators.push_back(constant);
		Ref<VFXOperatorRandom> random;
		random.instantiate();
		random->set_type(VFXOperator::PortType(type));
		operators.push_back(random);
	}
	for (const int type : enum_values("VFXSystem", "ParameterType")) {
		const StringName name = input_parameter_of(type);
		if (name == StringName()) {
			continue;
		}
		Ref<VFXOperatorParameter> parameter;
		parameter.instantiate();
		parameter->set_parameter_name(name);
		parameter->set_parameter_type(VFXSystem::ParameterType(type));
		operators.push_back(parameter);
	}
	for (const int attribute_value : enum_values("VFXOperatorAttribute", "Attribute")) {
		const VFXOperatorAttribute::Attribute attribute = VFXOperatorAttribute::Attribute(attribute_value);
		if (attribute != VFXOperatorAttribute::ATTRIBUTE_CUSTOM) {
			Ref<VFXOperatorAttribute> op;
			op.instantiate();
			op->set_attribute(attribute);
			operators.push_back(op);
			continue;
		}
		for (const VFXOperator::PortType type : { VFXOperator::PORT_FLOAT, VFXOperator::PORT_VECTOR2, VFXOperator::PORT_VECTOR3, VFXOperator::PORT_VECTOR4 }) {
			Ref<VFXOperatorAttribute> op;
			op.instantiate();
			op->set_attribute(attribute);
			op->set_custom_name("heat");
			op->set_custom_type(type);
			operators.push_back(op);
		}
	}
	Ref<VFXOperatorCollision> collision;
	collision.instantiate();
	operators.push_back(collision);
	Ref<VFXOperatorTime> time;
	time.instantiate();
	operators.push_back(time);

	for (const Ref<VFXOperator> &op : operators) {
		for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
			if (!(op->get_supported_stages() & stage)) {
				continue;
			}
			SinkGraph graph(op, stage);
			const VFXCompileResult result = VFXCompiler::compile(graph.system, 0);
			INFO(op->get_operator_name(), " in stage ", int(stage));
			CHECK(result.errors.is_empty());
			CHECK(is_valid_shader(result.code));
		}
	}

	// Collision knows only Update.
	CHECK(collision->get_supported_stages() == VFXBlock::STAGE_UPDATE);
	SinkGraph init_graph(collision, VFXBlock::STAGE_INIT);
	const VFXCompileResult init_result = VFXCompiler::compile(init_graph.system, 0);
	CHECK(has_error_containing(init_result.errors, "Collision: Not available in Initialize (read by Set Attribute.value)."));
	CHECK(time->get_supported_stages() == (VFXBlock::STAGE_INIT | VFXBlock::STAGE_UPDATE));
}

TEST_CASE("[SceneTree][VFX] Operators: input operators describe their ports") {
	Ref<VFXOperatorConstant> constant;
	constant.instantiate();
	constant->set_type(VFXOperator::PORT_COLOR);
	CHECK(constant->get_operator_name() == "Constant");
	LocalVector<VFXOperator::Port> ports;
	constant->get_input_ports(ports);
	VFX_REQUIRE(ports.size() == 1);
	CHECK(ports[0].name == StringName("value"));
	CHECK(ports[0].type == VFXOperator::PORT_COLOR);
	CHECK_FALSE(ports[0].linkable);
	CHECK_FALSE(ports[0].required);
	ports.clear();
	constant->get_output_ports(ports);
	VFX_REQUIRE(ports.size() == 1);
	CHECK(ports[0].type == VFXOperator::PORT_COLOR);

	// A Constant is its constant: a uniform, which the sink reads as it is.
	SinkGraph graph(constant, VFXBlock::STAGE_UPDATE);
	constant->set_input_constant("value", Vector4(1, 0.5, 0.25, 1));
	const VFXCompileResult result = VFXCompiler::compile(graph.system, 0);
	CHECK(result.errors.is_empty());
	CHECK(result.code.contains("uniform vec4 o1_value : source_color;"));
	VFX_REQUIRE(result.constants.size() == 1);
	CHECK(result.constants[0].uniform == "o1_value");
	CHECK(!result.code.contains("vfx_o1_value"));

	ports.clear();
	Ref<VFXOperatorRandom> random;
	random.instantiate();
	random->set_type(VFXOperator::PORT_VECTOR3);
	CHECK(random->get_operator_name() == "Random");
	random->get_input_ports(ports);
	VFX_REQUIRE(ports.size() == 2);
	CHECK(ports[0].name == StringName("min"));
	CHECK(ports[1].name == StringName("max"));
	CHECK(ports[0].type == VFXOperator::PORT_VECTOR3);
	CHECK(random->get_input_constant("min") == Vector4(0, 0, 0, 0));
	CHECK(random->get_input_constant("max") == Vector4(1, 1, 1, 1));

	Ref<VFXOperatorTime> time;
	time.instantiate();
	CHECK(time->get_operator_name() == "Time");
	ports.clear();
	time->get_output_ports(ports);
	VFX_REQUIRE(ports.size() == 2);
	CHECK(ports[0].name == StringName("time"));
	CHECK(ports[1].name == StringName("delta"));
	SinkGraph time_graph(time, VFXBlock::STAGE_UPDATE);
	const VFXCompileResult time_result = VFXCompiler::compile(time_graph.system, 0);
	CHECK(time_result.code.contains(" = TIME;"));
	CHECK(time_result.code.contains(" = DELTA;"));

	Ref<VFXOperatorCollision> collision;
	collision.instantiate();
	CHECK(collision->get_operator_name() == "Collision");
	ports.clear();
	collision->get_output_ports(ports);
	VFX_REQUIRE(ports.size() == 3);
	CHECK(ports[0].name == StringName("collided"));
	CHECK(ports[1].name == StringName("normal"));
	CHECK(ports[1].type == VFXOperator::PORT_VECTOR3);
	CHECK(ports[2].name == StringName("depth"));
	SinkGraph collision_graph(collision, VFXBlock::STAGE_UPDATE);
	const VFXCompileResult collision_result = VFXCompiler::compile(collision_graph.system, 0);
	CHECK(collision_result.code.contains(" = (COLLIDED ? 1.0 : 0.0);"));
	CHECK(collision_result.code.contains(" = COLLISION_NORMAL;"));
	CHECK(collision_result.code.contains(" = COLLISION_DEPTH;"));

	// A setting that changes the ports changes what the Inspector shows.
	SIGNAL_WATCH(random.ptr(), "changed");
	random->set_type(VFXOperator::PORT_COLOR);
	SIGNAL_CHECK("changed", { {} });
	random->set_type(VFXOperator::PORT_COLOR);
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(random.ptr(), "changed");
}

TEST_CASE("[SceneTree][VFX] Operators: parameter operator") {
	MessageQueue::get_singleton()->flush();
	Ref<VFXSystem> system;
	system.instantiate();
	system->add_parameter("speed", VFXSystem::PARAM_FLOAT, 2.0);
	Ref<VFXEmitter> emitter = make_emitter();
	system->add_emitter(emitter);
	Ref<TestBlock> block = add_reading_block(emitter, VFXBlock::STAGE_UPDATE);
	Ref<VFXOperatorParameter> op;
	op.instantiate();
	op->set_parameter_name("speed");
	emitter->add_operator(op, 1);
	block->link_property("amount", 1, "value");
	CHECK(op->get_operator_name() == "Parameter");

	VFXCompileResult result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.is_empty());
	CHECK(result.code.contains("uniform float p_speed;"));
	VFX_REQUIRE(result.used_parameters.size() == 1);
	CHECK(result.used_parameters[0] == StringName("speed"));
	CHECK(is_valid_shader(result.code));

	// An Int parameter reads as a float.
	system->add_parameter("count", VFXSystem::PARAM_INT, 3);
	op->set_parameter_name("count");
	op->set_parameter_type(VFXSystem::PARAM_INT);
	result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.is_empty());
	CHECK(result.code.contains("uniform int p_count;"));
	CHECK(result.code.contains("= float(p_count);"));
	CHECK(is_valid_shader(result.code));
	system->remove_parameter("count");
	op->set_parameter_name("speed");
	op->set_parameter_type(VFXSystem::PARAM_FLOAT);

	// A rename of the parameter reaches the operator, and the shader is the good one.
	const Ref<Shader> shader = system->get_emitter_shader(0);
	MessageQueue::get_singleton()->flush();
	VFX_REQUIRE(shader.is_valid());
	CHECK(system->get_emitter_errors(0).is_empty());
	CHECK(system->rename_parameter("speed", "pace") == OK);
	CHECK(op->get_parameter_name() == StringName("pace"));
	MessageQueue::get_singleton()->flush();
	CHECK(system->get_emitter_errors(0).is_empty());
	CHECK(system->get_emitter_shader(0) == shader);
	CHECK(shader->get_code().contains("uniform float p_pace;"));
	CHECK(!shader->get_code().contains("p_speed"));
	const String good = shader->get_code();

	// Retyped, the operator reads another type than it was set up with.
	CHECK(system->set_parameter_type("pace", VFXSystem::PARAM_VECTOR3) == OK);
	MessageQueue::get_singleton()->flush();
	LocalVector<VFXCompileError> entries = system->get_emitter_error_entries(0);
	VFX_REQUIRE(entries.size() == 1);
	CHECK(entries[0].message == "Parameter: Parameter pace is a Vector3, not a Float.");
	CHECK(is_about_operators(entries[0], { 1 }));
	CHECK(shader->get_code() == good);

	// Retyped to a type no operator reads.
	CHECK(system->set_parameter_type("pace", VFXSystem::PARAM_TEXTURE) == OK);
	MessageQueue::get_singleton()->flush();
	entries = system->get_emitter_error_entries(0);
	VFX_REQUIRE(entries.size() == 1);
	CHECK(entries[0].message == "Parameter: Parameter pace cannot be read by an operator.");
	CHECK(is_about_operators(entries[0], { 1 }));
	CHECK(shader->get_code() == good);
	for (const VFXSystem::ParameterType type : { VFXSystem::PARAM_BOOL, VFXSystem::PARAM_CURVE, VFXSystem::PARAM_GRADIENT }) {
		CHECK(system->set_parameter_type("pace", type) == OK);
		result = VFXCompiler::compile(system, 0);
		CHECK(has_error_containing(result.errors, "Parameter: Parameter pace cannot be read by an operator."));
	}

	// Removed.
	system->remove_parameter("pace");
	MessageQueue::get_singleton()->flush();
	entries = system->get_emitter_error_entries(0);
	VFX_REQUIRE(entries.size() == 1);
	CHECK(entries[0].message == "Parameter: Missing parameter pace.");
	CHECK(is_about_operators(entries[0], { 1 }));
	CHECK(shader->get_code() == good);

	// An operator that was never given a name.
	op->set_parameter_name(StringName());
	result = VFXCompiler::compile(system, 0);
	CHECK(has_error_containing(result.errors, "Parameter: Missing parameter ."));

	CHECK_FALSE(op->rename_parameter("other", "another"));
}

TEST_CASE("[SceneTree][VFX] Operators: parameter output ports follow the parameter type") {
	Ref<VFXOperatorParameter> op;
	op.instantiate();
	struct Case {
		VFXSystem::ParameterType parameter;
		VFXOperator::PortType port;
	};
	const Case cases[] = {
		{ VFXSystem::PARAM_FLOAT, VFXOperator::PORT_FLOAT },
		{ VFXSystem::PARAM_INT, VFXOperator::PORT_FLOAT },
		{ VFXSystem::PARAM_BOOL, VFXOperator::PORT_FLOAT },
		{ VFXSystem::PARAM_VECTOR2, VFXOperator::PORT_VECTOR2 },
		{ VFXSystem::PARAM_VECTOR3, VFXOperator::PORT_VECTOR3 },
		{ VFXSystem::PARAM_COLOR, VFXOperator::PORT_COLOR },
		{ VFXSystem::PARAM_TEXTURE, VFXOperator::PORT_FLOAT },
	};
	for (const Case &test : cases) {
		op->set_parameter_type(test.parameter);
		LocalVector<VFXOperator::Port> ports;
		op->get_output_ports(ports);
		VFX_REQUIRE(ports.size() == 1);
		CHECK(ports[0].name == StringName("value"));
		CHECK(ports[0].type == test.port);
	}
}

TEST_CASE("[SceneTree][VFX] Operators: random is per particle and stable") {
	const auto salt = [](int p_operator, int p_component) {
		return hash_murmur3_one_32(uint32_t(p_component), hash_murmur3_one_32(uint32_t(p_operator))) & 0x7fffffff;
	};
	const auto call = [&](int p_operator, int p_component) {
		return "vfx_particle_random(NUMBER, RANDOM_SEED, uint(" + itos(salt(p_operator, p_component)) + "))";
	};
	// The lines that draw from the seed of the blocks, without the numbers of their locals (the
	// operator's own locals share the counter).
	const auto seed_lines = [](const String &p_code) {
		PackedStringArray lines;
		for (String line : p_code.split("\n")) {
			if (line.contains("vfx_random(vfx_seed)")) {
				for (char32_t digit = '0'; digit <= '9'; digit++) {
					line = line.replace(String::chr(digit), "");
				}
				lines.push_back(line);
			}
		}
		return lines;
	};

	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> emitter = make_emitter();
	system->add_emitter(emitter);
	Ref<VFXOperatorRandom> first;
	first.instantiate();
	emitter->add_operator(first, 1);
	// Blocks that draw random numbers, before and after the ones that read the operator.
	const auto add_drawing_blocks = [&]() {
		for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
			Ref<TestBlock> drawing = make_block();
			drawing->use_random = true;
			emitter->add_block(stage, drawing);
		}
	};
	add_drawing_blocks();
	const Ref<TestBlock> init_reader = add_reading_block(emitter, VFXBlock::STAGE_INIT);
	const Ref<TestBlock> update_reader = add_reading_block(emitter, VFXBlock::STAGE_UPDATE);
	add_drawing_blocks();

	// Without the links the operator is unreachable.
	const String plain = VFXCompiler::compile(system, 0).code;
	CHECK(is_valid_shader(plain));
	CHECK(!plain.contains("vfx_particle_random"));
	const PackedStringArray before = seed_lines(plain);
	CHECK(before.size() > 1);

	init_reader->link_property("amount", 1, "value");
	update_reader->link_property("amount", 1, "value");
	VFXCompileResult result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.is_empty());
	CHECK(is_valid_shader(result.code));
	const int process_at = result.code.find("void process()");
	VFX_REQUIRE(process_at != -1);
	const String start = result.code.substr(0, process_at);
	const String process = result.code.substr(process_at);
	const String expression = "mix(o1_min, o1_max, " + call(1, 0) + ")";
	CHECK(start.contains(expression + ";"));
	CHECK(process.contains(expression + ";"));
	// Declared once.
	CHECK(result.code.count("float vfx_particle_random(") == 1);
	CHECK(result.code.contains("float vfx_particle_random(uint p_number, uint p_seed, uint p_salt) {\n\treturn float(vfx_hash(vfx_hash(p_number + p_seed) ^ p_salt) % uint(16777216)) / 16777216.0;\n}\n"));
	// Pure: the same source again.
	CHECK(VFXCompiler::compile(system, 0).code == result.code);

	// The blocks draw the very sequence they drew without the operator.
	const PackedStringArray after = seed_lines(result.code);
	CHECK(after == before);

	// Another operator, another salt.
	CHECK(salt(1, 0) != salt(2, 0));
	Ref<VFXOperatorRandom> second;
	second.instantiate();
	emitter->add_operator(second, 2);
	update_reader->link_property("amount", 2, "value");
	result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.is_empty());
	CHECK(result.code.contains("mix(o2_min, o2_max, " + call(2, 0) + ")"));
	CHECK(result.code.contains(call(1, 0)));
	CHECK(result.code.count("float vfx_particle_random(") == 1);

	// A vector has a salt per component.
	second->set_type(VFXOperator::PORT_VECTOR3);
	update_reader->unlink_property("amount");
	add_sink(emitter, VFXBlock::STAGE_UPDATE, 2, "value", VFXOperator::PORT_VECTOR3);
	result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.is_empty());
	CHECK(is_valid_shader(result.code));
	CHECK(salt(2, 0) != salt(2, 1));
	CHECK(salt(2, 1) != salt(2, 2));
	CHECK(salt(2, 0) != salt(2, 2));
	CHECK(result.code.contains("mix(o2_min, o2_max, vec3(" + call(2, 0) + ", " + call(2, 1) + ", " + call(2, 2) + "))"));
	Ref<VFXOperatorRandom> third;
	third.instantiate();
	third->set_type(VFXOperator::PORT_COLOR);
	emitter->add_operator(third, 3);
	add_sink(emitter, VFXBlock::STAGE_UPDATE, 3, "value", VFXOperator::PORT_COLOR);
	result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.is_empty());
	CHECK(is_valid_shader(result.code));
	CHECK(result.code.contains("mix(o3_min, o3_max, vec4(" + call(3, 0) + ", " + call(3, 1) + ", " + call(3, 2) + ", " + call(3, 3) + "))"));
}

TEST_CASE("[SceneTree][VFX] Operators: attribute operator") {
	Ref<VFXOperatorAttribute> op;
	op.instantiate();
	CHECK(op->get_operator_name() == "Attribute");

	struct Case {
		VFXOperatorAttribute::Attribute attribute;
		VFXOperator::PortType type;
		const char *source;
	};
	const Case cases[] = {
		{ VFXOperatorAttribute::ATTRIBUTE_POSITION, VFXOperator::PORT_VECTOR3, "TRANSFORM[3].xyz" },
		{ VFXOperatorAttribute::ATTRIBUTE_VELOCITY, VFXOperator::PORT_VECTOR3, "VELOCITY" },
		{ VFXOperatorAttribute::ATTRIBUTE_COLOR, VFXOperator::PORT_COLOR, "COLOR" },
		{ VFXOperatorAttribute::ATTRIBUTE_ANGLE, VFXOperator::PORT_FLOAT, "CUSTOM.x" },
		{ VFXOperatorAttribute::ATTRIBUTE_AGE, VFXOperator::PORT_FLOAT, "(CUSTOM.y * CUSTOM.w)" },
		{ VFXOperatorAttribute::ATTRIBUTE_AGE_FRACTION, VFXOperator::PORT_FLOAT, "CUSTOM.y" },
		{ VFXOperatorAttribute::ATTRIBUTE_LIFETIME, VFXOperator::PORT_FLOAT, "CUSTOM.w" },
	};
	for (const Case &test : cases) {
		op->set_attribute(test.attribute);
		LocalVector<VFXOperator::Port> ports;
		op->get_output_ports(ports);
		VFX_REQUIRE(ports.size() == 1);
		CHECK(ports[0].name == StringName("value"));
		CHECK(ports[0].type == test.type);
		for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
			SinkGraph graph(op, stage);
			const VFXCompileResult result = VFXCompiler::compile(graph.system, 0);
			INFO("Attribute ", int(test.attribute), " in stage ", int(stage));
			CHECK(result.errors.is_empty());
			// A name is used as it is, anything else goes through a local of the block.
			const String source = test.source;
			CHECK(result.code.contains("= " + source + ";"));
		}
	}

	// Size is the attribute of the compiler, wherever it is stored.
	op->set_attribute(VFXOperatorAttribute::ATTRIBUTE_SIZE);
	SinkGraph size_graph(op, VFXBlock::STAGE_UPDATE);
	const VFXCompileResult size_result = VFXCompiler::compile(size_graph.system, 0);
	CHECK(size_result.errors.is_empty());
	CHECK(size_result.code.contains("= USERDATA1.x;"));
	LocalVector<VFXOperator::Port> ports;
	op->get_output_ports(ports);
	VFX_REQUIRE(ports.size() == 1);
	CHECK(ports[0].type == VFXOperator::PORT_FLOAT);

	// Age in seconds.
	op->set_attribute(VFXOperatorAttribute::ATTRIBUTE_AGE);
	Ref<VFXSystem> system = make_input_system();
	Ref<VFXEmitter> emitter = make_emitter();
	system->add_emitter(emitter);
	emitter->add_operator(op, 1);
	const Ref<TestBlock> reader = add_reading_block(emitter, VFXBlock::STAGE_UPDATE);
	reader->link_property("amount", 1, "value");
	VFXCompileResult result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.is_empty());
	CHECK(result.code.contains("vfx_o1_value_0 = (CUSTOM.y * CUSTOM.w);"));

	// A custom attribute is declared with its type, in a USERDATA slot.
	op->set_attribute(VFXOperatorAttribute::ATTRIBUTE_CUSTOM);
	op->set_custom_name("heat");
	op->set_custom_type(VFXOperator::PORT_VECTOR2);
	ports.clear();
	op->get_output_ports(ports);
	VFX_REQUIRE(ports.size() == 1);
	CHECK(ports[0].type == VFXOperator::PORT_VECTOR2);
	reader->unlink_property("amount");
	add_sink(emitter, VFXBlock::STAGE_UPDATE, 1, "value", VFXOperator::PORT_VECTOR2);
	result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.is_empty());
	CHECK(is_valid_shader(result.code));
	// `size` takes the first float of USERDATA1 and the sink's own attribute the next two: `heat`
	// does not fit in the rest and goes to USERDATA2.
	CHECK(result.code.contains("vfx_o1_value_0 = USERDATA2.xy;"));
	CHECK(result.code.contains("USERDATA2 = vec4(0.0);"));
	CHECK(result.code.contains("USERDATA1 = vec4(0.0);"));

	// A custom attribute can name a fixed one of its type.
	op->set_custom_name("velocity");
	op->set_custom_type(VFXOperator::PORT_VECTOR3);
	SinkGraph fixed(op, VFXBlock::STAGE_UPDATE);
	result = VFXCompiler::compile(fixed.system, 0);
	CHECK(result.errors.is_empty());
	CHECK(result.code.contains("= VELOCITY;"));

	// The reserved names and the empty one are errors on the operator.
	for (const char *name : { "base_color", "base_size", "was_colliding" }) {
		op->set_custom_name(name);
		op->set_custom_type(VFXOperator::PORT_FLOAT);
		SinkGraph reserved(op, VFXBlock::STAGE_UPDATE);
		result = VFXCompiler::compile(reserved.system, 0);
		INFO(name);
		VFX_REQUIRE(result.errors.size() == 1);
		CHECK(result.errors[0] == vformat("Attribute: Attribute %s is reserved.", name));
		VFX_REQUIRE(result.error_entries.size() == 1);
		CHECK(is_about_operators(result.error_entries[0], { 1 }));
	}
	op->set_custom_name(StringName());
	SinkGraph unnamed(op, VFXBlock::STAGE_UPDATE);
	result = VFXCompiler::compile(unnamed.system, 0);
	VFX_REQUIRE(result.errors.size() == 1);
	CHECK(result.errors[0] == "Attribute: An attribute needs a name.");

	// A fixed name of another type is the builder's error.
	op->set_custom_name("position");
	op->set_custom_type(VFXOperator::PORT_FLOAT);
	SinkGraph mismatch(op, VFXBlock::STAGE_UPDATE);
	result = VFXCompiler::compile(mismatch.system, 0);
	CHECK(has_error_containing(result.errors, "Attribute: Attribute position is a Vector3, not a float."));

	// The custom settings show only for a custom attribute, and are saved always.
	op->set_attribute(VFXOperatorAttribute::ATTRIBUTE_AGE);
	for (const char *property : { "custom_name", "custom_type" }) {
		CAPTURE(property);
		CHECK_FALSE(is_shown(op.ptr(), property));
		CHECK(is_stored(op.ptr(), property));
	}
	op->set_attribute(VFXOperatorAttribute::ATTRIBUTE_CUSTOM);
	CHECK(is_shown(op.ptr(), "custom_name"));
	CHECK(is_shown(op.ptr(), "custom_type"));
}

// An operator of the maths group and the code it must generate when each of its inputs is the
// output of a Constant operator. `$0`, `$1`, ... stand for the expression of the input (the
// uniform of its Constant), `$L`, `$D` and `$Z` for the locals the operator declares.
struct MathCase {
	Ref<VFXOperator> op;
	// Pieces of the source that must all be there, one for each output of the operator and one
	// for each statement before them.
	PackedStringArray lines;
};

static LocalVector<MathCase> make_math_cases() {
	static const char *binary_expressions[] = { "($0 + $1)", "($0 - $1)", "($0 * $1)", "($0 / $1)", "min($0, $1)", "max($0, $1)", "pow($0, $1)", "mod($0, $1)", "step($0, $1)" };
	static const char *unary_expressions[] = { "(-$0)", "abs($0)", "(1.0 - $0)", "clamp($0, 0.0, 1.0)", "floor($0)", "ceil($0)", "round($0)", "fract($0)", "sign($0)", "sqrt($0)", "exp($0)", "log($0)", "sin($0)", "cos($0)", "tan($0)" };
	static const char *vector_expressions[] = { "length($0)", "distance($0, $1)", "dot($0, $1)", "cross($0, $1)", nullptr };

	LocalVector<MathCase> cases;
	// `p_lines` are statements as they are; `p_results` are the expressions the outputs are set to.
	const auto add = [&](const Ref<VFXOperator> &p_op, const Vector<String> &p_lines, const Vector<String> &p_results) {
		MathCase entry;
		entry.op = p_op;
		for (const String &line : p_lines) {
			entry.lines.push_back(line);
		}
		for (const String &result : p_results) {
			entry.lines.push_back(" = " + result + ";");
		}
		cases.push_back(entry);
	};
	const LocalVector<int> types = enum_values("VFXOperator", "PortType");
	for (const int type : types) {
		const VFXOperator::PortType port_type = VFXOperator::PortType(type);
		const String glsl = VFXOperator::get_glsl_type(port_type);
		for (const int operation : enum_values("VFXOperatorBinary", "Operation")) {
			Ref<VFXOperatorBinary> op;
			op.instantiate();
			op->set_operation(VFXOperatorBinary::Operation(operation));
			op->set_type(port_type);
			add(op, {}, { binary_expressions[operation] });
		}
		for (const int operation : enum_values("VFXOperatorUnary", "Operation")) {
			Ref<VFXOperatorUnary> op;
			op.instantiate();
			op->set_operation(VFXOperatorUnary::Operation(operation));
			op->set_type(port_type);
			add(op, {}, { unary_expressions[operation] });
		}
		Ref<VFXOperatorMix> mix;
		mix.instantiate();
		mix->set_type(port_type);
		add(mix, {}, { "mix($0, $1, $2)" });
		// The inputs are x, min and max.
		Ref<VFXOperatorClamp> clamp;
		clamp.instantiate();
		clamp->set_type(port_type);
		add(clamp, {}, { "clamp($0, $1, $2)" });
		// The inputs are edge0, edge1 and x.
		Ref<VFXOperatorSmoothstep> smoothstep;
		smoothstep.instantiate();
		smoothstep->set_type(port_type);
		add(smoothstep, {}, { "smoothstep($0, $1, $2)" });
		// The inputs are x, in_min, in_max, out_min and out_max.
		Ref<VFXOperatorRemap> remap;
		remap.instantiate();
		remap->set_type(port_type);
		add(remap, { "$D = $2 - $1;", "$Z = step(abs($D), " + glsl + "(1e-12));" }, { "mix($3, $4, ($0 - $1) / ($D + $Z) * (" + glsl + "(1.0) - $Z))" });

		if (port_type == VFXOperator::PORT_FLOAT) {
			continue;
		}
		// A float has no components to compose or split.
		Ref<VFXOperatorCompose> compose;
		compose.instantiate();
		compose->set_type(port_type);
		const int components = port_type == VFXOperator::PORT_VECTOR2 ? 2 : (port_type == VFXOperator::PORT_VECTOR3 ? 3 : 4);
		String arguments;
		for (int i = 0; i < components; i++) {
			arguments += String(i > 0 ? ", " : "") + "$" + itos(i);
		}
		add(compose, {}, { glsl + "(" + arguments + ")" });
		Ref<VFXOperatorSplit> split;
		split.instantiate();
		split->set_type(port_type);
		Vector<String> split_results;
		for (int i = 0; i < components; i++) {
			split_results.push_back(String("$L.") + String::chr("xyzw"[i]));
		}
		add(split, { "$L = $0;" }, split_results);
		if (port_type == VFXOperator::PORT_COLOR) {
			continue;
		}
		for (const int operation : enum_values("VFXOperatorVector", "Operation")) {
			Ref<VFXOperatorVector> op;
			op.instantiate();
			op->set_operation(VFXOperatorVector::Operation(operation));
			op->set_size(port_type);
			if (operation == VFXOperatorVector::OPERATION_NORMALIZE) {
				add(op, { "$L = $0;" }, { "(dot($L, $L) > 0.0 ? normalize($L) : " + glsl + "(0.0))" });
			} else {
				add(op, {}, { vector_expressions[operation] });
			}
		}
	}
	return cases;
}

// An emitter in a system with a maths operator (id 1) read in `p_stage` by a sink for each of
// its outputs. The operator is fed by operators of the right type: its required inputs by
// Attribute operators and, if `p_feed_all`, every input by a Constant operator (ids 2, 3, ... in
// the order of the inputs, whose outputs are the uniforms `o2_value`, `o3_value`, ...).
struct MathGraph {
	Ref<VFXSystem> system;
	Ref<VFXEmitter> emitter;
	Ref<VFXOperator> op;

	MathGraph(const Ref<VFXOperator> &p_operator, VFXBlock::Stage p_stage, bool p_feed_all = false) {
		system = make_input_system();
		emitter = make_emitter();
		system->add_emitter(emitter);
		op = p_operator;
		emitter->add_operator(op, 1);
		int next_id = 2;
		LocalVector<VFXOperator::Port> inputs;
		op->get_input_ports(inputs);
		for (const VFXOperator::Port &input : inputs) {
			// The operator is reused: the links of an earlier graph are gone.
			op->clear_input_link(input.name);
			if (!input.required && !p_feed_all) {
				continue;
			}
			Ref<VFXOperator> feeder;
			if (input.required && !p_feed_all) {
				Ref<VFXOperatorAttribute> attribute;
				attribute.instantiate();
				if (input.type == VFXOperator::PORT_COLOR) {
					attribute->set_attribute(VFXOperatorAttribute::ATTRIBUTE_COLOR);
				} else {
					attribute->set_attribute(VFXOperatorAttribute::ATTRIBUTE_CUSTOM);
					attribute->set_custom_name("feed_" + VFXOperator::get_port_type_name(input.type));
					attribute->set_custom_type(input.type);
				}
				feeder = attribute;
			} else {
				Ref<VFXOperatorConstant> constant;
				constant.instantiate();
				constant->set_type(input.type);
				feeder = constant;
			}
			emitter->add_operator(feeder, next_id);
			op->set_input_link(input.name, next_id, "value");
			next_id++;
		}
		LocalVector<VFXOperator::Port> outputs;
		op->get_output_ports(outputs);
		for (const VFXOperator::Port &output : outputs) {
			add_sink(emitter, p_stage, 1, output.name, output.type);
		}
	}

	VFXCompileResult compile() const {
		return VFXCompiler::compile(system, 0);
	}
};

// The first name in `p_code` that starts with `p_prefix`: a local the builder numbered.
static String find_local(const String &p_code, const String &p_prefix) {
	const int start = p_code.find(p_prefix);
	if (start == -1) {
		return String();
	}
	int end = start;
	while (end < p_code.length() && is_ascii_identifier_char(p_code[end])) {
		end++;
	}
	return p_code.substr(start, end - start);
}

TEST_CASE("[SceneTree][VFX] Operators: every maths operator compiles") {
	for (const char *name : { "VFXOperatorBinary", "VFXOperatorUnary", "VFXOperatorMix", "VFXOperatorClamp", "VFXOperatorSmoothstep", "VFXOperatorRemap", "VFXOperatorVector", "VFXOperatorCompose", "VFXOperatorSplit" }) {
		CAPTURE(name);
		CHECK(ClassDB::class_exists(name));
	}

	// Binary 9 and Unary 15 operations and 4 single operators of 5 types, Vector 5 operations of 3
	// sizes, Compose and Split of 4 types.
	const LocalVector<MathCase> cases = make_math_cases();
	CHECK(cases.size() == 5 * (9 + 15 + 4) + 15 + 8);

	for (const MathCase &entry : cases) {
		for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
			for (const bool feed_all : { false, true }) {
				MathGraph graph(entry.op, stage, feed_all);
				const VFXCompileResult result = graph.compile();
				INFO(entry.op->get_class(), " ", entry.op->get_operator_name(), " in stage ", int(stage), feed_all ? " with every input fed: " : ": ", String("; ").join(result.errors));
				CHECK(result.errors.is_empty());
				CHECK(is_valid_shader(result.code));
				if (!feed_all) {
					continue;
				}

				// The very code of the operator, over the outputs of the Constants that feed it.
				const String vector_local = find_local(result.code, "vfx_vector_");
				const String d = find_local(result.code, "vfx_remap_d_");
				const String z = find_local(result.code, "vfx_remap_z_");
				for (String line : entry.lines) {
					for (int i = 4; i >= 0; i--) {
						line = line.replace("$" + itos(i), "o" + itos(i + 2) + "_value");
					}
					line = line.replace("$L", vector_local).replace("$D", d).replace("$Z", z);
					INFO(line);
					CHECK(result.code.contains(line));
				}
			}
		}
	}
}

TEST_CASE("[SceneTree][VFX] Operators: maths operators describe their ports") {
	LocalVector<VFXOperator::Port> ports;

	Ref<VFXOperatorBinary> binary;
	binary.instantiate();
	binary->set_type(VFXOperator::PORT_VECTOR3);
	binary->get_input_ports(ports);
	VFX_REQUIRE(ports.size() == 2);
	CHECK(ports[0].name == StringName("a"));
	CHECK(ports[1].name == StringName("b"));
	CHECK(ports[0].type == VFXOperator::PORT_VECTOR3);
	CHECK(ports[0].default_value == Vector4(0, 0, 0, 0));
	CHECK(ports[1].default_value == Vector4(1, 1, 1, 1));
	CHECK_FALSE(ports[0].required);
	// The name follows the operation.
	const char *binary_names[] = { "Add", "Subtract", "Multiply", "Divide", "Min", "Max", "Power", "Modulo", "Step" };
	for (const int operation : enum_values("VFXOperatorBinary", "Operation")) {
		binary->set_operation(VFXOperatorBinary::Operation(operation));
		CHECK(binary->get_operator_name() == binary_names[operation]);
	}

	Ref<VFXOperatorUnary> unary;
	unary.instantiate();
	ports.clear();
	unary->get_input_ports(ports);
	VFX_REQUIRE(ports.size() == 1);
	CHECK(ports[0].name == StringName("x"));
	CHECK(ports[0].required);
	const char *unary_names[] = { "Negate", "Abs", "One Minus", "Saturate", "Floor", "Ceil", "Round", "Fract", "Sign", "Sqrt", "Exp", "Log", "Sin", "Cos", "Tan" };
	for (const int operation : enum_values("VFXOperatorUnary", "Operation")) {
		unary->set_operation(VFXOperatorUnary::Operation(operation));
		CHECK(unary->get_operator_name() == unary_names[operation]);
	}

	Ref<VFXOperatorMix> mix;
	mix.instantiate();
	mix->set_type(VFXOperator::PORT_COLOR);
	ports.clear();
	mix->get_input_ports(ports);
	VFX_REQUIRE(ports.size() == 3);
	CHECK(ports[2].name == StringName("t"));
	CHECK(ports[2].type == VFXOperator::PORT_COLOR);
	CHECK(ports[2].default_value == Vector4(0.5, 0.5, 0.5, 0.5));

	Ref<VFXOperatorClamp> clamp;
	clamp.instantiate();
	ports.clear();
	clamp->get_input_ports(ports);
	VFX_REQUIRE(ports.size() == 3);
	CHECK(ports[0].name == StringName("x"));
	CHECK(ports[0].required);
	CHECK(ports[1].name == StringName("min"));
	CHECK(ports[2].name == StringName("max"));
	CHECK(ports[2].default_value == Vector4(1, 1, 1, 1));

	Ref<VFXOperatorSmoothstep> smoothstep;
	smoothstep.instantiate();
	ports.clear();
	smoothstep->get_input_ports(ports);
	VFX_REQUIRE(ports.size() == 3);
	CHECK(ports[0].name == StringName("edge0"));
	CHECK(ports[1].name == StringName("edge1"));
	CHECK(ports[2].name == StringName("x"));
	CHECK(ports[2].required);

	Ref<VFXOperatorRemap> remap;
	remap.instantiate();
	ports.clear();
	remap->get_input_ports(ports);
	VFX_REQUIRE(ports.size() == 5);
	const char *remap_names[] = { "x", "in_min", "in_max", "out_min", "out_max" };
	for (int i = 0; i < 5; i++) {
		CHECK(ports[i].name == StringName(remap_names[i]));
		CHECK(ports[i].required == (i == 0));
	}

	// A vector operation takes `a`, a two-input one also `b`, and the output type follows it.
	Ref<VFXOperatorVector> vector;
	vector.instantiate();
	CHECK(vector->get_operation() == VFXOperatorVector::OPERATION_LENGTH);
	CHECK(vector->get_size() == VFXOperator::PORT_VECTOR3);
	struct VectorExpectation {
		VFXOperatorVector::Operation operation;
		const char *name;
		uint32_t inputs;
		bool float_output;
	};
	const VectorExpectation expectations[] = {
		{ VFXOperatorVector::OPERATION_LENGTH, "Length", 1, true },
		{ VFXOperatorVector::OPERATION_DISTANCE, "Distance", 2, true },
		{ VFXOperatorVector::OPERATION_DOT, "Dot", 2, true },
		{ VFXOperatorVector::OPERATION_CROSS, "Cross", 2, false },
		{ VFXOperatorVector::OPERATION_NORMALIZE, "Normalize", 1, false },
	};
	vector->set_size(VFXOperator::PORT_VECTOR4);
	for (const VectorExpectation &expectation : expectations) {
		vector->set_operation(expectation.operation);
		CAPTURE(expectation.name);
		CHECK(vector->get_operator_name() == expectation.name);
		ports.clear();
		vector->get_input_ports(ports);
		VFX_REQUIRE(ports.size() == expectation.inputs);
		CHECK(ports[0].name == StringName("a"));
		CHECK(ports[0].required);
		if (expectation.inputs == 2) {
			CHECK(ports[1].name == StringName("b"));
			CHECK_FALSE(ports[1].required);
		}
		// Cross is of Vector3 whatever the size.
		const VFXOperator::PortType vector_type = expectation.operation == VFXOperatorVector::OPERATION_CROSS ? VFXOperator::PORT_VECTOR3 : VFXOperator::PORT_VECTOR4;
		CHECK(ports[0].type == vector_type);
		ports.clear();
		vector->get_output_ports(ports);
		VFX_REQUIRE(ports.size() == 1);
		CHECK(ports[0].name == StringName("result"));
		CHECK(ports[0].type == (expectation.float_output ? VFXOperator::PORT_FLOAT : vector_type));
	}
	// A size that is not a vector is refused.
	ERR_PRINT_OFF;
	vector->set_size(VFXOperator::PORT_FLOAT);
	vector->set_size(VFXOperator::PORT_COLOR);
	ERR_PRINT_ON;
	CHECK(vector->get_size() == VFXOperator::PORT_VECTOR4);
	// The size matters to every operation but Cross.
	CHECK(is_shown(vector.ptr(), "size"));
	vector->set_operation(VFXOperatorVector::OPERATION_CROSS);
	CHECK_FALSE(is_shown(vector.ptr(), "size"));
	CHECK(is_stored(vector.ptr(), "size"));
}

TEST_CASE("[SceneTree][VFX] Operators: maths semantics in source") {
	// Remap guards an empty input range, for a float and per component for a vector.
	for (const VFXOperator::PortType type : { VFXOperator::PORT_FLOAT, VFXOperator::PORT_VECTOR3, VFXOperator::PORT_COLOR }) {
		Ref<VFXOperatorRemap> remap;
		remap.instantiate();
		remap->set_type(type);
		MathGraph graph(remap, VFXBlock::STAGE_UPDATE);
		const VFXCompileResult result = graph.compile();
		const String glsl = VFXOperator::get_glsl_type(type);
		INFO(glsl);
		CHECK(result.errors.is_empty());
		CHECK(is_valid_shader(result.code));
		CHECK(result.code.contains("step(abs("));
		CHECK(result.code.contains(glsl + "(1e-12)"));
		const String z = find_local(result.code, "vfx_remap_z_");
		VFX_REQUIRE(!z.is_empty());
		CHECK(result.code.contains("* (" + glsl + "(1.0) - " + z + ")"));
		// z is declared and set from the range, before the result reads it.
		CHECK(result.code.contains(glsl + " " + z + ";"));
		CHECK(result.code.contains(z + " = step(abs("));
		CHECK(result.code.find(z + " = step(abs(") < result.code.find("* (" + glsl + "(1.0) - " + z + ")"));
	}

	// Normalize keeps a zero vector zero.
	for (const VFXOperator::PortType size : { VFXOperator::PORT_VECTOR2, VFXOperator::PORT_VECTOR3, VFXOperator::PORT_VECTOR4 }) {
		Ref<VFXOperatorVector> normalize;
		normalize.instantiate();
		normalize->set_operation(VFXOperatorVector::OPERATION_NORMALIZE);
		normalize->set_size(size);
		MathGraph graph(normalize, VFXBlock::STAGE_UPDATE);
		const VFXCompileResult result = graph.compile();
		const String glsl = VFXOperator::get_glsl_type(size);
		CHECK(result.errors.is_empty());
		CHECK(is_valid_shader(result.code));
		const String a = find_local(result.code, "vfx_vector_");
		VFX_REQUIRE(!a.is_empty());
		CHECK(result.code.contains("(dot(" + a + ", " + a + ") > 0.0 ? normalize(" + a + ") : " + glsl + "(0.0))"));
	}

	// Compose Color: w is 1 unless it is set, as a uniform like any constant.
	Ref<VFXOperatorCompose> compose;
	compose.instantiate();
	compose->set_type(VFXOperator::PORT_COLOR);
	MathGraph compose_graph(compose, VFXBlock::STAGE_UPDATE);
	const VFXCompileResult compose_result = compose_graph.compile();
	CHECK(compose_result.errors.is_empty());
	CHECK(is_valid_shader(compose_result.code));
	CHECK(compose_result.code.contains("uniform float o1_w;"));
	CHECK(compose_result.code.contains("vec4(o1_x, o1_y, o1_z, o1_w)"));
	const LocalVector<VFXUsedConstant> snapshot = compose_graph.system->get_emitter_constant_snapshot(0);
	VFX_REQUIRE(snapshot.size() == 4);
	CHECK(snapshot[0].uniform == "o1_x");
	CHECK(snapshot[0].value == Vector4(0, 0, 0, 0));
	CHECK(snapshot[3].uniform == "o1_w");
	CHECK(snapshot[3].port == StringName("w"));
	CHECK(snapshot[3].type == VFXOperator::PORT_FLOAT);
	CHECK(snapshot[3].value == Vector4(1, 0, 0, 0));
	// Fewer components, fewer inputs.
	compose->set_type(VFXOperator::PORT_VECTOR2);
	LocalVector<VFXOperator::Port> ports;
	compose->get_input_ports(ports);
	VFX_REQUIRE(ports.size() == 2);
	CHECK(ports[1].name == StringName("y"));
	CHECK(ports[1].type == VFXOperator::PORT_FLOAT);
	CHECK(compose->get_type() == VFXOperator::PORT_VECTOR2);

	// Split Vector2 has an x and a y.
	Ref<VFXOperatorSplit> split;
	split.instantiate();
	split->set_type(VFXOperator::PORT_VECTOR2);
	VFXOperator::Port port;
	CHECK(split->find_output_port("x", port));
	CHECK(split->find_output_port("y", port));
	CHECK(port.type == VFXOperator::PORT_FLOAT);
	CHECK_FALSE(split->find_output_port("z", port));
	CHECK_FALSE(split->find_output_port("w", port));
	MathGraph split_graph(split, VFXBlock::STAGE_UPDATE);
	const VFXCompileResult split_result = split_graph.compile();
	CHECK(split_result.errors.is_empty());
	CHECK(is_valid_shader(split_result.code));
	CHECK(split_result.code.contains(".x;"));
	CHECK(split_result.code.contains(".y;"));
	split->set_type(VFXOperator::PORT_COLOR);
	CHECK(split->find_output_port("w", port));
	ports.clear();
	split->get_input_ports(ports);
	VFX_REQUIRE(ports.size() == 1);
	CHECK(ports[0].name == StringName("vector"));
	CHECK(ports[0].type == VFXOperator::PORT_COLOR);
	CHECK(ports[0].required);

	// Cross ignores the size: its ports are Vector3.
	Ref<VFXOperatorVector> cross;
	cross.instantiate();
	cross->set_operation(VFXOperatorVector::OPERATION_CROSS);
	cross->set_size(VFXOperator::PORT_VECTOR4);
	CHECK(cross->find_input_port("a", port));
	CHECK(port.type == VFXOperator::PORT_VECTOR3);
	CHECK(cross->find_input_port("b", port));
	CHECK(port.type == VFXOperator::PORT_VECTOR3);
	CHECK(cross->find_output_port("result", port));
	CHECK(port.type == VFXOperator::PORT_VECTOR3);
	MathGraph cross_graph(cross, VFXBlock::STAGE_UPDATE);
	const VFXCompileResult cross_result = cross_graph.compile();
	CHECK(cross_result.errors.is_empty());
	CHECK(is_valid_shader(cross_result.code));
	CHECK(cross_result.code.contains("cross("));
	CHECK(cross_result.code.contains("uniform vec3 o1_b;"));

	// The expressions of the binary operations, over the constants of the operator.
	const char *binary_expressions[] = { "(o1_a + o1_b)", "(o1_a - o1_b)", "(o1_a * o1_b)", "(o1_a / o1_b)", "min(o1_a, o1_b)", "max(o1_a, o1_b)", "pow(o1_a, o1_b)", "mod(o1_a, o1_b)", "step(o1_a, o1_b)" };
	for (const int operation : enum_values("VFXOperatorBinary", "Operation")) {
		Ref<VFXOperatorBinary> binary;
		binary.instantiate();
		binary->set_operation(VFXOperatorBinary::Operation(operation));
		MathGraph graph(binary, VFXBlock::STAGE_UPDATE);
		const VFXCompileResult result = graph.compile();
		CAPTURE(operation);
		CHECK(result.errors.is_empty());
		CHECK(result.code.contains(String(" = ") + binary_expressions[operation] + ";"));
	}
}

TEST_CASE("[VFX] Operators: changing operation or type changes the ports and keeps constants") {
	Ref<VFXOperatorBinary> op;
	op.instantiate();
	SIGNAL_WATCH(op.ptr(), "changed");
	SIGNAL_WATCH(op.ptr(), "constant_changed");
	SIGNAL_WATCH(op.ptr(), "property_list_changed");
	CHECK(op->get_operation() == VFXOperatorBinary::OPERATION_ADD);
	CHECK(op->get_type() == VFXOperator::PORT_FLOAT);

	op->set_input_constant("b", Vector4(2, 3, 4, 5));
	SIGNAL_CHECK("constant_changed", { { StringName("b") } });

	op->set_type(VFXOperator::PORT_VECTOR3);
	SIGNAL_CHECK("changed", { {} });
	SIGNAL_CHECK("property_list_changed", { {} });
	SIGNAL_CHECK_FALSE("constant_changed");
	VFXOperator::Port port;
	VFX_REQUIRE(op->find_input_port("b", port));
	CHECK(port.type == VFXOperator::PORT_VECTOR3);
	CHECK(op->get_input_constant("b") == Vector4(2, 3, 4, 5));
	CHECK(VFXOperator::constant_to_variant(op->get_input_constant("b"), port.type) == Variant(Vector3(2, 3, 4)));

	op->set_type(VFXOperator::PORT_FLOAT);
	SIGNAL_CHECK("changed", { {} });
	SIGNAL_CHECK("property_list_changed", { {} });
	VFX_REQUIRE(op->find_input_port("b", port));
	CHECK(port.type == VFXOperator::PORT_FLOAT);
	CHECK(op->get_input_constant("b") == Vector4(2, 3, 4, 5));
	// The same type is not an edit.
	op->set_type(VFXOperator::PORT_FLOAT);
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_CHECK_FALSE("property_list_changed");

	// A new operation is a structural edit, and the constants stay.
	op->set_operation(VFXOperatorBinary::OPERATION_MULTIPLY);
	SIGNAL_CHECK("changed", { {} });
	SIGNAL_CHECK("property_list_changed", { {} });
	SIGNAL_CHECK_FALSE("constant_changed");
	CHECK(op->get_operator_name() == "Multiply");
	CHECK(op->get_input_constant("b") == Vector4(2, 3, 4, 5));
	op->set_operation(VFXOperatorBinary::OPERATION_MULTIPLY);
	SIGNAL_CHECK_FALSE("changed");

	// The same for the other operators that change their ports.
	Ref<VFXOperatorUnary> unary;
	unary.instantiate();
	SIGNAL_WATCH(unary.ptr(), "changed");
	SIGNAL_WATCH(unary.ptr(), "property_list_changed");
	unary->set_operation(VFXOperatorUnary::OPERATION_SIN);
	SIGNAL_CHECK("changed", { {} });
	SIGNAL_CHECK("property_list_changed", { {} });
	CHECK(unary->get_operator_name() == "Sin");

	Ref<VFXOperatorVector> vector;
	vector.instantiate();
	SIGNAL_WATCH(vector.ptr(), "changed");
	SIGNAL_WATCH(vector.ptr(), "property_list_changed");
	vector->set_operation(VFXOperatorVector::OPERATION_DOT);
	SIGNAL_CHECK("changed", { {} });
	SIGNAL_CHECK("property_list_changed", { {} });
	vector->set_input_constant("b", Vector4(1, 2, 3, 4));
	vector->set_size(VFXOperator::PORT_VECTOR4);
	SIGNAL_CHECK("changed", { {} });
	SIGNAL_CHECK("property_list_changed", { {} });
	vector->set_size(VFXOperator::PORT_VECTOR2);
	SIGNAL_DISCARD("changed");
	SIGNAL_DISCARD("property_list_changed");
	CHECK(vector->get_input_constant("b") == Vector4(1, 2, 3, 4));

	Ref<VFXOperatorCompose> compose;
	compose.instantiate();
	SIGNAL_WATCH(compose.ptr(), "changed");
	SIGNAL_WATCH(compose.ptr(), "property_list_changed");
	compose->set_input_constant("z", Vector4(7, 0, 0, 0));
	compose->set_type(VFXOperator::PORT_VECTOR2);
	SIGNAL_CHECK("changed", { {} });
	SIGNAL_CHECK("property_list_changed", { {} });
	compose->set_type(VFXOperator::PORT_VECTOR4);
	CHECK(compose->get_input_constant("z") == Vector4(7, 0, 0, 0));
	// Neither accepts a Float.
	ERR_PRINT_OFF;
	compose->set_type(VFXOperator::PORT_FLOAT);
	ERR_PRINT_ON;
	CHECK(compose->get_type() == VFXOperator::PORT_VECTOR4);
}

TEST_CASE("[SceneTree][VFX] Operators: typed operators share the type setting") {
	CHECK(ClassDB::class_exists("VFXOperatorTyped"));
	CHECK_FALSE(ClassDB::can_instantiate("VFXOperatorTyped"));

	// Every operator of one type, with the first type it accepts and the one it starts with.
	struct Expectation {
		const char *name;
		VFXOperator::PortType minimum;
		VFXOperator::PortType initial;
	};
	const Expectation expectations[] = {
		{ "VFXOperatorConstant", VFXOperator::PORT_FLOAT, VFXOperator::PORT_FLOAT },
		{ "VFXOperatorRandom", VFXOperator::PORT_FLOAT, VFXOperator::PORT_FLOAT },
		{ "VFXOperatorBinary", VFXOperator::PORT_FLOAT, VFXOperator::PORT_FLOAT },
		{ "VFXOperatorUnary", VFXOperator::PORT_FLOAT, VFXOperator::PORT_FLOAT },
		{ "VFXOperatorMix", VFXOperator::PORT_FLOAT, VFXOperator::PORT_FLOAT },
		{ "VFXOperatorClamp", VFXOperator::PORT_FLOAT, VFXOperator::PORT_FLOAT },
		{ "VFXOperatorSmoothstep", VFXOperator::PORT_FLOAT, VFXOperator::PORT_FLOAT },
		{ "VFXOperatorRemap", VFXOperator::PORT_FLOAT, VFXOperator::PORT_FLOAT },
		{ "VFXOperatorCompose", VFXOperator::PORT_VECTOR2, VFXOperator::PORT_VECTOR3 },
		{ "VFXOperatorSplit", VFXOperator::PORT_VECTOR2, VFXOperator::PORT_VECTOR3 },
	};
	for (const Expectation &expectation : expectations) {
		CAPTURE(expectation.name);
		CHECK(ClassDB::is_parent_class(expectation.name, "VFXOperatorTyped"));
		Ref<VFXOperatorTyped> op(Object::cast_to<VFXOperatorTyped>(ClassDB::instantiate(expectation.name)));
		VFX_REQUIRE(op.is_valid());
		CHECK(op->get_type() == expectation.initial);
		CHECK(op->get_min_type() == expectation.minimum);

		// The Inspector offers the types it accepts, by their values.
		List<PropertyInfo> properties;
		op->get_property_list(&properties);
		String hint;
		for (const PropertyInfo &property : properties) {
			if (property.name == "type") {
				hint = property.hint_string;
			}
		}
		CHECK(hint == (expectation.minimum == VFXOperator::PORT_FLOAT ? String("Float,Vector2,Vector3,Vector4,Color") : String("Vector2:1,Vector3:2,Vector4:3,Color:4")));

		// A change of type is a structural edit; the same type is not.
		SIGNAL_WATCH(op.ptr(), "changed");
		SIGNAL_WATCH(op.ptr(), "property_list_changed");
		op->set_type(expectation.initial);
		SIGNAL_CHECK_FALSE("changed");
		SIGNAL_CHECK_FALSE("property_list_changed");
		op->set_type(VFXOperator::PORT_COLOR);
		CHECK(op->get_type() == VFXOperator::PORT_COLOR);
		CHECK(op->get("type") == Variant(int(VFXOperator::PORT_COLOR)));
		SIGNAL_CHECK("changed", { {} });
		SIGNAL_CHECK("property_list_changed", { {} });
		SIGNAL_UNWATCH(op.ptr(), "changed");
		SIGNAL_UNWATCH(op.ptr(), "property_list_changed");

		// A type out of the range is refused.
		ERR_PRINT_OFF;
		op->set_type(VFXOperator::PortType(-1));
		op->set_type(VFXOperator::PortType(VFXOperator::PORT_COLOR + 1));
		if (expectation.minimum != VFXOperator::PORT_FLOAT) {
			op->set_type(VFXOperator::PORT_FLOAT);
		}
		ERR_PRINT_ON;
		CHECK(op->get_type() == VFXOperator::PORT_COLOR);
	}
}

TEST_CASE("[SceneTree][VFX] Operators: sampling and noise compile") {
	for (const char *name : { "VFXOperatorSampleCurve", "VFXOperatorSampleGradient", "VFXOperatorNoise" }) {
		CAPTURE(name);
		CHECK(ClassDB::class_exists(name));
	}

	for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
		CAPTURE(int(stage));

		// A curve of its own: its texture is the shader's.
		Ref<VFXOperatorSampleCurve> own_curve;
		own_curve.instantiate();
		CHECK(own_curve->get_operator_name() == "Sample Curve");
		own_curve->set_curve(make_curve());
		{
			MathGraph graph(own_curve, stage);
			const VFXCompileResult result = graph.compile();
			INFO(String("; ").join(result.errors));
			CHECK(result.errors.is_empty());
			CHECK(is_valid_shader(result.code));
			CHECK(result.code.contains("uniform sampler2D t_0 : repeat_disable;"));
			CHECK(result.code.contains("= texture(t_0, vec2(o1_t, 0.0)).r;"));
			VFX_REQUIRE(result.textures.size() == 1);
			CHECK(result.textures["t_0"] == Ref<Texture2D>(own_curve->get_curve_texture()));
		}

		// A Curve parameter wins over the curve of the operator.
		Ref<VFXOperatorSampleCurve> parameter_curve;
		parameter_curve.instantiate();
		parameter_curve->set_curve(make_curve());
		parameter_curve->set_parameter_name("shape");
		{
			MathGraph graph(parameter_curve, stage);
			graph.system->add_parameter("shape", VFXSystem::PARAM_CURVE, make_curve());
			const VFXCompileResult result = graph.compile();
			INFO(String("; ").join(result.errors));
			CHECK(result.errors.is_empty());
			CHECK(is_valid_shader(result.code));
			CHECK(result.code.contains("uniform sampler2D p_shape"));
			CHECK(result.code.contains("= texture(p_shape, vec2(o1_t, 0.0)).r;"));
			CHECK(result.textures.is_empty());
		}

		// A gradient of its own.
		Ref<VFXOperatorSampleGradient> own_gradient;
		own_gradient.instantiate();
		CHECK(own_gradient->get_operator_name() == "Sample Gradient");
		own_gradient->set_gradient(make_gradient());
		{
			MathGraph graph(own_gradient, stage);
			const VFXCompileResult result = graph.compile();
			INFO(String("; ").join(result.errors));
			CHECK(result.errors.is_empty());
			CHECK(is_valid_shader(result.code));
			CHECK(result.code.contains("= texture(t_0, vec2(o1_t, 0.0));"));
			CHECK(result.code.contains("pow((max("));
			VFX_REQUIRE(result.textures.size() == 1);
			CHECK(result.textures["t_0"] == Ref<Texture2D>(own_gradient->get_gradient_texture()));
		}

		// A Gradient parameter.
		Ref<VFXOperatorSampleGradient> parameter_gradient;
		parameter_gradient.instantiate();
		parameter_gradient->set_parameter_name("fade");
		{
			MathGraph graph(parameter_gradient, stage);
			graph.system->add_parameter("fade", VFXSystem::PARAM_GRADIENT, make_gradient());
			const VFXCompileResult result = graph.compile();
			INFO(String("; ").join(result.errors));
			CHECK(result.errors.is_empty());
			CHECK(is_valid_shader(result.code));
			CHECK(result.code.contains("uniform sampler2D p_fade"));
			CHECK(result.code.contains("= texture(p_fade, vec2(o1_t, 0.0));"));
			CHECK(result.textures.is_empty());
		}

		// Noise of a float and of a vector.
		for (const bool vector : { false, true }) {
			CAPTURE(vector);
			Ref<VFXOperatorNoise> noise;
			noise.instantiate();
			CHECK(noise->get_operator_name() == "Noise");
			noise->set_vector(vector);
			LocalVector<VFXOperator::Port> ports;
			noise->get_output_ports(ports);
			VFX_REQUIRE(ports.size() == 1);
			CHECK(ports[0].name == StringName("value"));
			CHECK(ports[0].type == (vector ? VFXOperator::PORT_VECTOR3 : VFXOperator::PORT_FLOAT));

			MathGraph graph(noise, stage, true);
			const VFXCompileResult result = graph.compile();
			INFO(String("; ").join(result.errors));
			CHECK(result.errors.is_empty());
			CHECK(is_valid_shader(result.code));
			CHECK(result.code.contains("float vfx_noise(vec3 p_position)"));
			const String field = find_local(result.code, "vfx_field_");
			VFX_REQUIRE(!field.is_empty());
			CHECK(result.code.contains(field + " = o2_value * o3_value + o4_value;"));
			if (vector) {
				CHECK(result.code.contains("vec3(vfx_noise(" + field + "), vfx_noise(" + field + " + vec3(31.416, 47.853, 12.793)), vfx_noise(" + field + " + vec3(93.17, 17.4, 61.3)))"));
			} else {
				CHECK(result.code.contains("vfx_noise(" + field + ")"));
				CHECK_FALSE(result.code.contains("vec3(31.416, 47.853, 12.793)"));
			}
		}
	}

	// The inputs of Noise: the position has to be linked.
	Ref<VFXOperatorNoise> noise;
	noise.instantiate();
	LocalVector<VFXOperator::Port> inputs;
	noise->get_input_ports(inputs);
	VFX_REQUIRE(inputs.size() == 3);
	CHECK(inputs[0].name == StringName("position"));
	CHECK(inputs[0].type == VFXOperator::PORT_VECTOR3);
	CHECK(inputs[0].required);
	CHECK(inputs[1].name == StringName("frequency"));
	CHECK(inputs[1].type == VFXOperator::PORT_FLOAT);
	CHECK(inputs[1].default_value.x == 1.0);
	CHECK(inputs[2].name == StringName("offset"));
	CHECK(inputs[2].type == VFXOperator::PORT_VECTOR3);
	CHECK(inputs[2].default_value == Vector4());

	// Nothing to sample.
	Ref<VFXOperatorSampleCurve> no_curve;
	no_curve.instantiate();
	{
		MathGraph graph(no_curve, VFXBlock::STAGE_UPDATE);
		const VFXCompileResult result = graph.compile();
		CHECK(has_error_containing(result.errors, "Sample Curve: No curve."));
	}
	Ref<VFXOperatorSampleGradient> no_gradient;
	no_gradient.instantiate();
	{
		MathGraph graph(no_gradient, VFXBlock::STAGE_INIT);
		const VFXCompileResult result = graph.compile();
		CHECK(has_error_containing(result.errors, "Sample Gradient: No gradient."));
	}

	// A parameter that is missing or of another type.
	Ref<VFXOperatorSampleCurve> bad_curve;
	bad_curve.instantiate();
	bad_curve->set_curve(make_curve());
	bad_curve->set_parameter_name("nope");
	{
		MathGraph graph(bad_curve, VFXBlock::STAGE_UPDATE);
		CHECK(has_error_containing(graph.compile().errors, "Sample Curve: Missing parameter nope."));
		bad_curve->set_parameter_name("speed");
		CHECK(has_error_containing(graph.compile().errors, "Sample Curve: Parameter speed is a Float, not a Curve."));
		graph.system->add_parameter("fade", VFXSystem::PARAM_GRADIENT, make_gradient());
		bad_curve->set_parameter_name("fade");
		CHECK(has_error_containing(graph.compile().errors, "Sample Curve: Parameter fade is a Gradient, not a Curve."));
	}
	Ref<VFXOperatorSampleGradient> bad_gradient;
	bad_gradient.instantiate();
	bad_gradient->set_gradient(make_gradient());
	bad_gradient->set_parameter_name("nope");
	{
		MathGraph graph(bad_gradient, VFXBlock::STAGE_UPDATE);
		CHECK(has_error_containing(graph.compile().errors, "Sample Gradient: Missing parameter nope."));
		bad_gradient->set_parameter_name("origin");
		CHECK(has_error_containing(graph.compile().errors, "Sample Gradient: Parameter origin is a Vector3, not a Gradient."));
	}
}

TEST_CASE("[SceneTree][VFX] Operators: curve edits do not recompile") {
	Ref<VFXSystem> system = make_input_system();
	Ref<VFXEmitter> emitter = make_emitter();
	system->add_emitter(emitter);
	Ref<VFXOperatorSampleCurve> op;
	op.instantiate();
	Ref<Curve> curve = make_curve();
	op->set_curve(curve);
	emitter->add_operator(op, 1);
	add_sink(emitter, VFXBlock::STAGE_UPDATE, 1, "value", VFXOperator::PORT_FLOAT);

	const Ref<Shader> shader = system->get_emitter_shader(0);
	VFX_REQUIRE(shader.is_valid());
	CHECK(system->get_emitter_errors(0).is_empty());
	const String good = shader->get_code();
	MessageQueue::get_singleton()->flush();
	CHECK(shader->get_default_texture_parameter("t_0") == Ref<Texture>(op->get_curve_texture()));

	SIGNAL_WATCH(system.ptr(), "changed");
	SIGNAL_WATCH(system.ptr(), "shaders_changed");

	// Editing the points is the texture's business.
	curve->add_point(Vector2(0.5, 0.25));
	curve->set_point_value(0, 0.5);
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK_FALSE("changed");

	// So is replacing the curve.
	Ref<Curve> other = make_curve();
	op->set_curve(other);
	CHECK(op->get_curve() == other);
	other->add_point(Vector2(0.25, 0.75));
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_CHECK_FALSE("shaders_changed");
	CHECK(system->get_emitter_shader(0) == shader);
	CHECK(shader->get_code() == good);
	CHECK(shader->get_default_texture_parameter("t_0") == Ref<Texture>(op->get_curve_texture()));
	CHECK(op->get_curve_texture()->get_curve() == other);

	// The old curve is let go: editing it does nothing.
	curve->add_point(Vector2(0.75, 0.5));
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK_FALSE("changed");

	// Setting the same curve again is nothing.
	op->set_curve(other);
	SIGNAL_CHECK_FALSE("changed");

	// A parameter name is structural.
	op->set_parameter_name("speed");
	SIGNAL_CHECK("changed", { {} });
	op->set_parameter_name("speed");
	SIGNAL_CHECK_FALSE("changed");
	op->set_parameter_name(StringName());
	SIGNAL_CHECK("changed", { {} });

	// Going from a curve to none changes the code.
	op->set_curve(Ref<Curve>());
	SIGNAL_CHECK("changed", { {} });
	CHECK(op->get_curve_texture()->get_curve().is_null());
	op->set_curve(other);
	SIGNAL_CHECK("changed", { {} });
	CHECK(op->get_curve_texture()->get_curve() == other);

	SIGNAL_UNWATCH(system.ptr(), "shaders_changed");
	SIGNAL_UNWATCH(system.ptr(), "changed");
}

TEST_CASE("[SceneTree][VFX] Operators: gradient edits do not recompile") {
	Ref<VFXOperatorSampleGradient> op;
	op.instantiate();
	Ref<Gradient> gradient = make_gradient();
	SIGNAL_WATCH(op.ptr(), "changed");
	op->set_gradient(gradient);
	SIGNAL_CHECK("changed", { {} });
	CHECK(op->get_gradient_texture()->get_gradient() == gradient);
	CHECK(op->get_gradient_texture()->is_using_hdr());

	gradient->add_point(0.5, Color(1, 0, 0));
	SIGNAL_CHECK_FALSE("changed");
	Ref<Gradient> other = make_gradient();
	op->set_gradient(other);
	SIGNAL_CHECK_FALSE("changed");
	CHECK(op->get_gradient() == other);
	CHECK(op->get_gradient_texture()->get_gradient() == other);
	gradient->add_point(0.25, Color(0, 1, 0));
	SIGNAL_CHECK_FALSE("changed");

	op->set_gradient(Ref<Gradient>());
	SIGNAL_CHECK("changed", { {} });
	op->set_parameter_name("fade");
	SIGNAL_CHECK("changed", { {} });
	SIGNAL_UNWATCH(op.ptr(), "changed");
}

TEST_CASE("[SceneTree][VFX] Operators: sampling operators follow a renamed parameter") {
	Ref<VFXOperatorSampleCurve> curve;
	curve.instantiate();
	curve->set_parameter_name("shape");
	SIGNAL_WATCH(curve.ptr(), "changed");
	CHECK_FALSE(curve->rename_parameter("other", "another"));
	SIGNAL_CHECK_FALSE("changed");
	CHECK(curve->rename_parameter("shape", "profile"));
	CHECK(curve->get_parameter_name() == StringName("profile"));
	SIGNAL_CHECK("changed", { {} });
	SIGNAL_UNWATCH(curve.ptr(), "changed");

	Ref<VFXOperatorSampleGradient> gradient;
	gradient.instantiate();
	gradient->set_parameter_name("fade");
	CHECK_FALSE(gradient->rename_parameter("other", "another"));
	CHECK(gradient->rename_parameter("fade", "tint"));
	CHECK(gradient->get_parameter_name() == StringName("tint"));
}

TEST_CASE("[SceneTree][VFX] Operators: a Texture parameter cannot feed a sampler") {
	Ref<VFXOperatorSampleCurve> curve;
	curve.instantiate();
	curve->set_curve(make_curve());
	curve->set_parameter_name("image");
	{
		MathGraph graph(curve, VFXBlock::STAGE_UPDATE);
		graph.system->add_parameter("image", VFXSystem::PARAM_TEXTURE, Variant());
		CHECK(has_error_containing(graph.compile().errors, "Sample Curve: Parameter image is a Texture, not a Curve."));
	}

	Ref<VFXOperatorSampleGradient> gradient;
	gradient.instantiate();
	gradient->set_gradient(make_gradient());
	gradient->set_parameter_name("image");
	{
		MathGraph graph(gradient, VFXBlock::STAGE_INIT);
		graph.system->add_parameter("image", VFXSystem::PARAM_TEXTURE, Variant());
		CHECK(has_error_containing(graph.compile().errors, "Sample Gradient: Parameter image is a Texture, not a Gradient."));
	}
}

TEST_CASE("[SceneTree][VFX] Operators: Noise needs a position") {
	Ref<VFXOperatorNoise> noise;
	noise.instantiate();
	for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
		CAPTURE(int(stage));
		// The graph links the position (a required input); with it unlinked the compile fails.
		MathGraph graph(noise, stage);
		VFXCompileResult result = graph.compile();
		INFO(String("; ").join(result.errors));
		CHECK(result.errors.is_empty());
		noise->clear_input_link("position");
		result = graph.compile();
		CHECK(has_error_containing(result.errors, "Noise: Input position must be connected."));
		// Frequency and offset have defaults and are not required.
		CHECK_FALSE(has_error_containing(result.errors, "Input frequency"));
		CHECK_FALSE(has_error_containing(result.errors, "Input offset"));
	}
}

TEST_CASE("[SceneTree][VFX] Operators: toggling Noise vector changes its ports") {
	Ref<VFXOperatorNoise> noise;
	noise.instantiate();
	LocalVector<VFXOperator::Port> ports;
	noise->get_output_ports(ports);
	VFX_REQUIRE(ports.size() == 1);
	CHECK(ports[0].type == VFXOperator::PORT_FLOAT);

	SIGNAL_WATCH(noise.ptr(), "changed");
	SIGNAL_WATCH(noise.ptr(), "property_list_changed");
	noise->set_vector(true);
	SIGNAL_CHECK("changed", { {} });
	SIGNAL_CHECK("property_list_changed", { {} });
	ports.clear();
	noise->get_output_ports(ports);
	VFX_REQUIRE(ports.size() == 1);
	CHECK(ports[0].type == VFXOperator::PORT_VECTOR3);

	// The same value is nothing.
	noise->set_vector(true);
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_CHECK_FALSE("property_list_changed");

	noise->set_vector(false);
	SIGNAL_CHECK("changed", { {} });
	SIGNAL_CHECK("property_list_changed", { {} });
	ports.clear();
	noise->get_output_ports(ports);
	VFX_REQUIRE(ports.size() == 1);
	CHECK(ports[0].type == VFXOperator::PORT_FLOAT);
	SIGNAL_UNWATCH(noise.ptr(), "property_list_changed");
	SIGNAL_UNWATCH(noise.ptr(), "changed");
}

TEST_CASE("[SceneTree][VFX] Operators: a curve set after compiling is sampled") {
	Ref<VFXSystem> system = make_input_system();
	Ref<VFXEmitter> emitter = make_emitter();
	system->add_emitter(emitter);
	Ref<VFXOperatorSampleCurve> op;
	op.instantiate();
	emitter->add_operator(op, 1);
	add_sink(emitter, VFXBlock::STAGE_UPDATE, 1, "value", VFXOperator::PORT_FLOAT);

	// Compiled without a curve: nothing to sample, no shader yet.
	CHECK(has_error_containing(system->get_emitter_errors(0), "Sample Curve: No curve."));
	MessageQueue::get_singleton()->flush();

	SIGNAL_WATCH(op.ptr(), "changed");
	const Ref<Curve> curve = make_curve();
	op->set_curve(curve);
	SIGNAL_CHECK("changed", { {} });
	MessageQueue::get_singleton()->flush();

	CHECK(system->get_emitter_errors(0).is_empty());
	const Ref<Shader> shader = system->get_emitter_shader(0);
	VFX_REQUIRE(shader.is_valid());
	CHECK(shader->get_code().contains("= texture(t_0, vec2(o1_t, 0.0)).r;"));
	CHECK(shader->get_default_texture_parameter("t_0") == Ref<Texture>(op->get_curve_texture()));
	CHECK(op->get_curve_texture()->get_curve() == curve);
	SIGNAL_UNWATCH(op.ptr(), "changed");
}

// The operator type a block property is read as when it is linked, as the graph offers it
// (VFXGraphOperators::get_block_input_rows()): a number, vector or colour that is not a choice.
static bool linkable_type(const PropertyInfo &p_info, VFXOperator::PortType &r_type) {
	if (p_info.hint == PROPERTY_HINT_ENUM || p_info.name.begins_with("metadata/")) {
		return false;
	}
	switch (p_info.type) {
		case Variant::FLOAT:
			r_type = VFXOperator::PORT_FLOAT;
			return true;
		case Variant::VECTOR2:
			r_type = VFXOperator::PORT_VECTOR2;
			return true;
		case Variant::VECTOR3:
			r_type = VFXOperator::PORT_VECTOR3;
			return true;
		case Variant::VECTOR4:
			r_type = VFXOperator::PORT_VECTOR4;
			return true;
		case Variant::COLOR:
			r_type = VFXOperator::PORT_COLOR;
			return true;
		default:
			return false;
	}
}

TEST_CASE("[SceneTree][VFX] Operators: every linkable property a block shows reads its link") {
	LocalVector<StringName> inheriters;
	ClassDB::get_inheriters_from_class("VFXBlock", inheriters);
	Vector<String> classes;
	for (const StringName &name : inheriters) {
		if (String(name).begins_with("VFXBlock") && ClassDB::can_instantiate(name)) {
			classes.push_back(name);
		}
	}
	classes.sort();
	// A new block class is checked too; this only notices one going missing.
	CHECK(classes.size() >= 17);

	int linked_count = 0;
	HashSet<String> read;
	for (const String &class_name : classes) {
		const Ref<VFXBlock> probe = Object::cast_to<VFXBlock>(ClassDB::instantiate(class_name));
		VFX_REQUIRE(probe.is_valid());
		// Every value of every choice (an enum) the code depends on, and with and without
		// surface_only: a property read only in some of them is shown only in those.
		LocalVector<StringName> choices;
		LocalVector<int> choice_counts;
		List<PropertyInfo> probe_properties;
		probe->get_property_list(&probe_properties);
		for (const PropertyInfo &property : probe_properties) {
			if (property.type == Variant::INT && property.hint == PROPERTY_HINT_ENUM && (property.usage & PROPERTY_USAGE_STORAGE)) {
				choices.push_back(property.name);
				choice_counts.push_back(property.hint_string.split(",").size());
			}
		}
		int combinations = 1;
		for (const int count : choice_counts) {
			combinations *= count;
		}
		for (int combination = 0; combination < combinations; combination++) {
			for (const bool surface_only : { false, true }) {
				auto make = [&]() {
					Ref<VFXBlock> block = Object::cast_to<VFXBlock>(ClassDB::instantiate(class_name));
					int rest = combination;
					for (uint32_t i = 0; i < choices.size(); i++) {
						block->set(choices[i], rest % choice_counts[i]);
						rest /= choice_counts[i];
					}
					block->set("surface_only", surface_only);
					block->set("attribute_name", "heat");
					return block;
				};
				List<PropertyInfo> properties;
				make()->get_property_list(&properties);
				for (const PropertyInfo &property : properties) {
					VFXOperator::PortType type = VFXOperator::PORT_FLOAT;
					if (!linkable_type(property, type) || !(property.usage & PROPERTY_USAGE_EDITOR)) {
						continue;
					}
					for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
						if (!(probe->get_supported_stages() & stage)) {
							continue;
						}
						CAPTURE(class_name);
						CAPTURE(combination);
						CAPTURE(surface_only);
						CAPTURE(property.name);
						CAPTURE(int(stage));
						Ref<VFXSystem> system;
						system.instantiate();
						Ref<VFXEmitter> emitter = make_emitter();
						system->add_emitter(emitter);
						Ref<VFXOperatorConstant> constant;
						constant.instantiate();
						constant->set_type(type);
						emitter->add_operator(constant, 1);
						const Ref<VFXBlock> block = make();
						block->link_property(property.name, 1, "value");
						emitter->add_block(stage, block);
						const VFXCompileResult result = VFXCompiler::compile(system, 0);
						CHECK(result.errors.is_empty());
						CHECK(is_valid_shader(result.code));
						// The shown property reads the operator, whatever its own value is.
						CHECK(result.code.contains("o1_value"));
						linked_count++;
						read.insert(class_name + "." + String(property.name));
					}
				}
			}
		}
	}
	CHECK(linked_count >= 80);
	// The one the default constant used to hide.
	CHECK(read.has("VFXBlockAttract.kill_radius"));
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[VFX] Operators: one conversion rule") {
	constexpr int TYPE_COUNT = 5;
	for (int from = 0; from < TYPE_COUNT; from++) {
		for (int to = 0; to < TYPE_COUNT; to++) {
			const VFXOperator::PortType from_type = VFXOperator::PortType(from);
			const VFXOperator::PortType to_type = VFXOperator::PortType(to);
			const bool vector4_color = (from_type == VFXOperator::PORT_VECTOR4 && to_type == VFXOperator::PORT_COLOR) || (from_type == VFXOperator::PORT_COLOR && to_type == VFXOperator::PORT_VECTOR4);
			const bool expected = from == to || from_type == VFXOperator::PORT_FLOAT || vector4_color;
			INFO(VFXOperator::get_port_type_name(from_type), " -> ", VFXOperator::get_port_type_name(to_type));
			CHECK(VFXOperator::can_convert(from_type, to_type) == expected);
		}
	}
	// Spelled out once more, so a wrong expectation above shows.
	CHECK(VFXOperator::can_convert(VFXOperator::PORT_FLOAT, VFXOperator::PORT_COLOR));
	CHECK(VFXOperator::can_convert(VFXOperator::PORT_VECTOR4, VFXOperator::PORT_COLOR));
	CHECK(VFXOperator::can_convert(VFXOperator::PORT_COLOR, VFXOperator::PORT_VECTOR4));
	CHECK_FALSE(VFXOperator::can_convert(VFXOperator::PORT_VECTOR3, VFXOperator::PORT_FLOAT));
	CHECK_FALSE(VFXOperator::can_convert(VFXOperator::PORT_VECTOR2, VFXOperator::PORT_VECTOR3));
	CHECK_FALSE(VFXOperator::can_convert(VFXOperator::PORT_VECTOR3, VFXOperator::PORT_COLOR));
}

// The menu category of each operator class of the module.
static HashMap<String, String> get_expected_categories() {
	return {
		{ "VFXOperatorConstant", "Inputs" },
		{ "VFXOperatorParameter", "Inputs" },
		{ "VFXOperatorAttribute", "Inputs" },
		{ "VFXOperatorCollision", "Inputs" },
		{ "VFXOperatorTime", "Inputs" },
		{ "VFXOperatorRandom", "Inputs" },
		{ "VFXOperatorBinary", "Math" },
		{ "VFXOperatorUnary", "Math" },
		{ "VFXOperatorMix", "Math" },
		{ "VFXOperatorClamp", "Math" },
		{ "VFXOperatorSmoothstep", "Math" },
		{ "VFXOperatorRemap", "Math" },
		{ "VFXOperatorVector", "Vector" },
		{ "VFXOperatorCompose", "Vector" },
		{ "VFXOperatorSplit", "Vector" },
		{ "VFXOperatorSampleCurve", "Sampling" },
		{ "VFXOperatorSampleGradient", "Sampling" },
		{ "VFXOperatorNoise", "Sampling" },
	};
}

TEST_CASE("[VFX] Operators: every operator has a menu category") {
	const HashMap<String, String> expected = get_expected_categories();

	LocalVector<StringName> inheriters;
	ClassDB::get_inheriters_from_class("VFXOperator", inheriters);
	int checked = 0;
	for (const StringName &class_name : inheriters) {
		// Not the operators other tests register.
		if (!String(class_name).begins_with("VFXOperator") || !ClassDB::can_instantiate(class_name)) {
			continue;
		}
		INFO(String(class_name));
		const Ref<VFXOperator> op = Object::cast_to<VFXOperator>(ClassDB::instantiate(class_name));
		VFX_REQUIRE(op.is_valid());
		const String category = op->get_operator_category();
		CHECK((category == "Inputs" || category == "Math" || category == "Vector" || category == "Sampling"));
		const String *mapped = expected.getptr(String(class_name));
		CHECK_MESSAGE(mapped != nullptr, "The class is not in the expected mapping.");
		if (mapped) {
			CHECK(category == *mapped);
		}
		checked++;
	}
	// A class of the mapping that is not registered is as wrong as an unmapped one.
	CHECK(checked == int(expected.size()));
}

#ifdef TOOLS_ENABLED

// The row of `p_node` (a direct child) with a label or button that reads `p_text`, or null.
static Control *find_graph_row(GraphNode *p_node, const String &p_text) {
	for (int i = 0; i < p_node->get_child_count(false); i++) {
		Node *row = p_node->get_child(i, false);
		for (int j = 0; j < row->get_child_count(false); j++) {
			const Node *child = row->get_child(j, false);
			const Label *label = Object::cast_to<Label>(child);
			const Button *button = Object::cast_to<Button>(child);
			if ((label && label->get_text() == p_text) || (button && button->get_text() == p_text)) {
				return Object::cast_to<Control>(row);
			}
		}
	}
	return nullptr;
}

// The input port of `p_node` that the only connection into it ends at, or -1.
static int find_input_connection(VFXGraph *p_graph, GraphNode *p_node, String &r_from) {
	int ret = -1;
	for (const Ref<GraphEdit::Connection> &connection : p_graph->get_connections()) {
		if (connection->to_node == p_node->get_name()) {
			CHECK(ret == -1);
			ret = connection->to_port;
			r_from = connection->from_node;
		}
	}
	return ret;
}

TEST_CASE("[SceneTree][VFX] Operators: a block input port sits on its sub-row") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> emitter = make_emitter(VFXEmitter::SPAWN_RATE, 2.0);
	Ref<VFXOutputBillboard> output;
	output.instantiate();
	emitter->set_output(output);
	Ref<VFXBlockVelocity> velocity;
	velocity.instantiate();
	emitter->add_block(VFXBlock::STAGE_INIT, velocity);
	// A block row right below the sub-rows: a port one row off would land on it.
	Ref<VFXBlockLifetime> lifetime;
	lifetime.instantiate();
	emitter->add_block(VFXBlock::STAGE_INIT, lifetime);
	Ref<VFXOperatorConstant> constant;
	constant.instantiate();
	const int id = emitter->add_operator(constant);
	velocity->link_property("speed_max", id, "value");
	system->add_emitter(emitter);

	VFXGraph *graph = memnew(VFXGraph);
	SceneTree::get_singleton()->get_root()->add_child(graph);
	graph->set_system(system);

	const String linked_text = String::utf8("speed_max ←");
	for (const bool expanded : { false, true }) {
		CAPTURE(expanded);
		if (expanded) {
			graph->set_block_expanded(0, VFXBlock::STAGE_INIT, 0, true);
			MessageQueue::get_singleton()->flush(); // The deferred rebuild.
		}
		CHECK(graph->is_block_expanded(0, VFXBlock::STAGE_INIT, 0) == expanded);
		GraphNode *initialize = graph->get_context_node(0, VFXGraph::CONTEXT_INITIALIZE);
		REQUIRE(initialize);
		Control *row = find_graph_row(initialize, linked_text);
		REQUIRE(row);
		const int slot = row->get_index(false);
		CHECK(initialize->is_slot_enabled_left(slot));
		CHECK(initialize->get_slot_type_left(slot) == VFXGraph::PORT_TYPE_VALUE + VFXOperator::PORT_FLOAT);
		// The block rows around the sub-rows have no port.
		const Control *velocity_row = find_graph_row(initialize, "Velocity");
		const Control *lifetime_row = find_graph_row(initialize, "Lifetime");
		REQUIRE(velocity_row);
		REQUIRE(lifetime_row);
		CHECK(velocity_row->get_index(false) < slot);
		CHECK(lifetime_row->get_index(false) > slot);
		CHECK_FALSE(initialize->is_slot_enabled_left(velocity_row->get_index(false)));
		CHECK_FALSE(initialize->is_slot_enabled_left(lifetime_row->get_index(false)));
		if (expanded) {
			CHECK(initialize->get_input_port_count() > 1);
			const Control *speed_min_row = find_graph_row(initialize, "speed_min");
			REQUIRE(speed_min_row);
			CHECK(initialize->is_slot_enabled_left(speed_min_row->get_index(false)));
		} else {
			CHECK(initialize->get_input_port_count() == 1);
		}

		// The link ends at the port drawn on the speed_max row.
		String from;
		const int port = find_input_connection(graph, initialize, from);
		REQUIRE(port >= 0);
		CHECK(initialize->get_input_port_slot(port) == slot);
		CHECK(from == vformat("o0_%d", id));

		// The operator stands under the Output node, left-aligned with the column.
		const GraphNode *operator_node = graph->get_operator_node(0, id);
		const GraphNode *output_node = graph->get_context_node(0, VFXGraph::CONTEXT_OUTPUT);
		REQUIRE(operator_node);
		CHECK(operator_node->get_name() == StringName(vformat("o0_%d", id)));
		CHECK(operator_node->get_position_offset().x == doctest::Approx(output_node->get_position_offset().x));
		CHECK(operator_node->get_position_offset().y > output_node->get_position_offset().y + output_node->get_size().y);
	}

	SceneTree::get_singleton()->get_root()->remove_child(graph);
	memdelete(graph);
}

// The edits themselves are EditorUndoRedoManager actions, which need the editor (EditorNode): they
// are checked in the editor. What decides them is checked here.
TEST_CASE("[SceneTree][VFX] Operators: the graph refuses the connections the compiler would reject") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> emitter = make_emitter(VFXEmitter::SPAWN_RATE, 2.0);
	Ref<VFXOutputBillboard> output;
	output.instantiate();
	emitter->set_output(output);
	Ref<VFXBlockVelocity> velocity;
	velocity.instantiate();
	emitter->add_block(VFXBlock::STAGE_INIT, velocity);
	Ref<VFXOperatorRandom> random;
	random.instantiate();
	Ref<VFXOperatorBinary> add;
	add.instantiate();
	Ref<VFXOperatorCompose> compose;
	compose.instantiate();
	compose->set_type(VFXOperator::PORT_VECTOR3);
	Ref<VFXOperatorBinary> multiply;
	multiply.instantiate();
	multiply->set_operation(VFXOperatorBinary::OPERATION_MULTIPLY);
	Ref<VFXOperatorConstant> constant;
	constant.instantiate();
	Ref<VFXOperatorMix> mix;
	mix.instantiate();
	mix->set_type(VFXOperator::PORT_VECTOR3);
	REQUIRE(emitter->add_operator(random) == 1);
	REQUIRE(emitter->add_operator(add) == 2);
	REQUIRE(emitter->add_operator(compose) == 3);
	REQUIRE(emitter->add_operator(multiply) == 4);
	REQUIRE(emitter->add_operator(constant) == 5);
	REQUIRE(emitter->add_operator(mix) == 6);
	// 2 -> 4, and a linked block input (so it has a port while collapsed).
	multiply->set_input_link("a", 2, "result");
	velocity->link_property("speed_max", 1, "value");
	system->add_emitter(emitter);

	Ref<VFXEmitter> other = make_emitter(VFXEmitter::SPAWN_RATE, 2.0);
	Ref<VFXOutputBillboard> other_output;
	other_output.instantiate();
	other->set_output(other_output);
	Ref<VFXOperatorConstant> other_constant;
	other_constant.instantiate();
	REQUIRE(other->add_operator(other_constant) == 1);
	system->add_emitter(other);

	VFXGraph *graph = memnew(VFXGraph);
	SceneTree::get_singleton()->get_root()->add_child(graph);
	graph->set_system(system);
	MessageQueue::get_singleton()->flush();

	SUBCASE("By id") {
		CHECK(graph->can_connect(0, 1, "value", 2, "a"));
		CHECK(graph->can_connect(0, 1, "value", 3, "x"));
		// Conversions: a Float to a Vector3, not a Vector3 to a Float.
		CHECK(graph->can_connect(0, 1, "value", 6, "a"));
		CHECK_FALSE(graph->can_connect(0, 3, "vector", 2, "a"));
		CHECK(graph->can_connect(0, 3, "vector", 6, "b"));
		// Cycles: 4 reads 2, so 2 cannot read 4; nor can an operator read itself.
		CHECK_FALSE(graph->can_connect(0, 4, "result", 2, "b"));
		CHECK_FALSE(graph->can_connect(0, 2, "result", 2, "a"));
		CHECK(graph->can_connect(0, 2, "result", 4, "b"));
		// Ports that do not exist, or take no link (the Constant's value).
		CHECK_FALSE(graph->can_connect(0, 1, "nope", 2, "a"));
		CHECK_FALSE(graph->can_connect(0, 1, "value", 2, "nope"));
		CHECK_FALSE(graph->can_connect(0, 1, "value", 5, "value"));
		// Operators of another emitter, and emitters that do not exist.
		CHECK_FALSE(graph->can_connect(1, 2, "result", 1, "value"));
		CHECK_FALSE(graph->can_connect(0, 1, "value", 7, "a"));
		CHECK_FALSE(graph->can_connect(2, 1, "value", 2, "a"));
	}

	SUBCASE("While dragging") {
		// Ports: an operator's outputs in order; its left ports are its linkable inputs.
		CHECK(graph->is_node_hover_valid("o0_1", 0, "o0_2", 0));
		CHECK(graph->is_node_hover_valid("o0_1", 0, "o0_2", 1));
		CHECK_FALSE(graph->is_node_hover_valid("o0_3", 0, "o0_2", 0)); // Vector3 into a Float.
		CHECK_FALSE(graph->is_node_hover_valid("o0_4", 0, "o0_2", 1)); // A cycle.
		CHECK_FALSE(graph->is_node_hover_valid("o1_1", 0, "o0_2", 0)); // Another emitter.
		// The block input (speed_max, the only port of the collapsed Initialize node).
		GraphNode *initialize = graph->get_context_node(0, VFXGraph::CONTEXT_INITIALIZE);
		REQUIRE(initialize);
		REQUIRE(initialize->get_input_port_count() == 1);
		CHECK(graph->is_node_hover_valid("o0_2", 0, initialize->get_name(), 0));
		CHECK_FALSE(graph->is_node_hover_valid("o0_3", 0, initialize->get_name(), 0));
		CHECK_FALSE(graph->is_node_hover_valid("o1_1", 0, initialize->get_name(), 0));
		// Event links still connect an Update node to another emitter's Spawn node.
		CHECK(graph->is_node_hover_valid(graph->get_context_node(0, VFXGraph::CONTEXT_UPDATE)->get_name(), 0, graph->get_context_node(1, VFXGraph::CONTEXT_SPAWN)->get_name(), 0));
		CHECK_FALSE(graph->is_node_hover_valid(graph->get_context_node(0, VFXGraph::CONTEXT_UPDATE)->get_name(), 0, graph->get_context_node(0, VFXGraph::CONTEXT_SPAWN)->get_name(), 0));
	}

	SUBCASE("Operator classes and the Add Operator menu") {
		const PackedStringArray classes = graph->get_operator_classes();
		// Operator classes registered by other tests (RoundTripOperator) are under "Other".
		int test_classes = 0;
		for (const String &class_name : classes) {
			test_classes += class_name.begins_with("VFXOperator") ? 0 : 1;
		}
		CAPTURE(String(", ").join(classes));
		CHECK(classes.size() == 18 + test_classes);
		for (const char *name : { "VFXOperatorConstant", "VFXOperatorParameter", "VFXOperatorAttribute", "VFXOperatorCollision", "VFXOperatorTime", "VFXOperatorRandom",
					 "VFXOperatorBinary", "VFXOperatorUnary", "VFXOperatorMix", "VFXOperatorClamp", "VFXOperatorSmoothstep", "VFXOperatorRemap", "VFXOperatorVector",
					 "VFXOperatorCompose", "VFXOperatorSplit", "VFXOperatorSampleCurve", "VFXOperatorSampleGradient", "VFXOperatorNoise" }) {
			CAPTURE(name);
			CHECK(classes.has(name));
		}
		// By the name a new one shows: "Add" (Binary) before "Time" (other tests' classes may
		// come anywhere around them).
		CHECK(classes.find("VFXOperatorBinary") < classes.find("VFXOperatorTime"));

		PopupMenu *menu = graph->get_add_operator_menu();
		REQUIRE(menu);
		const char *groups[] = { "Inputs", "Math", "Vector", "Sampling" };
		const int counts[] = { 6, 9 + 15 + 4, 5 + 2, 3 };
		int item = 0;
		for (int g = 0; g < 4; g++) {
			// A title, then the groups.
			while (item < menu->get_item_count() && !menu->get_item_submenu_node(item)) {
				item++;
			}
			REQUIRE(item < menu->get_item_count());
			CHECK(menu->get_item_text(item) == groups[g]);
			CHECK(menu->get_item_submenu_node(item)->get_item_count() == counts[g]);
			item++;
		}
		PackedStringArray math;
		PopupMenu *math_menu = nullptr;
		for (int i = 0; i < menu->get_item_count(); i++) {
			if (menu->get_item_text(i) == "Math") {
				math_menu = menu->get_item_submenu_node(i);
			}
		}
		REQUIRE(math_menu);
		for (int i = 0; i < math_menu->get_item_count(); i++) {
			math.push_back(math_menu->get_item_text(i));
		}
		CHECK(math.has("Multiply"));
		CHECK(math.has("One Minus"));
		CHECK(math.has("Smoothstep"));
		CHECK_FALSE(math.has("Cross"));

		// Not an operator class: nothing is added (no action is made).
		CHECK(graph->add_operator(0, "VFXBlockVelocity", Vector2()) == -1);
		CHECK(graph->add_operator(0, "VFXOperator", Vector2()) == -1);
		CHECK(emitter->get_operator_ids().size() == 6);
	}

	SceneTree::get_singleton()->get_root()->remove_child(graph);
	memdelete(graph);
}

TEST_CASE("[SceneTree][VFX] Operators: the add menu groups by category") {
	const HashMap<String, String> expected = get_expected_categories();
	VFXOperatorMenu *menu = memnew(VFXOperatorMenu);
	menu->fill();
	PopupMenu *popup = menu->get_popup();
	VFX_REQUIRE(popup);

	// The submenus, in the order of the items.
	PackedStringArray titles;
	LocalVector<PopupMenu *> submenus;
	for (int i = 0; i < popup->get_item_count(); i++) {
		if (popup->get_item_submenu_node(i)) {
			titles.push_back(popup->get_item_text(i));
			submenus.push_back(popup->get_item_submenu_node(i));
		}
	}
	CAPTURE(String(", ").join(titles));
	// Classes of other tests (a category of their own) may come after the four.
	VFX_REQUIRE(titles.size() >= 4);
	const char *groups[] = { "Inputs", "Math", "Vector", "Sampling" };
	for (int g = 0; g < 4; g++) {
		CAPTURE(groups[g]);
		CHECK(titles[g] == groups[g]);
		// Every item is an operator of the category, named as the operator names itself ...
		HashSet<String> listed;
		for (int i = 0; i < submenus[g]->get_item_count(); i++) {
			const int id = submenus[g]->get_item_id(i);
			const String class_name = menu->get_item_class(id);
			INFO(class_name);
			const String *mapped = expected.getptr(class_name);
			CHECK_MESSAGE(mapped != nullptr, "The class is not in the expected mapping.");
			if (mapped) {
				CHECK(*mapped == groups[g]);
			}
			const Ref<VFXOperator> op = VFXGraphOperators::instantiate_operator(class_name, menu->get_item_operation(id));
			VFX_REQUIRE(op.is_valid());
			CHECK(submenus[g]->get_item_text(i) == op->get_operator_name());
			listed.insert(class_name);
		}
		// ... and every operator of the category is there.
		for (const KeyValue<String, String> &entry : expected) {
			if (entry.value == groups[g]) {
				INFO(entry.key);
				CHECK(listed.has(entry.key));
			}
		}
	}

	// Choosing an item reports its class, and its operation where the class has them.
	int multiply = -1;
	for (int i = 0; i < submenus[1]->get_item_count(); i++) {
		if (submenus[1]->get_item_text(i) == "Multiply") {
			multiply = submenus[1]->get_item_id(i);
		}
	}
	VFX_REQUIRE(multiply >= 0);
	SIGNAL_WATCH(menu, "operator_chosen");
	submenus[1]->emit_signal(SceneStringName(id_pressed), multiply);
	Array chosen;
	chosen.push_back(StringName("VFXOperatorBinary"));
	chosen.push_back(int(VFXOperatorBinary::OPERATION_MULTIPLY));
	Array emissions;
	emissions.push_back(chosen);
	SIGNAL_CHECK("operator_chosen", emissions);
	SIGNAL_UNWATCH(menu, "operator_chosen");

	memdelete(popup);
	memdelete(menu);
}

TEST_CASE("[VFX] Operators: a copied emitter moves the placed operators with its column") {
	Ref<VFXEmitter> source;
	source.instantiate();
	Ref<VFXOperatorConstant> placed;
	placed.instantiate();
	placed->set_meta("_vfx_graph_position", Vector2(100, 400));
	Ref<VFXOperatorConstant> unplaced;
	unplaced.instantiate();
	source->add_operator(placed, 1);
	source->add_operator(unplaced, 3);

	const Ref<VFXEmitter> copy = VFXGraph::copy_emitter(source, Vector2(560, -20));
	VFX_REQUIRE(copy.is_valid());
	const Ref<VFXOperator> copied_placed = copy->get_operator(1);
	const Ref<VFXOperator> copied_unplaced = copy->get_operator(3);
	VFX_REQUIRE(copied_placed.is_valid());
	VFX_REQUIRE(copied_unplaced.is_valid());
	CHECK(copied_placed != placed);
	CHECK(copy->get_next_operator_id() == source->get_next_operator_id());
	// Next to the copy's own column, not on top of the source's operator.
	CHECK(copied_placed->get_meta("_vfx_graph_position", Variant()) == Variant(Vector2(660, 380)));
	CHECK(placed->get_meta("_vfx_graph_position", Variant()) == Variant(Vector2(100, 400)));
	// One without a saved position keeps the default layout under its column.
	CHECK_FALSE(copied_unplaced->has_meta("_vfx_graph_position"));
}

TEST_CASE("[VFX] Operators: a moved column takes its placed operators along") {
	Ref<VFXEmitter> emitter;
	emitter.instantiate();
	Ref<VFXOperatorConstant> placed;
	placed.instantiate();
	placed->set_meta("_vfx_graph_position", Vector2(100, 400));
	Ref<VFXOperatorConstant> unplaced;
	unplaced.instantiate();
	Ref<VFXOperatorConstant> dragged;
	dragged.instantiate();
	dragged->set_meta("_vfx_graph_position", Vector2(50, 50));
	emitter->add_operator(placed, 1);
	emitter->add_operator(unplaced, 2);
	emitter->add_operator(dragged, 3);

	HashSet<ObjectID> already_moved;
	already_moved.insert(dragged->get_instance_id());
	LocalVector<VFXGraphOperators::PositionChange> moves;
	VFXGraphOperators::get_column_follow_moves(emitter, Vector2(200, -20), already_moved, moves);

	// Only the placed one that the drag did not move: from its saved place by the column's delta.
	VFX_REQUIRE(moves.size() == 1);
	CHECK(moves[0].op == placed);
	CHECK(moves[0].position == Vector2(300, 380));
	CHECK(moves[0].old_position == Variant(Vector2(100, 400)));
	// Nothing is saved by the helper itself.
	CHECK(placed->get_meta("_vfx_graph_position", Variant()) == Variant(Vector2(100, 400)));
	CHECK_FALSE(unplaced->has_meta("_vfx_graph_position"));

	// A null emitter and no delta change nothing.
	moves.clear();
	VFXGraphOperators::get_column_follow_moves(Ref<VFXEmitter>(), Vector2(200, -20), already_moved, moves);
	CHECK(moves.is_empty());
	VFXGraphOperators::get_column_follow_moves(emitter, Vector2(), HashSet<ObjectID>(), moves);
	CHECK(moves.is_empty());
}

TEST_CASE("[VFX] Operators: an operator added from an input feeds it by an output of its own type first") {
	Ref<VFXOperatorCollision> collision;
	collision.instantiate();
	LocalVector<VFXOperator::Port> outputs;
	collision->get_output_ports(outputs);
	VFX_REQUIRE(outputs.size() == 3);

	// A Vector3 input: `normal` (exact), not `collided` (a Float, which converts too).
	const VFXOperator::Port *feeding = VFXGraphOperators::find_feeding_output(outputs, VFXOperator::PORT_VECTOR3);
	VFX_REQUIRE(feeding != nullptr);
	CHECK(feeding->name == StringName("normal"));

	// A Float input: the first Float output.
	feeding = VFXGraphOperators::find_feeding_output(outputs, VFXOperator::PORT_FLOAT);
	VFX_REQUIRE(feeding != nullptr);
	CHECK(feeding->name == StringName("collided"));

	// No exact output: the first that converts (a Float to any type).
	feeding = VFXGraphOperators::find_feeding_output(outputs, VFXOperator::PORT_COLOR);
	VFX_REQUIRE(feeding != nullptr);
	CHECK(feeding->name == StringName("collided"));

	// Nothing converts a Vector3 to a Float.
	Ref<VFXOperatorCompose> compose;
	compose.instantiate();
	compose->set_type(VFXOperator::PORT_VECTOR3);
	LocalVector<VFXOperator::Port> vector_outputs;
	compose->get_output_ports(vector_outputs);
	VFX_REQUIRE(vector_outputs.size() == 1);
	CHECK(vector_outputs[0].type == VFXOperator::PORT_VECTOR3);
	CHECK(VFXGraphOperators::find_feeding_output(vector_outputs, VFXOperator::PORT_FLOAT) == nullptr);
	CHECK(VFXGraphOperators::find_feeding_output(LocalVector<VFXOperator::Port>(), VFXOperator::PORT_FLOAT) == nullptr);
}

TEST_CASE("[VFX] Operators: undoing a rename puts back what already named the new name") {
	// `power` was removed: a Parameter operator, a Sample Curve operator and a binding still name
	// it. Renaming `speed` to `power` makes them read it again; the undo's reverse rename would
	// move them to `speed` too, so the panel's action puts them back after it.
	Ref<VFXSystem> system;
	system.instantiate();
	system->add_parameter("speed", VFXSystem::PARAM_FLOAT, 1.0);
	Ref<VFXEmitter> emitter = make_emitter();
	system->add_emitter(emitter);
	Ref<VFXOperatorParameter> dangling;
	dangling.instantiate();
	dangling->set_parameter_name("power");
	emitter->add_operator(dangling, 1);
	Ref<VFXOperatorParameter> reading;
	reading.instantiate();
	reading->set_parameter_name("speed");
	emitter->add_operator(reading, 2);
	Ref<VFXOperatorSampleCurve> curve;
	curve.instantiate();
	curve->set_parameter_name("power");
	emitter->add_operator(curve, 3);
	Ref<VFXOperatorConstant> constant;
	constant.instantiate();
	emitter->add_operator(constant, 4);
	Ref<TestBlock> bound_to_gone = make_block();
	bound_to_gone->bind_property("amount", "power");
	emitter->add_block(VFXBlock::STAGE_UPDATE, bound_to_gone);
	Ref<TestBlock> bound_to_speed = make_block();
	bound_to_speed->bind_property("amount", "speed");
	emitter->add_block(VFXBlock::STAGE_UPDATE, bound_to_speed);

	// Taken when the action is made, before the rename.
	VFXParameterPanel::RenameGuards guards;
	VFXParameterPanel::get_rename_guards(system, "power", guards);
	VFX_REQUIRE(guards.blocks.size() == 1);
	CHECK(guards.blocks[0] == bound_to_gone);
	CHECK(StringName(guards.bindings[0]["amount"]) == StringName("power"));
	VFX_REQUIRE(guards.operators.size() == 2);
	CHECK(guards.operators[0] == dangling);
	CHECK(guards.operators[1] == curve);

	CHECK(system->rename_parameter("speed", "power") == OK);
	CHECK(reading->get_parameter_name() == StringName("power"));

	// The undo, as VFXParameterPanel::rename_parameter() makes it.
	UndoRedo undo_redo;
	undo_redo.create_action("Rename VFX Parameter");
	undo_redo.add_do_method(callable_mp(system.ptr(), &VFXSystem::rename_parameter).bind("speed", "power"));
	undo_redo.add_undo_method(callable_mp(system.ptr(), &VFXSystem::rename_parameter).bind("power", "speed"));
	for (uint32_t i = 0; i < guards.blocks.size(); i++) {
		undo_redo.add_undo_method(callable_mp(guards.blocks[i].ptr(), &VFXBlock::set_bindings).bind(guards.bindings[i]));
	}
	for (const Ref<VFXOperator> &op : guards.operators) {
		undo_redo.add_undo_property(op.ptr(), "parameter_name", StringName("power"));
	}
	undo_redo.commit_action(false);
	undo_redo.undo();

	CHECK(system->find_parameter("speed") == 0);
	CHECK(reading->get_parameter_name() == StringName("speed"));
	CHECK(dangling->get_parameter_name() == StringName("power"));
	CHECK(curve->get_parameter_name() == StringName("power"));
	CHECK(StringName(bound_to_gone->get_bindings()["amount"]) == StringName("power"));
	CHECK(StringName(bound_to_speed->get_bindings()["amount"]) == StringName("speed"));
}

static bool is_indices(const LocalVector<int> &p_indices, const LocalVector<int> &p_expected) {
	if (p_indices.size() != p_expected.size()) {
		return false;
	}
	for (uint32_t i = 0; i < p_indices.size(); i++) {
		if (p_indices[i] != p_expected[i]) {
			return false;
		}
	}
	return true;
}

TEST_CASE("[VFX] Operators: the parameter picker lists the parameters an operator can read") {
	Ref<VFXSystem> system;
	system.instantiate();
	system->add_parameter("speed", VFXSystem::PARAM_FLOAT, 1.0);
	system->add_parameter("count", VFXSystem::PARAM_INT, 2);
	system->add_parameter("flag", VFXSystem::PARAM_BOOL, true);
	system->add_parameter("dir", VFXSystem::PARAM_VECTOR3, Vector3(0, 1, 0));
	system->add_parameter("fade", VFXSystem::PARAM_CURVE, make_curve());
	system->add_parameter("tint", VFXSystem::PARAM_GRADIENT, make_gradient());
	system->add_parameter("size", VFXSystem::PARAM_VECTOR2, Vector2(1, 1));
	system->add_parameter("hue", VFXSystem::PARAM_COLOR, Color(1, 0, 0));
	system->add_parameter("image", VFXSystem::PARAM_TEXTURE, Variant());

	Ref<VFXOperatorParameter> parameter;
	parameter.instantiate();
	Ref<VFXOperatorSampleCurve> curve;
	curve.instantiate();
	Ref<VFXOperatorSampleGradient> gradient;
	gradient.instantiate();
	Ref<VFXOperatorConstant> constant;
	constant.instantiate();

	CHECK(VFXOperatorParameterProperty::has_parameter(parameter.ptr()));
	CHECK(VFXOperatorParameterProperty::has_parameter(curve.ptr()));
	CHECK(VFXOperatorParameterProperty::has_parameter(gradient.ptr()));
	CHECK_FALSE(VFXOperatorParameterProperty::has_parameter(constant.ptr()));
	CHECK_FALSE(VFXOperatorParameterProperty::has_parameter(nullptr));

	// In the system's order.
	LocalVector<int> readable;
	VFXOperatorParameterProperty::get_readable_parameters(parameter.ptr(), system.ptr(), readable);
	CHECK(is_indices(readable, { 0, 1, 3, 6, 7 }));
	VFXOperatorParameterProperty::get_readable_parameters(curve.ptr(), system.ptr(), readable);
	CHECK(is_indices(readable, { 4 }));
	VFXOperatorParameterProperty::get_readable_parameters(gradient.ptr(), system.ptr(), readable);
	CHECK(is_indices(readable, { 5 }));
	VFXOperatorParameterProperty::get_readable_parameters(constant.ptr(), system.ptr(), readable);
	CHECK(readable.is_empty());
	// No system: none (the menu then has "None" only).
	VFXOperatorParameterProperty::get_readable_parameters(parameter.ptr(), nullptr, readable);
	CHECK(readable.is_empty());

	// The operators' own rules (which their generate() applies; see the next case).
	for (int type = VFXSystem::PARAM_FLOAT; type <= VFXSystem::PARAM_GRADIENT; type++) {
		const VFXSystem::ParameterType parameter_type = VFXSystem::ParameterType(type);
		CHECK(VFXOperatorParameterProperty::can_read(parameter.ptr(), parameter_type) == VFXOperatorParameter::can_read_type(parameter_type));
		CHECK(VFXOperatorParameterProperty::can_read(curve.ptr(), parameter_type) == (parameter_type == VFXOperatorSampleCurve::PARAMETER_TYPE));
		CHECK(VFXOperatorParameterProperty::can_read(gradient.ptr(), parameter_type) == (parameter_type == VFXOperatorSampleGradient::PARAMETER_TYPE));
		CHECK_FALSE(VFXOperatorParameterProperty::can_read(constant.ptr(), parameter_type));
	}
}

TEST_CASE("[SceneTree][VFX] Operators: the Parameter operator compiles exactly the types it can read") {
	for (int type = VFXSystem::PARAM_FLOAT; type <= VFXSystem::PARAM_GRADIENT; type++) {
		const VFXSystem::ParameterType parameter_type = VFXSystem::ParameterType(type);
		CAPTURE(type);
		Variant default_value;
		switch (parameter_type) {
			case VFXSystem::PARAM_FLOAT:
				default_value = 1.0;
				break;
			case VFXSystem::PARAM_INT:
				default_value = 2;
				break;
			case VFXSystem::PARAM_BOOL:
				default_value = true;
				break;
			case VFXSystem::PARAM_VECTOR2:
				default_value = Vector2(1, 2);
				break;
			case VFXSystem::PARAM_VECTOR3:
				default_value = Vector3(1, 2, 3);
				break;
			case VFXSystem::PARAM_COLOR:
				default_value = Color(1, 0.5, 0.25);
				break;
			case VFXSystem::PARAM_TEXTURE:
				break;
			case VFXSystem::PARAM_CURVE:
				default_value = make_curve();
				break;
			case VFXSystem::PARAM_GRADIENT:
				default_value = make_gradient();
				break;
		}
		Ref<VFXSystem> system;
		system.instantiate();
		CHECK(system->add_parameter("value", parameter_type, default_value) == OK);
		Ref<VFXEmitter> emitter = make_emitter();
		system->add_emitter(emitter);
		// Set to the parameter's type, as the picker sets it, and read by a sink of its output's
		// type (so only the operator itself can fail).
		Ref<VFXOperatorParameter> op;
		op.instantiate();
		op->set_parameter_name("value");
		op->set_parameter_type(parameter_type);
		emitter->add_operator(op, 1);
		VFXOperator::Port port;
		VFX_REQUIRE(op->find_output_port("value", port));
		add_sink(emitter, VFXBlock::STAGE_UPDATE, 1, "value", port.type);

		const VFXCompileResult result = VFXCompiler::compile(system, 0);
		CHECK(result.errors.is_empty() == VFXOperatorParameter::can_read_type(parameter_type));
		if (!VFXOperatorParameter::can_read_type(parameter_type)) {
			CHECK(has_error_containing(result.errors, "Parameter: Parameter value cannot be read by an operator."));
		}
	}
}

// Applies what picking `p_parameter` changes as one action of `r_undo_redo`, as the picker's
// "Set VFX Operator Parameter" does. Returns whether there was an action.
static bool pick_operator_parameter(UndoRedo &r_undo_redo, const Ref<VFXOperator> &p_operator, const Ref<VFXSystem> &p_system, const StringName &p_parameter) {
	Dictionary do_values;
	Dictionary undo_values;
	if (!VFXOperatorParameterProperty::get_pick_changes(p_operator.ptr(), p_system.ptr(), p_parameter, do_values, undo_values)) {
		return false;
	}
	r_undo_redo.create_action("Set VFX Operator Parameter");
	for (const KeyValue<Variant, Variant> &entry : do_values) {
		r_undo_redo.add_do_property(p_operator.ptr(), entry.key, entry.value);
		r_undo_redo.add_undo_property(p_operator.ptr(), entry.key, undo_values[entry.key]);
	}
	r_undo_redo.commit_action();
	return true;
}

TEST_CASE("[VFX] Operators: picking a parameter sets its name and the Parameter operator's type") {
	Ref<VFXSystem> system;
	system.instantiate();
	system->add_parameter("speed", VFXSystem::PARAM_FLOAT, 1.0);
	system->add_parameter("count", VFXSystem::PARAM_INT, 2);
	system->add_parameter("flag", VFXSystem::PARAM_BOOL, true);
	system->add_parameter("dir", VFXSystem::PARAM_VECTOR3, Vector3(0, 1, 0));
	system->add_parameter("fade", VFXSystem::PARAM_CURVE, make_curve());
	Ref<VFXEmitter> emitter = make_emitter();
	system->add_emitter(emitter);
	// The Parameter operator feeds a Float input.
	Ref<TestBlock> block = add_reading_block(emitter, VFXBlock::STAGE_UPDATE);
	Ref<VFXOperatorParameter> op;
	op.instantiate();
	op->set_parameter_name("speed");
	emitter->add_operator(op, 1);
	block->link_property("amount", 1, "value");
	CHECK(VFXCompiler::compile(system, 0).errors.is_empty());

	Dictionary do_values;
	Dictionary undo_values;
	// The current one: nothing to do.
	CHECK_FALSE(VFXOperatorParameterProperty::get_pick_changes(op.ptr(), system.ptr(), "speed", do_values, undo_values));
	CHECK(do_values.is_empty());
	// Not a parameter the operator can read, or not in the system: refused.
	ERR_PRINT_OFF;
	CHECK_FALSE(VFXOperatorParameterProperty::get_pick_changes(op.ptr(), system.ptr(), "flag", do_values, undo_values));
	CHECK_FALSE(VFXOperatorParameterProperty::get_pick_changes(op.ptr(), system.ptr(), "fade", do_values, undo_values));
	CHECK_FALSE(VFXOperatorParameterProperty::get_pick_changes(op.ptr(), system.ptr(), "gone", do_values, undo_values));
	CHECK_FALSE(VFXOperatorParameterProperty::get_pick_changes(op.ptr(), nullptr, "speed", do_values, undo_values));
	ERR_PRINT_ON;

	// Another Float: the name only.
	system->add_parameter("pace", VFXSystem::PARAM_FLOAT, 3.0);
	CHECK(VFXOperatorParameterProperty::get_pick_changes(op.ptr(), system.ptr(), "pace", do_values, undo_values));
	CHECK(do_values.size() == 1);
	CHECK(StringName(do_values["parameter_name"]) == StringName("pace"));
	CHECK(StringName(undo_values["parameter_name"]) == StringName("speed"));

	// A Vector3 on a Parameter operator linked to a Float input (review focus 3): the name and the
	// type in one action; the output port follows, and the link that no longer fits is a type
	// mismatch of the reader, not a crash.
	UndoRedo undo_redo;
	CHECK(pick_operator_parameter(undo_redo, op, system, "dir"));
	CHECK(op->get_parameter_name() == StringName("dir"));
	CHECK(op->get_parameter_type() == VFXSystem::PARAM_VECTOR3);
	VFXOperator::Port port;
	VFX_REQUIRE(op->find_output_port("value", port));
	CHECK(port.type == VFXOperator::PORT_VECTOR3);
	VFXCompileResult result = VFXCompiler::compile(system, 0);
	VFX_REQUIRE(result.errors.size() == 1);
	CHECK(result.errors[0].contains("expects a Float but Parameter.value is a Vector3"));
	CHECK(undo_redo.get_history_count() == 1);

	// One undo puts both back, and the error goes.
	undo_redo.undo();
	CHECK(op->get_parameter_name() == StringName("speed"));
	CHECK(op->get_parameter_type() == VFXSystem::PARAM_FLOAT);
	CHECK(VFXCompiler::compile(system, 0).errors.is_empty());
	undo_redo.redo();
	CHECK(op->get_parameter_type() == VFXSystem::PARAM_VECTOR3);
	undo_redo.undo();

	// An Int: the type follows too (it reads as a float).
	CHECK(pick_operator_parameter(undo_redo, op, system, "count"));
	CHECK(op->get_parameter_type() == VFXSystem::PARAM_INT);
	CHECK(VFXCompiler::compile(system, 0).errors.is_empty());

	// "None" clears the name and leaves the type.
	CHECK(pick_operator_parameter(undo_redo, op, system, StringName()));
	CHECK(op->get_parameter_name() == StringName());
	CHECK(op->get_parameter_type() == VFXSystem::PARAM_INT);
	// With no system too (an operator outside the dock's system).
	CHECK_FALSE(VFXOperatorParameterProperty::get_pick_changes(op.ptr(), nullptr, StringName(), do_values, undo_values));
	undo_redo.undo();
	CHECK(VFXOperatorParameterProperty::get_pick_changes(op.ptr(), nullptr, StringName(), do_values, undo_values));

	// A parameter that was retyped: picking it again retypes the operator only.
	CHECK(system->set_parameter_type("count", VFXSystem::PARAM_VECTOR2) == OK);
	CHECK(VFXOperatorParameterProperty::get_pick_changes(op.ptr(), system.ptr(), "count", do_values, undo_values));
	CHECK(do_values.size() == 1);
	CHECK(int(do_values["parameter_type"]) == VFXSystem::PARAM_VECTOR2);
	CHECK(int(undo_values["parameter_type"]) == VFXSystem::PARAM_INT);

	// Sample Curve: the name only.
	Ref<VFXOperatorSampleCurve> curve;
	curve.instantiate();
	CHECK(VFXOperatorParameterProperty::get_pick_changes(curve.ptr(), system.ptr(), "fade", do_values, undo_values));
	CHECK(do_values.size() == 1);
	CHECK(StringName(do_values["parameter_name"]) == StringName("fade"));
	CHECK(StringName(undo_values["parameter_name"]) == StringName());
}

#endif // TOOLS_ENABLED

} // namespace TestVFXOperators

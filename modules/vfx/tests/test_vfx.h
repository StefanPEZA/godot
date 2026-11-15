/**************************************************************************/
/*  test_vfx.h                                                            */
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

#include "../vfx_block.h"
#include "../vfx_blocks_init.h"
#include "../vfx_blocks_update.h"
#include "../vfx_compiler.h"
#include "../vfx_emitter.h"
#include "../vfx_instance_3d.h"
#include "../vfx_output.h"
#include "../vfx_system.h"

#include "core/config/engine.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/message_queue.h"
#include "core/object/undo_redo.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/templates/safe_refcount.h"
#include "scene/3d/gpu_particles_3d.h"
#include "scene/main/window.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/material.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/placeholder_textures.h"
#include "scene/resources/shader.h"
#include "tests/signal_watcher.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

// The tests are built with DOCTEST_CONFIG_NO_EXCEPTIONS_BUT_WITH_ALL_ASSERTS (see
// tests/test_macros.h): a failed REQUIRE is reported, but the test goes on and would then
// dereference or index what it checked. This one also leaves the function. The condition is
// evaluated twice, so it must have no side effects.
#define VFX_REQUIRE(...) \
	do { \
		REQUIRE(__VA_ARGS__); \
		if (!(__VA_ARGS__)) { \
			return; \
		} \
	} while (false)

namespace TestVFX {

// Not registered with ClassDB (so it stays out of the class list), but instantiating it adds
// its bound properties to ClassDB, which is what VFXCodeBuilder reads.
class TestBlock : public VFXBlock {
	GDCLASS(TestBlock, VFXBlock);

	double amount = 1.0;
	Ref<Texture2D> texture;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_amount", "amount"), &TestBlock::set_amount);
		ClassDB::bind_method(D_METHOD("get_amount"), &TestBlock::get_amount);
		ClassDB::bind_method(D_METHOD("set_texture", "texture"), &TestBlock::set_texture);
		ClassDB::bind_method(D_METHOD("get_texture"), &TestBlock::get_texture);
		ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "amount"), "set_amount", "get_amount");
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_texture", "get_texture");
	}

public:
	uint32_t stages = STAGE_INIT | STAGE_UPDATE;
	// What generate() writes: `VELOCITY.y = <amount>;`, a texture sample into COLOR, an error.
	bool write_velocity = false;
	bool sample_texture = false;
	// Writes a random number through a local into `angle` and a custom attribute.
	bool use_random = false;
	String error_message;
	// Written as it is, with no check: lets a test break the generated shader without an error
	// from the builder.
	String raw_code;
	// How many times the block was compiled.
	mutable int generate_count = 0;

	void set_amount(double p_amount) {
		amount = p_amount;
		emit_changed();
	}
	double get_amount() const { return amount; }
	void set_texture(const Ref<Texture2D> &p_texture) {
		texture = p_texture;
		emit_changed();
	}
	Ref<Texture2D> get_texture() const { return texture; }

	virtual String get_block_name() const override { return "Test Block"; }
	virtual uint32_t get_supported_stages() const override { return stages; }
	virtual void generate(VFXCodeBuilder &p_builder, Stage p_stage) const override {
		generate_count++;
		if (!error_message.is_empty()) {
			p_builder.error(error_message);
		}
		if (!raw_code.is_empty()) {
			p_builder.line(raw_code);
		}
		if (write_velocity) {
			p_builder.line("VELOCITY.y = " + p_builder.value(this, "amount") + ";");
		}
		if (sample_texture) {
			p_builder.line("COLOR = texture(" + p_builder.texture(this, "texture", texture) + ", vec2(0.5));");
		}
		if (use_random) {
			p_builder.declare_attribute("heat", Variant::VECTOR2);
			const String jitter = p_builder.local("float", "jitter");
			p_builder.line(jitter + " = " + p_builder.random() + ";");
			p_builder.line(p_builder.attribute("angle") + " = " + jitter + ";");
			p_builder.line(p_builder.attribute("heat") + " = vec2(" + p_builder.random() + ");");
		}
	}
};

class TestOutput : public VFXOutput {
	GDCLASS(TestOutput, VFXOutput);

public:
	virtual Ref<Mesh> get_draw_mesh() const override { return Ref<Mesh>(); }
	virtual Ref<Material> get_draw_material() const override { return Ref<Material>(); }
};

// Shader::set_default_texture_parameter() reads the texture's RID right after it has (or has not)
// made the shader's RenderingServer RID, and hands both to the server. The dummy server the tests
// run on keeps no default textures, so this texture looks at that moment instead: it records
// whether the emitter's shader had a server RID, which is what decides if the real server gets
// the texture.
class ShaderRIDProbeTexture : public PlaceholderTexture2D {
	GDCLASS(ShaderRIDProbeTexture, PlaceholderTexture2D);

public:
	VFXSystem *system = nullptr;
	int emitter = 0;
	mutable LocalVector<bool> shader_rid_valid;

	virtual RID get_rid() const override {
		if (system) {
			// The entry is no longer dirty while it is being compiled, so this does not recompile.
			const Ref<Shader> shader = system->get_emitter_shader(emitter);
			shader_rid_valid.push_back(shader.is_valid() && shader->get_rid().is_valid());
		}
		return PlaceholderTexture2D::get_rid();
	}
};

// Listens to a cached Shader's `changed`, which the system emits while it holds its (recursive)
// cache lock, and calls the system back on the same thread.
class ShaderListener : public Object {
	GDCLASS(ShaderListener, Object);

public:
	VFXSystem *system = nullptr;
	int calls = 0;
	LocalVector<String> codes;
	bool same_shader = true;

	void shader_changed() {
		calls++;
		const Ref<Shader> shader = system->get_emitter_shader(0);
		system->get_emitter_errors(0);
		system->get_emitter_parameter_snapshot(0);
		codes.push_back(shader.is_valid() ? shader->get_code() : String());
		same_shader = same_shader && shader.is_valid();
	}
};

// Listens to a cached Shader's `changed` and, against the documented rule (listeners only read),
// removes an emitter from the system the first time.
class ShaderEditingListener : public Object {
	GDCLASS(ShaderEditingListener, Object);

public:
	VFXSystem *system = nullptr;
	int remove_index = 0;
	int calls = 0;

	void shader_changed() {
		calls++;
		if (calls == 1 && remove_index < system->get_emitter_count()) {
			system->remove_emitter(remove_index);
		}
	}
};

// An emitter that passes validation on its own (it has an output).
static Ref<VFXEmitter> make_emitter(VFXEmitter::SpawnMode p_mode = VFXEmitter::SPAWN_RATE, double p_lifetime = 1.0) {
	Ref<VFXEmitter> emitter;
	emitter.instantiate();
	Ref<TestOutput> output;
	output.instantiate();
	emitter->set_output(output);
	emitter->set_spawn_mode(p_mode);
	emitter->set_lifetime(p_lifetime);
	return emitter;
}

static Ref<TestBlock> make_block(uint32_t p_stages = VFXBlock::STAGE_INIT | VFXBlock::STAGE_UPDATE) {
	Ref<TestBlock> block;
	block.instantiate();
	block->stages = p_stages;
	return block;
}

static bool has_error_containing(const PackedStringArray &p_errors, const String &p_text) {
	for (const String &error : p_errors) {
		if (error.contains(p_text)) {
			return true;
		}
	}
	return false;
}

// What SIGNAL_CHECK expects for `p_count` emissions of a signal without arguments.
static Array emissions(int p_count) {
	Array ret;
	for (int i = 0; i < p_count; i++) {
		ret.push_back(Array());
	}
	return ret;
}

static bool is_valid_shader(const String &p_code) {
	String error;
	int line = -1;
	const Error err = VFXCompiler::validate_source(p_code, &error, &line);
	if (err != OK) {
		MESSAGE("Shader error at line ", line, ": ", error, "\n", p_code);
	}
	return err == OK;
}

// The values of an enum as it is registered with ClassDB, so a loop over them also covers an
// enumerator added later.
static LocalVector<int> enum_values(const StringName &p_class, const StringName &p_enum) {
	List<StringName> names;
	ClassDB::get_enum_constants(p_class, p_enum, &names);
	LocalVector<int> ret;
	for (const StringName &name : names) {
		ret.push_back(ClassDB::get_integer_constant(p_class, name));
	}
	return ret;
}

TEST_CASE("[VFX] Defaults and clamping") {
	Ref<VFXEmitter> emitter;
	emitter.instantiate();
	CHECK(emitter->get_capacity() == 256);
	CHECK(emitter->get_lifetime() == doctest::Approx(1.0));
	CHECK(emitter->is_enabled());
	CHECK_FALSE(emitter->is_local_coords());
	CHECK(emitter->get_spawn_mode() == VFXEmitter::SPAWN_RATE);
	CHECK(emitter->get_rate() == doctest::Approx(16.0));
	CHECK(emitter->get_event_target() == -1);
	CHECK(emitter->get_event_trigger() == VFXEmitter::EVENT_ON_DEATH);
	CHECK(emitter->get_event_count() == 1);
	CHECK(emitter->get_event_interval() == doctest::Approx(0.1));

	emitter->set_capacity(0);
	CHECK(emitter->get_capacity() == 1);
	emitter->set_lifetime(0.0);
	CHECK(emitter->get_lifetime() == doctest::Approx(0.01));
	emitter->set_rate(-3.0);
	CHECK(emitter->get_rate() == 0.0);
	emitter->set_event_count(0);
	CHECK(emitter->get_event_count() == 1);
	emitter->set_event_interval(0.0);
	CHECK(emitter->get_event_interval() == doctest::Approx(0.01));
	emitter->set_start_delay(-1.0);
	CHECK(emitter->get_start_delay() == 0.0);
	emitter->set_duration(-1.0);
	CHECK(emitter->get_duration() == 0.0);

	Ref<VFXSystem> system;
	system.instantiate();
	CHECK(system->get_duration() == 0.0);
	CHECK_FALSE(system->is_loop());
	system->set_duration(-2.0);
	CHECK(system->get_duration() == 0.0);
}

TEST_CASE("[VFX] Burst list is sorted and range sums counts") {
	Ref<VFXEmitter> emitter;
	emitter.instantiate();
	CHECK(emitter->add_burst(2.0, 5) == 0);
	CHECK(emitter->add_burst(1.0, 3) == 0);
	CHECK(emitter->add_burst(3.0, 7) == 2);
	VFX_REQUIRE(emitter->get_burst_count() == 3);
	CHECK(emitter->get_burst_time(0) == doctest::Approx(1.0));
	CHECK(emitter->get_burst_time(1) == doctest::Approx(2.0));
	CHECK(emitter->get_burst_time(2) == doctest::Approx(3.0));
	CHECK(emitter->get_burst_amount(0) == 3);
	CHECK(emitter->get_burst_amount(1) == 5);
	CHECK(emitter->get_burst_amount(2) == 7);

	CHECK(emitter->get_burst_particles_in_range(1.0, 3.0) == 12);
	CHECK(emitter->get_burst_particles_in_range(0.0, 1.0) == 3);
	CHECK(emitter->get_burst_particles_in_range(3.0, 9.0) == 0);

	// Equal times keep their insertion order.
	CHECK(emitter->add_burst(2.0, 9) == 2);
	CHECK(emitter->get_burst_amount(1) == 5);
	CHECK(emitter->get_burst_amount(2) == 9);

	emitter->remove_burst(0);
	CHECK(emitter->get_burst_count() == 3);
	CHECK(emitter->get_burst_time(0) == doctest::Approx(2.0));
}

TEST_CASE("[VFX] Burst list survives a copy") {
	Ref<VFXEmitter> emitter;
	emitter.instantiate();
	emitter->add_burst(2.0, 5);
	emitter->add_burst(1.0, 3);
	Ref<VFXEmitter> copy = emitter->duplicate(true);
	VFX_REQUIRE(copy->get_burst_count() == 2);
	CHECK(copy->get_burst_time(0) == doctest::Approx(1.0));
	CHECK(copy->get_burst_amount(0) == 3);
	CHECK(copy->get_burst_time(1) == doctest::Approx(2.0));
	CHECK(copy->get_burst_amount(1) == 5);
}

TEST_CASE("[VFX] Bursts are edited in the Inspector as a list") {
	Ref<VFXEmitter> emitter;
	emitter.instantiate();
	emitter->set_spawn_mode(VFXEmitter::SPAWN_BURST);
	auto find_info = [&](const String &p_name, PropertyInfo &r_info) {
		List<PropertyInfo> list;
		emitter->get_property_list(&list);
		for (const PropertyInfo &info : list) {
			if (info.name == p_name) {
				r_info = info;
				return true;
			}
		}
		return false;
	};

	// The count is the Inspector's array: shown, not saved (`bursts` is the saved form).
	PropertyInfo info;
	VFX_REQUIRE(find_info("burst_count", info));
	CHECK(info.type == Variant::INT);
	CHECK((info.usage & PROPERTY_USAGE_ARRAY));
	CHECK((info.usage & PROPERTY_USAGE_EDITOR));
	CHECK_FALSE((info.usage & PROPERTY_USAGE_STORAGE));
	CHECK(info.class_name == StringName("Bursts,burst_"));
	CHECK_FALSE(find_info("burst_0/time", info));

	// Adding entries, as the Inspector's "Add Element" does.
	SIGNAL_WATCH(emitter.ptr(), "property_list_changed");
	SIGNAL_WATCH(emitter.ptr(), "changed");
	emitter->set("burst_count", 2);
	SIGNAL_CHECK("property_list_changed", { {} });
	SIGNAL_CHECK("changed", { {} });
	VFX_REQUIRE(emitter->get_burst_count() == 2);
	CHECK(emitter->get("burst_count") == Variant(2));
	CHECK(emitter->get("burst_0/time") == Variant(0.0));
	CHECK(emitter->get("burst_0/count") == Variant(10));
	VFX_REQUIRE(find_info("burst_1/time", info));
	CHECK(info.type == Variant::FLOAT);
	CHECK(info.usage == PROPERTY_USAGE_EDITOR);
	VFX_REQUIRE(find_info("burst_1/count", info));
	CHECK(info.type == Variant::INT);
	CHECK(info.usage == PROPERTY_USAGE_EDITOR);
	CHECK_FALSE(find_info("burst_2/time", info));

	// Each entry is typed and clamped; editing one changes the effect, not the list.
	emitter->set("burst_0/time", 2.0);
	emitter->set("burst_0/count", 5);
	emitter->set("burst_1/time", 1.0);
	emitter->set("burst_1/count", 3);
	SIGNAL_CHECK_FALSE("property_list_changed");
	SIGNAL_CHECK("changed", emissions(4));
	CHECK(emitter->get("burst_0/time") == Variant(2.0));
	CHECK(emitter->get("burst_1/time") == Variant(1.0));
	// The effect sees them in time order.
	CHECK(emitter->get_burst_time(0) == doctest::Approx(1.0));
	CHECK(emitter->get_burst_amount(0) == 3);
	CHECK(emitter->get_burst_time(1) == doctest::Approx(2.0));
	CHECK(emitter->get_burst_amount(1) == 5);
	CHECK(emitter->get_burst_particles_in_range(1.5, 2.0) == 5);
	emitter->set("burst_1/time", -1.0);
	emitter->set("burst_1/count", 0);
	CHECK(emitter->get("burst_1/time") == Variant(0.0));
	CHECK(emitter->get("burst_1/count") == Variant(1));
	emitter->set("burst_1/time", 1.0);
	emitter->set("burst_1/count", 3);
	SIGNAL_UNWATCH(emitter.ptr(), "changed");

	// The Inspector's undo sets the entry back by its index: a time edited past another burst
	// is still at that index.
	UndoRedo undo_redo;
	undo_redo.create_action("Set burst_1/time");
	undo_redo.add_do_property(emitter.ptr(), "burst_1/time", 4.0);
	undo_redo.add_undo_property(emitter.ptr(), "burst_1/time", 1.0);
	undo_redo.commit_action();
	CHECK(emitter->get_burst_time(1) == doctest::Approx(4.0));
	CHECK(emitter->get_burst_amount(1) == 3);
	undo_redo.undo();
	CHECK(emitter->get("burst_0/time") == Variant(2.0));
	CHECK(emitter->get("burst_0/count") == Variant(5));
	CHECK(emitter->get("burst_1/time") == Variant(1.0));
	CHECK(emitter->get("burst_1/count") == Variant(3));
	CHECK(emitter->get_burst_time(0) == doctest::Approx(1.0));

	// Removing the first entry as the Inspector does (shift the rest, shrink), and undoing it.
	undo_redo.create_action("Remove burst 0");
	undo_redo.add_do_property(emitter.ptr(), "burst_count", 1);
	undo_redo.add_do_property(emitter.ptr(), "burst_0/time", 1.0);
	undo_redo.add_do_property(emitter.ptr(), "burst_0/count", 3);
	undo_redo.add_undo_property(emitter.ptr(), "burst_count", 2);
	undo_redo.add_undo_property(emitter.ptr(), "burst_0/time", 2.0);
	undo_redo.add_undo_property(emitter.ptr(), "burst_0/count", 5);
	undo_redo.add_undo_property(emitter.ptr(), "burst_1/time", 1.0);
	undo_redo.add_undo_property(emitter.ptr(), "burst_1/count", 3);
	undo_redo.commit_action();
	VFX_REQUIRE(emitter->get_burst_count() == 1);
	CHECK(emitter->get_burst_amount(0) == 3);
	undo_redo.undo();
	VFX_REQUIRE(emitter->get_burst_count() == 2);
	CHECK(emitter->get("burst_0/count") == Variant(5));
	CHECK(emitter->get("burst_1/count") == Variant(3));
	SIGNAL_CHECK("property_list_changed", emissions(2));

	// The script API adds and removes by time order and refreshes the Inspector's list.
	CHECK(emitter->add_burst(1.5, 7) == 1);
	CHECK(emitter->get_burst_amount(1) == 7);
	emitter->remove_burst(0);
	SIGNAL_CHECK("property_list_changed", emissions(2));
	SIGNAL_UNWATCH(emitter.ptr(), "property_list_changed");
	VFX_REQUIRE(emitter->get_burst_count() == 2);
	CHECK(emitter->get_burst_time(0) == doctest::Approx(1.5));
	CHECK(emitter->get_burst_time(1) == doctest::Approx(2.0));

	// Saved as `bursts` only, in list order, and loaded back the same.
	const Array saved = emitter->get_bursts();
	VFX_REQUIRE(saved.size() == 2);
	CHECK(Dictionary(saved[0])["time"] == Variant(2.0));
	CHECK(Dictionary(saved[1])["time"] == Variant(1.5));
	const String path = TestUtils::get_temp_path("vfx_bursts.tres");
	const Error save_error = ResourceSaver::save(emitter, path);
	VFX_REQUIRE(save_error == OK);
	const String text = FileAccess::get_file_as_string(path);
	CHECK(text.contains("bursts = ["));
	CHECK_FALSE(text.contains("burst_count"));
	CHECK_FALSE(text.contains("burst_0"));
	Ref<VFXEmitter> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	VFX_REQUIRE(loaded.is_valid());
	CHECK(loaded->get_bursts() == saved);
	CHECK(loaded->get_burst_time(0) == doctest::Approx(1.5));
	CHECK(DirAccess::remove_absolute(path) == OK);

	// A list saved before (always sorted) loads as it was.
	Array old;
	Dictionary first;
	first["time"] = 0.0;
	first["count"] = 4;
	Dictionary second;
	second["time"] = 1.0;
	second["count"] = 8;
	old.push_back(first);
	old.push_back(second);
	emitter->set_bursts(old);
	CHECK(emitter->get_bursts() == old);
	CHECK(emitter->get_burst_amount(1) == 8);
	CHECK(emitter->get("burst_1/count") == Variant(8));
}

TEST_CASE("[VFX] Emitter blocks") {
	Ref<VFXEmitter> emitter;
	emitter.instantiate();
	Ref<TestBlock> a = make_block();
	Ref<TestBlock> b = make_block();
	Ref<TestBlock> init_only = make_block(VFXBlock::STAGE_INIT);

	CHECK(emitter->add_block(VFXBlock::STAGE_INIT, a));
	CHECK(emitter->add_block(VFXBlock::STAGE_INIT, b, 0));
	VFX_REQUIRE(emitter->get_init_blocks().size() == 2);
	CHECK(emitter->get_init_blocks()[0] == Variant(b));
	CHECK(emitter->get_init_blocks()[1] == Variant(a));

	// A block that does not support the stage is refused, and nothing changes.
	CHECK_FALSE(emitter->add_block(VFXBlock::STAGE_UPDATE, init_only));
	CHECK(emitter->get_update_blocks().size() == 0);
	CHECK(emitter->add_block(VFXBlock::STAGE_INIT, init_only));

	emitter->move_block(VFXBlock::STAGE_INIT, 0, 2);
	VFX_REQUIRE(emitter->get_init_blocks().size() == 3);
	CHECK(emitter->get_init_blocks()[0] == Variant(a));
	CHECK(emitter->get_init_blocks()[2] == Variant(b));
	emitter->remove_block(VFXBlock::STAGE_INIT, 2);
	CHECK(emitter->get_init_blocks().size() == 2);

	// The setter drops blocks of the wrong stage and repeated ones.
	Ref<TestBlock> c = make_block();
	TypedArray<VFXBlock> blocks;
	blocks.push_back(c);
	blocks.push_back(init_only);
	blocks.push_back(c);
	blocks.push_back(a); // Already in the init list.
	ERR_PRINT_OFF;
	emitter->set_update_blocks(blocks);
	ERR_PRINT_ON;
	VFX_REQUIRE(emitter->get_update_blocks().size() == 1);
	CHECK(emitter->get_update_blocks()[0] == Variant(c));
}

TEST_CASE("[VFX] Block bindings keep their order") {
	Ref<TestBlock> block = make_block();
	CHECK(block->is_enabled());
	CHECK(block->get_binding("strength") == StringName());
	block->bind_property("strength", "speed");
	block->bind_property("color", "tint");
	block->bind_property("angle", "turn");
	CHECK(block->get_binding("strength") == StringName("speed"));
	Dictionary bindings = block->get_bindings();
	VFX_REQUIRE(bindings.size() == 3);
	CHECK(StringName(bindings.get_key_at_index(0)) == StringName("strength"));
	CHECK(StringName(bindings.get_key_at_index(1)) == StringName("color"));
	CHECK(StringName(bindings.get_key_at_index(2)) == StringName("angle"));

	// Rebinding keeps the position.
	block->bind_property("color", "other");
	CHECK(StringName(block->get_bindings().get_key_at_index(1)) == StringName("color"));
	CHECK(block->get_binding("color") == StringName("other"));

	block->unbind_property("color");
	CHECK(block->get_binding("color") == StringName());
	CHECK(block->get_bindings().size() == 2);

	// Bindings are a saved property: they travel through it.
	Ref<TestBlock> copy = make_block();
	copy->set("bindings", block->get("bindings"));
	CHECK(copy->get_binding("strength") == StringName("speed"));
	CHECK(copy->get_binding("angle") == StringName("turn"));
}

TEST_CASE("[VFX] Emitter index fix-up") {
	SUBCASE("Removing an emitter") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> a = make_emitter();
		Ref<VFXEmitter> b = make_emitter();
		Ref<VFXEmitter> c = make_emitter(VFXEmitter::SPAWN_EVENT);
		a->set_event_target(2);
		system->add_emitter(a);
		system->add_emitter(b);
		system->add_emitter(c);
		system->remove_emitter(1);
		CHECK(system->get_emitter_count() == 2);
		CHECK(a->get_event_target() == 1);
		system->remove_emitter(1);
		CHECK(a->get_event_target() == -1);
	}
	SUBCASE("Moving an emitter") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> a = make_emitter();
		Ref<VFXEmitter> b = make_emitter(VFXEmitter::SPAWN_EVENT);
		Ref<VFXEmitter> c = make_emitter();
		a->set_event_target(1);
		system->add_emitter(a);
		system->add_emitter(b);
		system->add_emitter(c);
		system->move_emitter(1, 2);
		CHECK(system->get_emitter(2) == b);
		CHECK(system->get_emitter(1) == c);
		CHECK(a->get_event_target() == 2);
		system->move_emitter(2, 0);
		CHECK(system->get_emitter(0) == b);
		CHECK(a->get_event_target() == 0);
		CHECK(system->get_emitter(1) == a);
	}
	SUBCASE("Inserting an emitter in the middle") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> a = make_emitter();
		Ref<VFXEmitter> b = make_emitter(VFXEmitter::SPAWN_EVENT);
		Ref<VFXEmitter> c = make_emitter();
		Ref<VFXEmitter> d = make_emitter();
		a->set_event_target(1);
		system->add_emitter(a);
		system->add_emitter(b);
		SIGNAL_WATCH(system.ptr(), "changed");
		system->add_emitter(c, 0);
		SIGNAL_CHECK("changed", { {} });
		CHECK(system->get_emitter(0) == c);
		CHECK(a->get_event_target() == 2);
		CHECK(system->get_emitter(a->get_event_target()) == b);
		// Inserting behind the target leaves the link alone; appending too.
		system->add_emitter(d, 3);
		SIGNAL_CHECK("changed", { {} });
		CHECK(a->get_event_target() == 2);
		CHECK(c->get_event_target() == -1);
		system->add_emitter(make_emitter());
		CHECK(a->get_event_target() == 2);
		SIGNAL_UNWATCH(system.ptr(), "changed");
		// Removing then re-inserting at the old index restores the links.
		system->remove_emitter(0);
		CHECK(a->get_event_target() == 1);
		system->add_emitter(c, 0);
		CHECK(a->get_event_target() == 2);
	}
	SUBCASE("Targets that are not moved or removed are untouched") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> a = make_emitter();
		Ref<VFXEmitter> b = make_emitter();
		Ref<VFXEmitter> c = make_emitter(VFXEmitter::SPAWN_EVENT);
		Ref<VFXEmitter> d = make_emitter();
		b->set_event_target(2);
		system->add_emitter(a);
		system->add_emitter(b);
		system->add_emitter(c);
		system->add_emitter(d);
		system->move_emitter(0, 1);
		CHECK(b->get_event_target() == 2);
		system->remove_emitter(3);
		CHECK(b->get_event_target() == 2);
	}
	SUBCASE("A fix-up emits changed once") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> a = make_emitter();
		Ref<VFXEmitter> b = make_emitter();
		Ref<VFXEmitter> c = make_emitter(VFXEmitter::SPAWN_EVENT);
		Ref<VFXEmitter> d = make_emitter();
		a->set_event_target(1);
		d->set_event_target(1);
		system->add_emitter(a);
		system->add_emitter(b);
		system->add_emitter(c);
		system->add_emitter(d);
		SIGNAL_WATCH(system.ptr(), "changed");
		system->remove_emitter(1);
		SIGNAL_CHECK("changed", { {} });
		SIGNAL_UNWATCH(system.ptr(), "changed");
	}
}

TEST_CASE("[VFX] Parameters") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> emitter = make_emitter();
	Ref<TestBlock> block = make_block();
	emitter->add_block(VFXBlock::STAGE_INIT, block);
	system->add_emitter(emitter);

	CHECK(system->add_parameter("speed", VFXSystem::PARAM_FLOAT, 2.0) == OK);
	ERR_PRINT_OFF;
	CHECK(system->add_parameter("speed", VFXSystem::PARAM_FLOAT, 3.0) == ERR_ALREADY_EXISTS);
	CHECK(system->add_parameter("1bad", VFXSystem::PARAM_FLOAT, 1.0) == ERR_INVALID_PARAMETER);
	CHECK(system->add_parameter("bad name", VFXSystem::PARAM_FLOAT, 1.0) == ERR_INVALID_PARAMETER);
	CHECK(system->add_parameter("", VFXSystem::PARAM_FLOAT, 1.0) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
	CHECK(system->add_parameter("tint", VFXSystem::PARAM_COLOR, Color(1, 0, 0)) == OK);
	CHECK(system->add_parameter("count", VFXSystem::PARAM_INT, 4) == OK);

	// Insertion order is kept.
	VFX_REQUIRE(system->get_parameter_count() == 3);
	CHECK(system->get_parameter_name(0) == StringName("speed"));
	CHECK(system->get_parameter_name(1) == StringName("tint"));
	CHECK(system->get_parameter_name(2) == StringName("count"));
	CHECK(system->find_parameter("tint") == 1);
	CHECK(system->find_parameter("nope") == -1);
	CHECK(system->get_parameter_type(1) == VFXSystem::PARAM_COLOR);
	CHECK(system->get_parameter_default(0) == Variant(2.0));
	CHECK(system->get_parameter_default(1) == Variant(Color(1, 0, 0)));

	block->bind_property("strength", "speed");
	CHECK(system->validate_emitter(0).is_empty());

	CHECK(system->rename_parameter("speed", "velocity") == OK);
	CHECK(block->get_binding("strength") == StringName("velocity"));
	CHECK(system->find_parameter("speed") == -1);
	CHECK(system->find_parameter("velocity") == 0);
	CHECK(system->get_parameter_name(0) == StringName("velocity"));
	ERR_PRINT_OFF;
	CHECK(system->rename_parameter("velocity", "tint") == ERR_ALREADY_EXISTS);
	CHECK(system->rename_parameter("velocity", "2fast") == ERR_INVALID_PARAMETER);
	CHECK(system->rename_parameter("missing", "other") == ERR_DOES_NOT_EXIST);
	ERR_PRINT_ON;
	CHECK(system->rename_parameter("velocity", "velocity") == OK);
	CHECK(block->get_binding("strength") == StringName("velocity"));

	system->remove_parameter("velocity");
	CHECK(system->get_parameter_count() == 2);
	PackedStringArray messages = system->validate_emitter(0);
	VFX_REQUIRE(messages.size() == 1);
	CHECK(messages[0] == "Missing parameter: velocity.");
}

TEST_CASE("[VFX] Parameters survive a copy") {
	Ref<VFXSystem> system;
	system.instantiate();
	system->add_parameter("b", VFXSystem::PARAM_FLOAT, 1.5);
	system->add_parameter("a", VFXSystem::PARAM_VECTOR3, Vector3(1, 2, 3));
	system->add_parameter("c", VFXSystem::PARAM_BOOL, true);
	// No output: the test output class is not registered, so it cannot be copied.
	Ref<VFXEmitter> emitter;
	emitter.instantiate();
	system->add_emitter(emitter);
	system->set_duration(4.0);
	system->set_loop(true);

	Ref<VFXSystem> copy = system->duplicate(true);
	VFX_REQUIRE(copy->get_parameter_count() == 3);
	CHECK(copy->get_parameter_name(0) == StringName("b"));
	CHECK(copy->get_parameter_name(1) == StringName("a"));
	CHECK(copy->get_parameter_name(2) == StringName("c"));
	CHECK(copy->get_parameter_type(1) == VFXSystem::PARAM_VECTOR3);
	CHECK(copy->get_parameter_default(0) == Variant(1.5));
	CHECK(copy->get_parameter_default(1) == Variant(Vector3(1, 2, 3)));
	CHECK(copy->get_parameter_default(2) == Variant(true));
	CHECK(copy->get_duration() == doctest::Approx(4.0));
	CHECK(copy->is_loop());
	CHECK(copy->get_emitter_count() == 1);
}

TEST_CASE("[VFX] Parameters can be inserted, moved, retyped and given a default") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> emitter = make_emitter();
	Ref<TestBlock> block = make_block();
	emitter->add_block(VFXBlock::STAGE_INIT, block);
	system->add_emitter(emitter);
	system->add_parameter("a", VFXSystem::PARAM_FLOAT, 1.0);
	system->add_parameter("c", VFXSystem::PARAM_FLOAT, 3.0);
	block->bind_property("amount", "c");

	SIGNAL_WATCH(system.ptr(), "changed");

	// Inserted at a position; -1 appends.
	CHECK(system->add_parameter("b", VFXSystem::PARAM_VECTOR3, Vector3(1, 2, 3), 1) == OK);
	SIGNAL_CHECK("changed", { {} });
	CHECK(system->add_parameter("d", VFXSystem::PARAM_BOOL, true, -1) == OK);
	SIGNAL_CHECK("changed", { {} });
	ERR_PRINT_OFF;
	CHECK(system->add_parameter("e", VFXSystem::PARAM_FLOAT, 1.0, 5) == ERR_INVALID_PARAMETER);
	CHECK(system->add_parameter("e", VFXSystem::PARAM_FLOAT, 1.0, -2) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
	SIGNAL_CHECK_FALSE("changed");
	VFX_REQUIRE(system->get_parameter_count() == 4);
	CHECK(system->get_parameter_name(0) == StringName("a"));
	CHECK(system->get_parameter_name(1) == StringName("b"));
	CHECK(system->get_parameter_name(2) == StringName("c"));
	CHECK(system->get_parameter_name(3) == StringName("d"));
	CHECK(system->get_parameter_default(1) == Variant(Vector3(1, 2, 3)));

	// Moved, both ways.
	system->move_parameter(0, 2);
	SIGNAL_CHECK("changed", { {} });
	CHECK(system->get_parameter_name(0) == StringName("b"));
	CHECK(system->get_parameter_name(1) == StringName("c"));
	CHECK(system->get_parameter_name(2) == StringName("a"));
	system->move_parameter(3, 0);
	SIGNAL_CHECK("changed", { {} });
	CHECK(system->get_parameter_name(0) == StringName("d"));
	CHECK(system->get_parameter_name(3) == StringName("a"));
	CHECK(system->get_parameter_default(0) == Variant(true));
	system->move_parameter(1, 1);
	SIGNAL_CHECK_FALSE("changed");
	ERR_PRINT_OFF;
	system->move_parameter(0, 4);
	ERR_PRINT_ON;
	SIGNAL_CHECK_FALSE("changed");

	// A new default; the same one does nothing.
	system->set_parameter_default("c", 7.5);
	SIGNAL_CHECK("changed", { {} });
	CHECK(system->get_parameter_default(system->find_parameter("c")) == Variant(7.5));
	system->set_parameter_default("c", 7.5);
	SIGNAL_CHECK_FALSE("changed");
	ERR_PRINT_OFF;
	system->set_parameter_default("missing", 1.0);
	ERR_PRINT_ON;
	SIGNAL_CHECK_FALSE("changed");

	// A new type resets the default and keeps the binding, which no longer fits.
	CHECK(system->validate_emitter(0).is_empty());
	CHECK(system->set_parameter_type("c", VFXSystem::PARAM_COLOR) == OK);
	SIGNAL_CHECK("changed", { {} });
	const int c = system->find_parameter("c");
	CHECK(c == 2);
	CHECK(system->get_parameter_type(c) == VFXSystem::PARAM_COLOR);
	CHECK(system->get_parameter_default(c) == Variant(Color(1, 1, 1)));
	CHECK(block->get_binding("amount") == StringName("c"));
	CHECK(system->set_parameter_type("c", VFXSystem::PARAM_COLOR) == OK);
	SIGNAL_CHECK_FALSE("changed");
	ERR_PRINT_OFF;
	CHECK(system->set_parameter_type("missing", VFXSystem::PARAM_FLOAT) == ERR_DOES_NOT_EXIST);
	CHECK(system->set_parameter_type("c", VFXSystem::ParameterType(42)) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
	SIGNAL_CHECK_FALSE("changed");
	CHECK(system->set_parameter_type("c", VFXSystem::PARAM_FLOAT) == OK);
	SIGNAL_CHECK("changed", { {} });
	CHECK(system->get_parameter_default(c) == Variant(0.0));
	SIGNAL_UNWATCH(system.ptr(), "changed");

	CHECK(VFXSystem::get_type_default(VFXSystem::PARAM_INT) == Variant(0));
	CHECK(VFXSystem::get_type_default(VFXSystem::PARAM_BOOL) == Variant(false));
	CHECK(VFXSystem::get_type_default(VFXSystem::PARAM_VECTOR2) == Variant(Vector2()));
	CHECK(VFXSystem::get_type_default(VFXSystem::PARAM_VECTOR3) == Variant(Vector3()));
	CHECK(VFXSystem::get_type_default(VFXSystem::PARAM_GRADIENT) == Variant());

	// The order, types and defaults are saved and loaded.
	system->set_parameter_default("b", Vector3(4, 5, 6));
	const String path = TestUtils::get_temp_path("vfx_parameters.tres");
	// No emitter: the test output class is not registered, so it cannot be saved.
	system->remove_emitter(0);
	const Error save_error = ResourceSaver::save(system, path);
	VFX_REQUIRE(save_error == OK);
	Ref<VFXSystem> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	VFX_REQUIRE(loaded.is_valid());
	VFX_REQUIRE(loaded->get_parameter_count() == 4);
	for (int i = 0; i < 4; i++) {
		CHECK(loaded->get_parameter_name(i) == system->get_parameter_name(i));
		CHECK(loaded->get_parameter_type(i) == system->get_parameter_type(i));
		CHECK(loaded->get_parameter_default(i) == system->get_parameter_default(i));
	}
	CHECK(loaded->get_parameter_name(0) == StringName("d"));
	CHECK(loaded->get_parameter_default(1) == Variant(Vector3(4, 5, 6)));
	CHECK(DirAccess::remove_absolute(path) == OK);
}

TEST_CASE("[VFX] A parameter inserted at the end, and a default of another Variant type") {
	Ref<VFXSystem> system;
	system.instantiate();
	system->add_parameter("a", VFXSystem::PARAM_FLOAT, 1.0);
	system->add_parameter("b", VFXSystem::PARAM_FLOAT, 1.0);
	// The position may be the count: the end of the list.
	CHECK(system->add_parameter("c", VFXSystem::PARAM_FLOAT, 1.0, 2) == OK);
	VFX_REQUIRE(system->get_parameter_count() == 3);
	CHECK(system->get_parameter_name(2) == StringName("c"));
	ERR_PRINT_OFF;
	CHECK(system->add_parameter("d", VFXSystem::PARAM_FLOAT, 1.0, 4) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
	CHECK(system->get_parameter_count() == 3);

	// An int 1 is not the float 1.0 it equals: it replaces it (the default is not checked against
	// the type), and setting it again changes nothing.
	SIGNAL_WATCH(system.ptr(), "changed");
	system->set_parameter_default("a", 1);
	SIGNAL_CHECK("changed", { {} });
	CHECK(system->get_parameter_default(0).get_type() == Variant::INT);
	CHECK(system->get_parameter_default(0) == Variant(1));
	system->set_parameter_default("a", 1);
	SIGNAL_CHECK_FALSE("changed");
	system->set_parameter_default("a", 1.0);
	SIGNAL_CHECK("changed", { {} });
	CHECK(system->get_parameter_default(0).get_type() == Variant::FLOAT);
	SIGNAL_UNWATCH(system.ptr(), "changed");
}

TEST_CASE("[VFX] Validation") {
	SUBCASE("Event target out of range") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> a = make_emitter();
		a->set_event_target(5);
		system->add_emitter(a);
		PackedStringArray messages = system->validate_emitter(0);
		VFX_REQUIRE(messages.size() == 1);
		CHECK(messages[0] == "Event target is out of range.");
	}
	SUBCASE("Event target is the emitter itself") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> a = make_emitter(VFXEmitter::SPAWN_EVENT);
		a->set_event_target(0);
		system->add_emitter(a);
		PackedStringArray messages = system->validate_emitter(0);
		CHECK(messages.has("Event target cannot be the emitter itself."));
		CHECK_FALSE(messages.has("Event target must use the Event spawn mode."));
		// It is not its own source.
		CHECK(messages.has("Event spawn mode needs an emitter that targets this one."));
		CHECK_FALSE(messages.has("Emitter is targeted by more than one emitter."));
		// With another source it has one.
		Ref<VFXEmitter> source = make_emitter();
		source->set_event_target(0);
		system->add_emitter(source);
		messages = system->validate_emitter(0);
		CHECK(messages.has("Event target cannot be the emitter itself."));
		CHECK_FALSE(messages.has("Event spawn mode needs an emitter that targets this one."));
		CHECK_FALSE(messages.has("Emitter is targeted by more than one emitter."));
		CHECK(system->validate_emitter(1).is_empty());
	}
	SUBCASE("Event links that form a cycle") {
		Ref<VFXSystem> system;
		system.instantiate();
		// a -> b -> a, both in Event mode: nothing ever starts them.
		Ref<VFXEmitter> a = make_emitter(VFXEmitter::SPAWN_EVENT);
		Ref<VFXEmitter> b = make_emitter(VFXEmitter::SPAWN_EVENT);
		// c -> d -> e -> d: d and e are a cycle that c also feeds.
		Ref<VFXEmitter> c = make_emitter();
		Ref<VFXEmitter> d = make_emitter(VFXEmitter::SPAWN_EVENT);
		Ref<VFXEmitter> e = make_emitter(VFXEmitter::SPAWN_EVENT);
		a->set_event_target(1);
		b->set_event_target(0);
		c->set_event_target(3);
		d->set_event_target(4);
		e->set_event_target(3);
		system->add_emitter(a);
		system->add_emitter(b);
		system->add_emitter(c);
		system->add_emitter(d);
		system->add_emitter(e);
		const String cycle = "Event links form a cycle.";
		PackedStringArray messages = system->validate_emitter(0);
		VFX_REQUIRE(messages.size() == 1);
		CHECK(messages[0] == cycle);
		CHECK(system->validate_emitter(1) == messages);
		CHECK_FALSE(system->validate_emitter(2).has(cycle));
		CHECK(system->validate_emitter(3).has(cycle));
		CHECK(system->validate_emitter(3).has("Emitter is targeted by more than one emitter."));
		CHECK(system->validate_emitter(4).has(cycle));
		// Compiling reports it too.
		CHECK(system->get_emitter_errors(0).has(cycle));
		// A link to a Rate emitter is not an event link (it is reported as such), so it closes no
		// cycle.
		b->set_spawn_mode(VFXEmitter::SPAWN_RATE);
		CHECK(system->validate_emitter(0) == PackedStringArray({ "Event target must use the Event spawn mode." }));
		CHECK(system->validate_emitter(1).is_empty());
		// Breaking the cycle clears it.
		e->set_event_target(-1);
		CHECK_FALSE(system->validate_emitter(3).has(cycle));
		CHECK_FALSE(system->validate_emitter(4).has(cycle));
		CHECK(system->validate_emitter(3).is_empty());
	}
	SUBCASE("Event target does not use the Event spawn mode") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> a = make_emitter();
		a->set_event_target(1);
		system->add_emitter(a);
		system->add_emitter(make_emitter());
		PackedStringArray messages = system->validate_emitter(0);
		VFX_REQUIRE(messages.size() == 1);
		CHECK(messages[0] == "Event target must use the Event spawn mode.");
	}
	SUBCASE("Emitter targeted by more than one emitter") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> a = make_emitter();
		Ref<VFXEmitter> b = make_emitter();
		a->set_event_target(2);
		b->set_event_target(2);
		system->add_emitter(a);
		system->add_emitter(b);
		system->add_emitter(make_emitter(VFXEmitter::SPAWN_EVENT));
		PackedStringArray messages = system->validate_emitter(2);
		VFX_REQUIRE(messages.size() == 1);
		CHECK(messages[0] == "Emitter is targeted by more than one emitter.");
		CHECK(system->validate_emitter(0).is_empty());
	}
	SUBCASE("Event spawn mode without a source") {
		Ref<VFXSystem> system;
		system.instantiate();
		system->add_emitter(make_emitter(VFXEmitter::SPAWN_EVENT));
		PackedStringArray messages = system->validate_emitter(0);
		VFX_REQUIRE(messages.size() == 1);
		CHECK(messages[0] == "Event spawn mode needs an emitter that targets this one.");
	}
	SUBCASE("Missing parameter is reported once per name, in order") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> a = make_emitter();
		Ref<TestBlock> init = make_block();
		Ref<TestBlock> update = make_block();
		Ref<TestBlock> disabled = make_block();
		init->bind_property("one", "zeta");
		init->bind_property("two", "alpha");
		update->bind_property("one", "zeta");
		disabled->bind_property("one", "ignored");
		disabled->set_enabled(false);
		a->add_block(VFXBlock::STAGE_INIT, init);
		a->add_block(VFXBlock::STAGE_UPDATE, update);
		a->add_block(VFXBlock::STAGE_UPDATE, disabled);
		system->add_emitter(a);
		PackedStringArray messages = system->validate_emitter(0);
		VFX_REQUIRE(messages.size() == 2);
		CHECK(messages[0] == "Missing parameter: zeta.");
		CHECK(messages[1] == "Missing parameter: alpha.");
	}
	SUBCASE("Emitter without an output") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> a;
		a.instantiate();
		system->add_emitter(a);
		PackedStringArray messages = system->validate_emitter(0);
		VFX_REQUIRE(messages.size() == 1);
		CHECK(messages[0] == "Emitter has no output.");
	}
	SUBCASE("A valid system with an event link") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> a = make_emitter();
		a->set_event_target(1);
		system->add_emitter(a);
		system->add_emitter(make_emitter(VFXEmitter::SPAWN_EVENT));
		CHECK(system->validate_emitter(0).is_empty());
		CHECK(system->validate_emitter(1).is_empty());
	}
	SUBCASE("An index out of range is not valid but does not crash") {
		Ref<VFXSystem> system;
		system.instantiate();
		ERR_PRINT_OFF;
		CHECK(system->validate_emitter(0).is_empty());
		ERR_PRINT_ON;
	}
}

TEST_CASE("[VFX] Tail time") {
	Ref<VFXSystem> system;
	system.instantiate();
	CHECK(system->get_tail_time() == 0.0);

	Ref<VFXEmitter> a = make_emitter(VFXEmitter::SPAWN_RATE, 1.0);
	Ref<VFXEmitter> b = make_emitter(VFXEmitter::SPAWN_EVENT, 2.0);
	Ref<VFXEmitter> c = make_emitter(VFXEmitter::SPAWN_EVENT, 0.5);
	a->set_event_target(1);
	b->set_event_target(2);
	system->add_emitter(a);
	system->add_emitter(b);
	system->add_emitter(c);
	CHECK(system->get_tail_time() == doctest::Approx(3.5));

	// A loop of event targets (invalid, but loadable) must end: each chain stops once it has
	// visited every emitter, so it is one lap, 1 + 2 + 0.5 from any start.
	c->set_event_target(0);
	CHECK(system->get_tail_time() == doctest::Approx(3.5));
}

TEST_CASE("[VFX] Changes propagate from blocks and outputs to the system") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> emitter = make_emitter();
	Ref<TestBlock> block = make_block();
	emitter->add_block(VFXBlock::STAGE_UPDATE, block);
	system->add_emitter(emitter);

	SIGNAL_WATCH(system.ptr(), "changed");
	block->set_enabled(false);
	SIGNAL_CHECK("changed", { {} });
	emitter->set_lifetime(3.0);
	SIGNAL_CHECK("changed", { {} });
	emitter->get_output()->emit_changed();
	SIGNAL_CHECK("changed", { {} });
	block->bind_property("strength", "speed");
	SIGNAL_CHECK("changed", { {} });

	// A removed block no longer reaches the system.
	emitter->remove_block(VFXBlock::STAGE_UPDATE, 0);
	SIGNAL_CHECK("changed", { {} });
	block->set_enabled(true);
	SIGNAL_CHECK_FALSE("changed");

	// Nor does a removed emitter.
	system->remove_emitter(0);
	SIGNAL_CHECK("changed", { {} });
	emitter->set_lifetime(5.0);
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(system.ptr(), "changed");
}

TEST_CASE("[VFX] Attribute packing") {
	SUBCASE("First fit in declaration order") {
		VFXCodeBuilder builder(nullptr, nullptr);
		builder.declare_attribute("a", Variant::VECTOR3);
		builder.declare_attribute("b", Variant::VECTOR2);
		builder.declare_attribute("c", Variant::VECTOR3);
		builder.declare_attribute("d", Variant::FLOAT);
		CHECK(builder.get_errors().is_empty());
		// `size` is declared automatically, first.
		CHECK(builder.attribute("size") == "USERDATA1.x");
		CHECK(builder.attribute("a") == "USERDATA1.yzw");
		CHECK(builder.attribute("b") == "USERDATA2.xy");
		CHECK(builder.attribute("c") == "USERDATA3.xyz");
		CHECK(builder.attribute("d") == "USERDATA2.z");

		// Declaring again is a no-op.
		builder.declare_attribute("a", Variant::VECTOR3);
		builder.declare_attribute("size", Variant::FLOAT);
		CHECK(builder.attribute("a") == "USERDATA1.yzw");
		CHECK(builder.get_errors().is_empty());

		// The fixed attributes.
		CHECK(builder.attribute("position") == "TRANSFORM[3].xyz");
		CHECK(builder.attribute("velocity") == "VELOCITY");
		CHECK(builder.attribute("color") == "COLOR");
		CHECK(builder.attribute("angle") == "CUSTOM.x");
		CHECK(builder.attribute("age") == "CUSTOM.y");
		CHECK(builder.attribute("anim") == "CUSTOM.z");
		CHECK(builder.attribute("lifetime") == "CUSTOM.w");
		builder.declare_attribute("velocity", Variant::VECTOR3);
		CHECK(builder.get_errors().is_empty());
	}
	SUBCASE("A whole slot per VECTOR4") {
		VFXCodeBuilder builder(nullptr, nullptr);
		for (int i = 0; i < 5; i++) {
			builder.declare_attribute(StringName("v" + itos(i)), Variant::VECTOR4);
		}
		CHECK(builder.get_errors().is_empty());
		CHECK(builder.attribute("v0") == "USERDATA2");
		CHECK(builder.attribute("v4") == "USERDATA6");
		builder.declare_attribute("v5", Variant::VECTOR4);
		VFX_REQUIRE(builder.get_errors().size() == 1);
		CHECK(builder.get_errors()[0] == "Custom attributes exceed 24 floats.");
		// Reported once.
		builder.declare_attribute("v6", Variant::FLOAT);
		CHECK(builder.get_errors().size() == 1);
	}
	SUBCASE("Fragmentation counts as exceeding") {
		// 1 + 7 * 3 = 22 floats, but a value never straddles two slots: only six VECTOR3 fit.
		VFXCodeBuilder builder(nullptr, nullptr);
		for (int i = 0; i < 6; i++) {
			builder.declare_attribute(StringName("v" + itos(i)), Variant::VECTOR3);
		}
		CHECK(builder.get_errors().is_empty());
		CHECK(builder.attribute("v5") == "USERDATA6.xyz");
		builder.declare_attribute("v6", Variant::VECTOR3);
		CHECK(builder.get_errors().has("Custom attributes exceed 24 floats."));
	}
}

TEST_CASE("[SceneTree][VFX] Empty emitter compiles to a valid particle shader") {
	Ref<VFXSystem> system;
	system.instantiate();
	system->add_emitter(make_emitter(VFXEmitter::SPAWN_RATE, 2.0));

	const VFXCompileResult result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.is_empty());
	CHECK(result.used_parameters.is_empty());
	CHECK(result.textures.is_empty());
	CHECK(result.code.begins_with("shader_type particles;"));
	CHECK(result.code.contains("void start()"));
	CHECK(result.code.contains("void process()"));
	// The prologue honours the restart flags, the emission transform and the amount ratio.
	CHECK(result.code.contains("RESTART_POSITION"));
	CHECK(result.code.contains("EMISSION_TRANSFORM"));
	CHECK(result.code.contains("AMOUNT_RATIO"));
	// The emitter lifetime is a float literal.
	CHECK(result.code.contains("2.0"));
	CHECK_FALSE(result.code.contains("emit_subparticle("));
	CHECK(is_valid_shader(result.code));

	String error;
	int line = -1;
	CHECK(VFXCompiler::validate_source("shader_type particles;\nvoid start() {\n\tnope = 1.0;\n}\n", &error, &line) != OK);
	CHECK_FALSE(error.is_empty());
	CHECK(line == 3);

	// An emitter that fails validation reports it, but still has code to look at.
	Ref<VFXEmitter> no_output;
	no_output.instantiate();
	system->add_emitter(no_output);
	const VFXCompileResult invalid = VFXCompiler::compile(system, 1);
	CHECK(invalid.errors.has("Emitter has no output."));
	CHECK(invalid.code.contains("void process()"));
}

TEST_CASE("[SceneTree][VFX] Bindings become uniforms") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> emitter = make_emitter();
	Ref<TestBlock> block = make_block();
	block->write_velocity = true;
	block->set_amount(2.5);
	emitter->add_block(VFXBlock::STAGE_UPDATE, block);
	system->add_emitter(emitter);

	VFXCompileResult result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.is_empty());
	CHECK(result.code.contains("VELOCITY.y = 2.5;"));
	CHECK_FALSE(result.code.contains("uniform"));
	CHECK(is_valid_shader(result.code));

	// Whole numbers keep their decimal point; negative ones are parenthesized.
	block->set_amount(2.0);
	CHECK(VFXCompiler::compile(system, 0).code.contains("VELOCITY.y = 2.0;"));
	block->set_amount(-12.0);
	result = VFXCompiler::compile(system, 0);
	CHECK(result.code.contains("VELOCITY.y = (-12.0);"));
	CHECK(is_valid_shader(result.code));

	// Only used parameters become uniforms.
	system->add_parameter("unused", VFXSystem::PARAM_FLOAT, 1.0);
	system->add_parameter("lift", VFXSystem::PARAM_FLOAT, 4.0);
	block->bind_property("amount", "lift");
	result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.is_empty());
	CHECK(result.code.contains("uniform float p_lift"));
	CHECK(result.code.contains("VELOCITY.y = p_lift"));
	CHECK_FALSE(result.code.contains("p_unused"));
	VFX_REQUIRE(result.used_parameters.size() == 1);
	CHECK(result.used_parameters[0] == StringName("lift"));
	CHECK(is_valid_shader(result.code));

	// A parameter of another type is an error naming the block.
	system->remove_parameter("lift");
	system->add_parameter("lift", VFXSystem::PARAM_COLOR, Color(1, 1, 1));
	result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.has("Test Block: Parameter lift has the wrong type for amount."));

	// A missing parameter is reported once, by validation.
	system->remove_parameter("lift");
	result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.size() == 1);
	CHECK(result.errors.has("Missing parameter: lift."));

	// Disabled blocks generate nothing, so they cannot fail either.
	system->add_parameter("lift", VFXSystem::PARAM_COLOR, Color(1, 1, 1));
	block->set_enabled(false);
	result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.is_empty());
	CHECK_FALSE(result.code.contains("VELOCITY.y ="));
	CHECK(result.used_parameters.is_empty());
	CHECK(is_valid_shader(result.code));

	// Constant textures become `t_<n>` uniforms; bound ones the parameter's uniform.
	Ref<PlaceholderTexture2D> texture;
	texture.instantiate();
	Ref<TestBlock> sampler = make_block();
	sampler->sample_texture = true;
	sampler->set_texture(texture);
	emitter->add_block(VFXBlock::STAGE_INIT, sampler);
	result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.is_empty());
	CHECK(result.code.contains("uniform sampler2D t_0"));
	CHECK(result.code.contains("COLOR = texture(t_0, vec2(0.5));"));
	VFX_REQUIRE(result.textures.has("t_0"));
	CHECK(result.textures["t_0"].ptr() == texture.ptr());
	CHECK(is_valid_shader(result.code));
	system->add_parameter("image", VFXSystem::PARAM_TEXTURE, Variant());
	sampler->bind_property("texture", "image");
	result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.is_empty());
	CHECK(result.code.contains("uniform sampler2D p_image"));
	CHECK(result.code.contains("COLOR = texture(p_image, vec2(0.5));"));
	CHECK(result.textures.is_empty());
	CHECK(is_valid_shader(result.code));
	sampler->bind_property("texture", "lift");
	result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.has("Test Block: Parameter lift has the wrong type for texture."));
}

TEST_CASE("[SceneTree][VFX] Events and determinism") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> a = make_emitter();
	Ref<VFXEmitter> b = make_emitter(VFXEmitter::SPAWN_EVENT);
	a->set_event_target(1);
	a->set_event_count(3);
	system->add_emitter(a);
	system->add_emitter(b);

	const VFXCompileResult result_a = VFXCompiler::compile(system, 0);
	const VFXCompileResult result_b = VFXCompiler::compile(system, 1);
	CHECK(result_a.errors.is_empty());
	CHECK(result_b.errors.is_empty());
	CHECK(result_a.code.count("emit_subparticle(") == 3);
	CHECK(result_a.code.contains("FLAG_EMIT_POSITION | FLAG_EMIT_VELOCITY | FLAG_EMIT_COLOR"));
	CHECK(result_b.code.count("emit_subparticle(") == 0);
	// A Rate particle is restarted before its age reaches 1, so it dies, and fires its on-death
	// events, on the last frame whose delta covers the rest of its life (R11), and only once. A
	// particle that a block already killed this frame does not die again.
	const String death = "if (ACTIVE && (CUSTOM.y >= 1.0 || (1.0 - CUSTOM.y) * CUSTOM.w <= DELTA)) {";
	CHECK(result_b.code.contains(death));
	const int death_branch = result_a.code.find(death);
	VFX_REQUIRE(death_branch != -1);
	const int deactivate = result_a.code.find("ACTIVE = false;", death_branch);
	VFX_REQUIRE(deactivate != -1);
	CHECK(result_a.code.substr(death_branch, deactivate - death_branch).count("emit_subparticle(") == 3);
	CHECK(is_valid_shader(result_a.code));
	CHECK(is_valid_shader(result_b.code));
	CHECK(VFXCompiler::compile(system, 0).code == result_a.code);

	a->set_event_trigger(VFXEmitter::EVENT_ON_COLLISION);
	VFXCompileResult result = VFXCompiler::compile(system, 0);
	CHECK(result.code.count("emit_subparticle(") == 3);
	CHECK(result.code.contains("COLLIDED"));
	CHECK(is_valid_shader(result.code));

	a->set_event_trigger(VFXEmitter::EVENT_INTERVAL);
	a->set_event_interval(0.25);
	result = VFXCompiler::compile(system, 0);
	CHECK(result.code.count("emit_subparticle(") == 3);
	CHECK(result.code.contains("0.25"));
	CHECK(is_valid_shader(result.code));

	// Uniforms follow the system's parameter order, not the order of use.
	system->add_parameter("first", VFXSystem::PARAM_FLOAT, 1.0);
	system->add_parameter("second", VFXSystem::PARAM_VECTOR3, Vector3());
	system->add_parameter("third", VFXSystem::PARAM_FLOAT, 1.0);
	Ref<TestBlock> uses_third = make_block();
	uses_third->write_velocity = true;
	uses_third->bind_property("amount", "third");
	Ref<TestBlock> uses_first = make_block();
	uses_first->write_velocity = true;
	uses_first->bind_property("amount", "first");
	b->add_block(VFXBlock::STAGE_INIT, uses_third);
	b->add_block(VFXBlock::STAGE_UPDATE, uses_first);
	result = VFXCompiler::compile(system, 1);
	CHECK(result.errors.is_empty());
	VFX_REQUIRE(result.used_parameters.size() == 2);
	CHECK(result.used_parameters[0] == StringName("first"));
	CHECK(result.used_parameters[1] == StringName("third"));
	CHECK(result.code.find("uniform float p_first") < result.code.find("uniform float p_third"));
	CHECK(is_valid_shader(result.code));

	// The same emitter and parameters in another system give byte-identical source.
	Ref<VFXSystem> copy;
	copy.instantiate();
	copy->add_parameter("first", VFXSystem::PARAM_FLOAT, 1.0);
	copy->add_parameter("second", VFXSystem::PARAM_VECTOR3, Vector3());
	copy->add_parameter("third", VFXSystem::PARAM_FLOAT, 1.0);
	Ref<VFXEmitter> source = make_emitter();
	source->set_event_target(1);
	source->set_event_count(3);
	source->set_event_trigger(VFXEmitter::EVENT_INTERVAL);
	source->set_event_interval(0.25);
	copy->add_emitter(source);
	Ref<VFXEmitter> target = make_emitter(VFXEmitter::SPAWN_EVENT);
	Ref<TestBlock> copy_third = make_block();
	copy_third->write_velocity = true;
	copy_third->bind_property("amount", "third");
	Ref<TestBlock> copy_first = make_block();
	copy_first->write_velocity = true;
	copy_first->bind_property("amount", "first");
	target->add_block(VFXBlock::STAGE_INIT, copy_third);
	target->add_block(VFXBlock::STAGE_UPDATE, copy_first);
	copy->add_emitter(target);
	CHECK(VFXCompiler::compile(copy, 0).code == VFXCompiler::compile(system, 0).code);
	CHECK(VFXCompiler::compile(copy, 1).code == result.code);
}

TEST_CASE("[SceneTree][VFX] Up to four event particles are unrolled calls, more are a loop") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> a = make_emitter();
	system->add_emitter(a);
	system->add_emitter(make_emitter(VFXEmitter::SPAWN_EVENT));
	a->set_event_target(1);
	const String loop = "for (int vfx_event = 0; vfx_event < ";
	const LocalVector<int> triggers = enum_values("VFXEmitter", "EventTrigger");
	CHECK(triggers.size() >= 3);
	for (const int trigger : triggers) {
		CAPTURE(trigger);
		a->set_event_trigger(VFXEmitter::EventTrigger(trigger));
		a->set_event_count(4);
		VFXCompileResult result = VFXCompiler::compile(system, 0);
		CHECK(result.errors.is_empty());
		CHECK(result.code.count("emit_subparticle(") == 4);
		CHECK_FALSE(result.code.contains(loop));
		CHECK(is_valid_shader(result.code));

		a->set_event_count(5);
		result = VFXCompiler::compile(system, 0);
		CHECK(result.errors.is_empty());
		CHECK(result.code.count("emit_subparticle(") == 1);
		CHECK(result.code.contains(loop + "5; vfx_event++) {"));
		CHECK(is_valid_shader(result.code));

		// A large count is no larger a shader.
		a->set_event_count(1000);
		result = VFXCompiler::compile(system, 0);
		CHECK(result.code.count("emit_subparticle(") == 1);
		CHECK(result.code.contains(loop + "1000; vfx_event++) {"));
		CHECK(is_valid_shader(result.code));
	}
	// The loop holds the call, indented one level deeper than the unrolled calls.
	a->set_event_trigger(VFXEmitter::EVENT_ON_DEATH);
	a->set_event_count(5);
	CHECK(VFXCompiler::compile(system, 0).code.contains("\t\t" + loop + "5; vfx_event++) {\n\t\t\temit_subparticle(TRANSFORM, VELOCITY, COLOR, CUSTOM, FLAG_EMIT_POSITION | FLAG_EMIT_VELOCITY | FLAG_EMIT_COLOR);\n\t\t}\n"));
}

TEST_CASE("[SceneTree][VFX] Interval events fire neither at birth nor on the death frame") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> a = make_emitter();
	system->add_emitter(a);
	system->add_emitter(make_emitter(VFXEmitter::SPAWN_EVENT));
	a->set_event_target(1);
	a->set_event_trigger(VFXEmitter::EVENT_INTERVAL);
	a->set_event_interval(0.25);
	const String code = VFXCompiler::compile(system, 0).code;
	CHECK(is_valid_shader(code));
	// On the first frame the age is about DELTA: the time before this frame is not below 0, so
	// `floor` does not see a boundary at 0. A particle that died this frame (or was killed by a
	// block) is not alive to fire.
	const String interval = "\tif (ACTIVE) {\n\t\tfloat vfx_time = CUSTOM.y * CUSTOM.w;\n\t\tif (floor(vfx_time / 0.25) > floor(max(vfx_time - DELTA, 0.0) / 0.25)) {\n\t\t\temit_subparticle(";
	CHECK(code.contains(interval));
	const int death = code.find("if (ACTIVE && (CUSTOM.y >= 1.0");
	VFX_REQUIRE(death != -1);
	CHECK(code.find(interval) > death);
}

TEST_CASE("[SceneTree][VFX] Shader cache keeps the last good shader") {
	SUBCASE("Failed compiles keep the shader; one recompile per batch of edits") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> emitter = make_emitter();
		system->add_emitter(emitter);

		const String good = VFXCompiler::compile(system, 0).code;
		Ref<Shader> shader = system->get_emitter_shader(0);
		VFX_REQUIRE(shader.is_valid());
		CHECK(shader->get_code() == good);
		CHECK(system->get_emitter_errors(0).is_empty());
		system->recompile_now();

		SIGNAL_WATCH(system.ptr(), "shaders_changed");
		Ref<TestBlock> bad = make_block();
		bad->error_message = "boom";
		emitter->add_block(VFXBlock::STAGE_UPDATE, bad);
		system->recompile_now();
		CHECK(system->get_emitter_shader(0) == shader);
		CHECK(shader->get_code() == good);
		CHECK(has_error_containing(system->get_emitter_errors(0), "boom"));
		SIGNAL_CHECK_FALSE("shaders_changed");

		// Three edits, one recompile, one signal.
		emitter->remove_block(VFXBlock::STAGE_UPDATE, 0);
		emitter->set_lifetime(2.0);
		emitter->set_lifetime(3.0);
		system->recompile_now();
		SIGNAL_CHECK("shaders_changed", { {} });
		CHECK(system->get_emitter_shader(0) == shader);
		CHECK(shader->get_code() != good);
		CHECK(shader->get_code().contains("3.0"));
		CHECK(system->get_emitter_errors(0).is_empty());

		// Nothing to do: no signal.
		system->recompile_now();
		SIGNAL_CHECK_FALSE("shaders_changed");

		// The deferred recompile coalesces edits on its own.
		emitter->set_lifetime(4.0);
		emitter->set_lifetime(5.0);
		emitter->set_capacity(8);
		MessageQueue::get_singleton()->flush();
		SIGNAL_CHECK("shaders_changed", { {} });
		CHECK(shader->get_code().contains("5.0"));

		// A lazy compile in the getter announces the change at once, so the materials that share
		// the shader get the values of its new uniforms before it is drawn; the flush has nothing
		// left to do.
		emitter->set_lifetime(6.0);
		CHECK(shader->get_code().contains("6.0"));
		CHECK(system->get_emitter_shader(0) == shader);
		SIGNAL_CHECK("shaders_changed", { {} });
		MessageQueue::get_singleton()->flush();
		SIGNAL_CHECK_FALSE("shaders_changed");
		SIGNAL_UNWATCH(system.ptr(), "shaders_changed");
	}
	SUBCASE("An emitter that never compiled has no shader") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> emitter;
		emitter.instantiate();
		system->add_emitter(emitter);
		CHECK(system->get_emitter_shader(0).is_null());
		CHECK(system->get_emitter_errors(0).has("Emitter has no output."));
	}
	SUBCASE("Constant textures and used parameters are kept with the shader") {
		Ref<VFXSystem> system;
		system.instantiate();
		system->add_parameter("lift", VFXSystem::PARAM_FLOAT, 1.0);
		Ref<VFXEmitter> emitter = make_emitter();
		Ref<PlaceholderTexture2D> texture;
		texture.instantiate();
		Ref<TestBlock> block = make_block();
		block->sample_texture = true;
		block->set_texture(texture);
		block->write_velocity = true;
		block->bind_property("amount", "lift");
		emitter->add_block(VFXBlock::STAGE_INIT, block);
		system->add_emitter(emitter);

		Ref<Shader> shader = system->get_emitter_shader(0);
		VFX_REQUIRE(shader.is_valid());
		CHECK(shader->get_default_texture_parameter("t_0").ptr() == texture.ptr());
		LocalVector<StringName> used = system->get_emitter_used_parameters(0);
		VFX_REQUIRE(used.size() == 1);
		CHECK(used[0] == StringName("lift"));

		// A failed compile keeps them too.
		system->remove_parameter("lift");
		system->add_parameter("lift", VFXSystem::PARAM_COLOR, Color());
		system->recompile_now();
		CHECK_FALSE(system->get_emitter_errors(0).is_empty());
		CHECK(system->get_emitter_used_parameters(0).size() == 1);
		CHECK(shader->get_default_texture_parameter("t_0").ptr() == texture.ptr());

		// A texture that is no longer used is taken off the shader.
		block->set_texture(Ref<Texture2D>());
		block->sample_texture = false;
		block->unbind_property("amount");
		system->recompile_now();
		CHECK(system->get_emitter_errors(0).is_empty());
		CHECK(shader->get_default_texture_parameter("t_0").is_null());
		CHECK(system->get_emitter_used_parameters(0).is_empty());
	}
	SUBCASE("Constant textures reach the rendering server") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> emitter = make_emitter();
		Ref<ShaderRIDProbeTexture> texture;
		texture.instantiate();
		texture->system = system.ptr();
		Ref<TestBlock> block = make_block();
		block->sample_texture = true;
		block->set_texture(texture);
		emitter->add_block(VFXBlock::STAGE_UPDATE, block);
		system->add_emitter(emitter);

		// A new shader: the texture is handed over once, when the shader already has its server RID.
		Ref<Shader> shader = system->get_emitter_shader(0);
		VFX_REQUIRE(shader.is_valid());
		CHECK(shader->get_default_texture_parameter("t_0").ptr() == texture.ptr());
		VFX_REQUIRE(texture->shader_rid_valid.size() == 1);
		CHECK(texture->shader_rid_valid[0]);

		// Another texture, same code: it is handed over too.
		Ref<ShaderRIDProbeTexture> other;
		other.instantiate();
		other->system = system.ptr();
		const String code = shader->get_code();
		block->set_texture(other);
		system->recompile_now();
		CHECK(shader->get_code() == code);
		CHECK(shader->get_default_texture_parameter("t_0").ptr() == other.ptr());
		VFX_REQUIRE(other->shader_rid_valid.size() == 1);
		CHECK(other->shader_rid_valid[0]);
		CHECK(texture->shader_rid_valid.size() == 1);

		// A real block with a constant gradient.
		Ref<VFXSystem> fire;
		fire.instantiate();
		Ref<VFXEmitter> flames = make_emitter();
		Ref<VFXBlockColorOverLife> color_over_life;
		color_over_life.instantiate();
		Ref<Gradient> gradient;
		gradient.instantiate();
		color_over_life->set_gradient(gradient);
		flames->add_block(VFXBlock::STAGE_UPDATE, color_over_life);
		fire->add_emitter(flames);
		Ref<Shader> fire_shader = fire->get_emitter_shader(0);
		VFX_REQUIRE(fire_shader.is_valid());
		CHECK(fire_shader->get_default_texture_parameter("t_0").ptr() == color_over_life->get_gradient_texture().ptr());
		const RID server_texture = RenderingServer::get_singleton()->shader_get_default_texture_parameter(fire_shader->get_rid(), "t_0");
		if (server_texture.is_valid()) {
			// Only a real renderer keeps default textures; the dummy one the tests use returns none.
			CHECK(server_texture == color_over_life->get_gradient_texture()->get_rid());
		}

		texture->system = nullptr;
		other->system = nullptr;
	}
	SUBCASE("The cache follows emitters, not indices") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> a = make_emitter(VFXEmitter::SPAWN_RATE, 1.5);
		Ref<VFXEmitter> b = make_emitter(VFXEmitter::SPAWN_RATE, 2.5);
		Ref<VFXEmitter> c = make_emitter(VFXEmitter::SPAWN_RATE, 3.5);
		system->add_emitter(a);
		system->add_emitter(b);
		system->add_emitter(c);
		Ref<Shader> shader_a = system->get_emitter_shader(0);
		Ref<Shader> shader_b = system->get_emitter_shader(1);
		Ref<Shader> shader_c = system->get_emitter_shader(2);
		CHECK(shader_a != shader_b);

		system->move_emitter(2, 0);
		CHECK(system->get_emitter_shader(0) == shader_c);
		CHECK(system->get_emitter_shader(1) == shader_a);
		system->remove_emitter(1);
		CHECK(system->get_emitter_shader(0) == shader_c);
		CHECK(system->get_emitter_shader(1) == shader_b);
		CHECK(shader_b->get_code().contains("2.5"));

		// A removed emitter that comes back starts over with a new shader.
		system->add_emitter(a);
		CHECK(system->get_emitter_shader(2).is_valid());
		CHECK(system->get_emitter_shader(2) != shader_a);
	}
}

TEST_CASE("[SceneTree][VFX] Every emitter is compiled at the deferred recompile before anyone asks") {
	// What earlier tests queued runs now, not in the middle of this one.
	MessageQueue::get_singleton()->flush();

	SUBCASE("A system built in code") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> a = make_emitter();
		Ref<TestBlock> block_a = make_block();
		a->add_block(VFXBlock::STAGE_UPDATE, block_a);
		Ref<VFXEmitter> b = make_emitter();
		Ref<TestBlock> block_b = make_block();
		b->add_block(VFXBlock::STAGE_INIT, block_b);
		system->add_emitter(a);
		system->add_emitter(b);
		CHECK(block_a->generate_count == 0);
		CHECK(block_b->generate_count == 0);

		SIGNAL_WATCH(system.ptr(), "shaders_changed");
		MessageQueue::get_singleton()->flush();
		// One deferred recompile compiled both, once, with no instance and no getter.
		CHECK(block_a->generate_count == 1);
		CHECK(block_b->generate_count == 1);
		SIGNAL_CHECK("shaders_changed", { {} });
		// The getters find them up to date.
		CHECK(system->get_emitter_shader(0).is_valid());
		CHECK(system->get_emitter_shader(1).is_valid());
		CHECK(system->get_emitter_errors(1).is_empty());
		CHECK(block_a->generate_count == 1);
		CHECK(block_b->generate_count == 1);

		// An emitter added later is compiled at the next one; edits in between coalesce.
		Ref<VFXEmitter> c = make_emitter();
		Ref<TestBlock> block_c = make_block();
		c->add_block(VFXBlock::STAGE_UPDATE, block_c);
		system->add_emitter(c);
		block_c->set_amount(2.0);
		block_c->set_amount(3.0);
		CHECK(block_c->generate_count == 0);
		MessageQueue::get_singleton()->flush();
		CHECK(block_c->generate_count == 1);
		SIGNAL_CHECK("shaders_changed", { {} });
		CHECK(system->get_emitter_shader(2).is_valid());
		CHECK(block_c->generate_count == 1);

		// One that does not compile has its errors and no shader; the others did not change.
		Ref<VFXEmitter> broken = make_emitter();
		Ref<TestBlock> bad = make_block();
		bad->error_message = "boom";
		broken->add_block(VFXBlock::STAGE_UPDATE, bad);
		system->add_emitter(broken);
		MessageQueue::get_singleton()->flush();
		CHECK(bad->generate_count == 1);
		SIGNAL_CHECK_FALSE("shaders_changed");
		CHECK(system->get_emitter_shader(3).is_null());
		CHECK(has_error_containing(system->get_emitter_errors(3), "boom"));
		CHECK(bad->generate_count == 1);
		SIGNAL_UNWATCH(system.ptr(), "shaders_changed");
	}
	SUBCASE("An edit of one emitter recompiles that emitter only") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> a = make_emitter();
		Ref<TestBlock> block_a = make_block();
		a->add_block(VFXBlock::STAGE_UPDATE, block_a);
		Ref<VFXEmitter> b = make_emitter();
		Ref<TestBlock> block_b = make_block();
		b->add_block(VFXBlock::STAGE_UPDATE, block_b);
		system->add_emitter(a);
		system->add_emitter(b);
		MessageQueue::get_singleton()->flush();
		VFX_REQUIRE(block_a->generate_count == 1);
		VFX_REQUIRE(block_b->generate_count == 1);
		auto check_counts = [&](int p_a, int p_b) {
			MessageQueue::get_singleton()->flush();
			CHECK(block_a->generate_count == p_a);
			CHECK(block_b->generate_count == p_b);
		};

		// The emitter's blocks, its output and its own settings.
		block_a->set_amount(2.0);
		check_counts(2, 1);
		a->get_output()->emit_changed();
		check_counts(3, 1);
		a->set_lifetime(2.0);
		check_counts(4, 1);
		b->set_rate(3.0);
		check_counts(4, 2);
		// Many edits of one emitter in a frame: one compile of it.
		for (int i = 0; i < 10; i++) {
			block_b->set_amount(10.0 + i);
		}
		check_counts(4, 3);

		// An event link or a spawn mode decides what the validation of the others says.
		a->set_event_target(1);
		check_counts(5, 4);
		CHECK(system->get_emitter_errors(0).has("Event target must use the Event spawn mode."));
		b->set_spawn_mode(VFXEmitter::SPAWN_EVENT);
		check_counts(6, 5);
		CHECK(system->get_emitter_errors(0).is_empty());
		CHECK(system->get_emitter_errors(1).is_empty());

		// Edits of the system itself recompile every emitter.
		system->set_duration(2.0);
		check_counts(7, 6);
		CHECK(system->add_parameter("lift", VFXSystem::PARAM_FLOAT, 1.0) == OK);
		check_counts(8, 7);
		system->move_emitter(1, 0);
		check_counts(9, 8);
		// The getters find both up to date.
		CHECK(system->get_emitter_shader(0).is_valid());
		CHECK(system->get_emitter_shader(1).is_valid());
		check_counts(9, 8);
	}
	SUBCASE("A loaded system") {
		Ref<VFXSystem> system;
		system.instantiate();
		for (int i = 0; i < 2; i++) {
			Ref<VFXEmitter> emitter;
			emitter.instantiate();
			Ref<VFXOutputBillboard> output;
			output.instantiate();
			emitter->set_output(output);
			Ref<VFXBlockLifetime> lifetime;
			lifetime.instantiate();
			emitter->add_block(VFXBlock::STAGE_INIT, lifetime);
			system->add_emitter(emitter);
		}
		const String path = TestUtils::get_temp_path("vfx_compiled_at_load.tres");
		const Error save_error = ResourceSaver::save(system, path);
		VFX_REQUIRE(save_error == OK);
		MessageQueue::get_singleton()->flush();

		Ref<VFXSystem> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		VFX_REQUIRE(loaded.is_valid());
		VFX_REQUIRE(loaded->get_emitter_count() == 2);
		SIGNAL_WATCH(loaded.ptr(), "shaders_changed");
		MessageQueue::get_singleton()->flush();
		// Only a compile at the deferred recompile announces new shaders.
		SIGNAL_CHECK("shaders_changed", { {} });
		SIGNAL_UNWATCH(loaded.ptr(), "shaders_changed");
		for (int i = 0; i < 2; i++) {
			const Ref<Shader> shader = loaded->get_emitter_shader(i);
			VFX_REQUIRE(shader.is_valid());
			CHECK(shader->get_code() == VFXCompiler::compile(loaded, i).code);
		}
		CHECK(DirAccess::remove_absolute(path) == OK);
	}
}

struct ShaderReader {
	VFXSystem *system = nullptr;
	// Every reader waits until all have started, so they ask at the same time.
	SafeNumeric<int> *started = nullptr;
	int reader_count = 0;
	LocalVector<Ref<Shader>> shaders;
	bool errors = false;

	static void read(void *p_self) {
		ShaderReader *self = static_cast<ShaderReader *>(p_self);
		self->started->increment();
		while (self->started->get() < self->reader_count) {
			OS::get_singleton()->delay_usec(10);
		}
		for (int pass = 0; pass < 10; pass++) {
			for (int i = 0; i < self->system->get_emitter_count(); i++) {
				const Ref<Shader> shader = self->system->get_emitter_shader(i);
				self->errors = self->errors || !self->system->get_emitter_errors(i).is_empty();
				self->system->get_emitter_parameter_snapshot(i);
				if (pass == 0) {
					self->shaders.push_back(shader);
				} else if (self->shaders[i] != shader) {
					self->errors = true;
				}
			}
		}
	}
};

TEST_CASE("[SceneTree][VFX] Scenes instantiated on several threads can share a system") {
	MessageQueue::get_singleton()->flush();
	Ref<VFXSystem> system;
	system.instantiate();
	LocalVector<Ref<TestBlock>> blocks;
	for (int i = 0; i < 4; i++) {
		Ref<VFXEmitter> emitter = make_emitter();
		Ref<TestBlock> block = make_block();
		block->write_velocity = true;
		emitter->add_block(VFXBlock::STAGE_UPDATE, block);
		system->add_emitter(emitter);
		blocks.push_back(block);
	}
	MessageQueue::get_singleton()->flush();
	SIGNAL_WATCH(system.ptr(), "shaders_changed");
	for (const Ref<TestBlock> &block : blocks) {
		block->set_amount(2.0);
	}

	// Every thread asks for every shader: each emitter is compiled once, by whichever comes first,
	// and all of them get the same shader objects.
	ShaderReader readers[4];
	Thread threads[4];
	SafeNumeric<int> started;
	for (int i = 0; i < 4; i++) {
		readers[i].system = system.ptr();
		readers[i].started = &started;
		readers[i].reader_count = 4;
		threads[i].start(&ShaderReader::read, &readers[i]);
	}
	for (int i = 0; i < 4; i++) {
		threads[i].wait_to_finish();
	}
	// What the threads asked the rendering server to do.
	RenderingServer::get_singleton()->sync();
	for (const Ref<TestBlock> &block : blocks) {
		CHECK(block->generate_count == 2);
	}
	for (int i = 0; i < 4; i++) {
		CHECK_FALSE(readers[i].errors);
		VFX_REQUIRE(readers[i].shaders.size() == 4);
		for (int j = 0; j < 4; j++) {
			CHECK(readers[i].shaders[j].is_valid());
			CHECK(readers[i].shaders[j] == system->get_emitter_shader(j));
		}
	}
	VFX_REQUIRE(system->get_emitter_shader(0).is_valid());
	CHECK(system->get_emitter_shader(0)->get_code().contains("VELOCITY.y = 2.0;"));
	// A thread other than the main one does not announce the new shaders: the queued recompile
	// does, on the main thread.
	SIGNAL_CHECK_FALSE("shaders_changed");
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK("shaders_changed", { {} });
	SIGNAL_UNWATCH(system.ptr(), "shaders_changed");
}

TEST_CASE("[SceneTree][VFX] A zero emission basis does not turn the particle size into NaN") {
	Ref<VFXSystem> system;
	system.instantiate();
	system->add_emitter(make_emitter());
	const String code = VFXCompiler::compile(system, 0).code;
	// While the node's scale is 0 the basis copied from EMISSION_TRANSFORM is all zero, and
	// normalize() of a zero vector is NaN: each axis falls back to the identity one.
	CHECK_FALSE(code.contains("normalize(TRANSFORM["));
	CHECK(code.contains("float vfx_x = length(TRANSFORM[0].xyz);"));
	CHECK(code.contains("TRANSFORM[0].xyz = (vfx_x > 0.000001 ? TRANSFORM[0].xyz / vfx_x : vec3(1.0, 0.0, 0.0)) * vfx_scale;"));
	CHECK(code.contains("TRANSFORM[1].xyz = (vfx_y > 0.000001 ? TRANSFORM[1].xyz / vfx_y : vec3(0.0, 1.0, 0.0)) * vfx_scale;"));
	CHECK(code.contains("TRANSFORM[2].xyz = (vfx_z > 0.000001 ? TRANSFORM[2].xyz / vfx_z : vec3(0.0, 0.0, 1.0)) * vfx_scale;"));
	CHECK(is_valid_shader(code));
}

TEST_CASE("[SceneTree][VFX] Randoms, locals and custom attributes") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> emitter = make_emitter();
	system->add_emitter(emitter);
	// process() only seeds its random numbers when a block uses them.
	const String unseeded = VFXCompiler::compile(system, 0).code;
	CHECK(unseeded.count("uint vfx_seed") == 1);

	Ref<TestBlock> block = make_block();
	block->use_random = true;
	emitter->add_block(VFXBlock::STAGE_UPDATE, block);
	const VFXCompileResult result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.is_empty());
	CHECK(result.code.count("uint vfx_seed") == 2);
	CHECK(result.code.contains("float vfx_jitter_0;"));
	CHECK(result.code.contains("vfx_jitter_0 = vfx_random(vfx_seed);"));
	CHECK(result.code.contains("CUSTOM.x = vfx_jitter_0;"));
	// `heat` lands next to `size`, and start() clears the slot even though only process() uses it.
	CHECK(result.code.contains("USERDATA1.yz = vec2(vfx_random(vfx_seed));"));
	CHECK(result.code.find("USERDATA1 = vec4(0.0);") < result.code.find("void process()"));
	CHECK(is_valid_shader(result.code));
}

// Compiles an emitter holding only the given Initialize block.
static VFXCompileResult compile_with_block(const Ref<VFXBlock> &p_block, double p_lifetime = 1.0, bool p_local_coords = false) {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> emitter = make_emitter(VFXEmitter::SPAWN_RATE, p_lifetime);
	emitter->set_local_coords(p_local_coords);
	system->add_emitter(emitter);
	CHECK(emitter->add_block(VFXBlock::STAGE_INIT, p_block));
	return VFXCompiler::compile(system, 0);
}

static void check_compiles(const Ref<VFXBlock> &p_block) {
	const VFXCompileResult result = compile_with_block(p_block);
	CHECK(result.errors.is_empty());
	CHECK(is_valid_shader(result.code));
}

TEST_CASE("[SceneTree][VFX] Every Initialize block compiles") {
	SUBCASE("Position shapes") {
		const LocalVector<int> shapes = enum_values("VFXBlockPositionShape", "Shape");
		CHECK(shapes.size() >= 5);
		for (const int shape : shapes) {
			for (const bool surface_only : { false, true }) {
				Ref<VFXBlockPositionShape> block;
				block.instantiate();
				block->set_shape((VFXBlockPositionShape::Shape)shape);
				block->set_surface_only(surface_only);
				block->set_inner_radius(0.25);
				CAPTURE(shape);
				CAPTURE(surface_only);
				check_compiles(block);
			}
		}
	}

	SUBCASE("Velocity modes") {
		const LocalVector<int> modes = enum_values("VFXBlockVelocity", "Mode");
		CHECK(modes.size() >= 3);
		for (const int mode : modes) {
			Ref<VFXBlockVelocity> block;
			block.instantiate();
			block->set_mode((VFXBlockVelocity::Mode)mode);
			CAPTURE(mode);
			check_compiles(block);
		}
	}

	SUBCASE("Single-mode blocks") {
		Ref<VFXBlockLifetime> lifetime;
		lifetime.instantiate();
		check_compiles(lifetime);
		Ref<VFXBlockSize> size;
		size.instantiate();
		check_compiles(size);
		Ref<VFXBlockColor> color;
		color.instantiate();
		check_compiles(color);
		Ref<VFXBlockRotation> rotation;
		rotation.instantiate();
		check_compiles(rotation);
	}

	SUBCASE("Colour with a gradient") {
		Ref<VFXBlockColor> block;
		block.instantiate();
		Ref<Gradient> gradient;
		gradient.instantiate();
		block->set_gradient(gradient);
		const VFXCompileResult result = compile_with_block(block);
		CHECK(result.errors.is_empty());
		CHECK(is_valid_shader(result.code));
		CHECK(result.code.contains("uniform sampler2D t_0"));
		CHECK(result.code.contains("texture(t_0, vec2("));
		// The gradient replaces the constant colour.
		CHECK_FALSE(result.code.contains("vec4(1.0, 1.0, 1.0, 1.0)"));
		VFX_REQUIRE(result.textures.has("t_0"));
		CHECK(Ref<GradientTexture1D>(result.textures["t_0"]).is_valid());
		CHECK(block->get_gradient_texture()->get_gradient() == gradient);
	}

	SUBCASE("Bound properties become uniforms") {
		Ref<VFXSystem> system;
		system.instantiate();
		CHECK(system->add_parameter("speed", VFXSystem::PARAM_FLOAT, 2.0) == OK);
		CHECK(system->add_parameter("tint", VFXSystem::PARAM_COLOR, Color(1, 0, 0)) == OK);
		Ref<VFXEmitter> emitter = make_emitter();
		system->add_emitter(emitter);
		Ref<VFXBlockVelocity> velocity;
		velocity.instantiate();
		velocity->bind_property("speed_min", "speed");
		Ref<VFXBlockColor> color;
		color.instantiate();
		color->bind_property("color", "tint");
		emitter->add_block(VFXBlock::STAGE_INIT, velocity);
		emitter->add_block(VFXBlock::STAGE_INIT, color);
		const VFXCompileResult result = VFXCompiler::compile(system, 0);
		CHECK(result.errors.is_empty());
		CHECK(result.code.contains("p_speed"));
		CHECK(result.code.contains("p_tint"));
		CHECK(is_valid_shader(result.code));
	}

	SUBCASE("Lifetime is clamped to the emitter lifetime") {
		Ref<VFXBlockLifetime> block;
		block.instantiate();
		block->set_min(5.0);
		block->set_max(5.0);
		const VFXCompileResult result = compile_with_block(block, 2.0);
		CHECK(result.errors.is_empty());
		// A random lifetime between min and max, at least 0.01, at most the emitter's 2.0.
		CHECK(result.code.contains("CUSTOM.w = min(max(mix(5.0, 5.0, vfx_rand_0), 0.01), 2.0);"));
		CHECK(is_valid_shader(result.code));
	}

	SUBCASE("A cone with no slope is a cylinder") {
		for (const bool surface_only : { false, true }) {
			CAPTURE(surface_only);
			Ref<VFXBlockPositionShape> block;
			block.instantiate();
			block->set_shape(VFXBlockPositionShape::SHAPE_CONE);
			block->set_angle_degrees(0.0);
			block->set_surface_only(surface_only);
			const VFXCompileResult result = compile_with_block(block);
			CHECK(result.errors.is_empty());
			CHECK(is_valid_shader(result.code));
			CHECK(result.code.contains("tan(radians(clamp(0.0, 0.0, 89.0)))"));
			// Without a slope the height cannot come from the radius: it is spread evenly.
			const int slope_check = result.code.find(" > 0.0001 ? (");
			VFX_REQUIRE(slope_check != -1);
			const String height = result.code.substr(slope_check, result.code.find("\n", slope_check) - slope_check);
			CHECK(height.contains(" : vfx_rand_"));
			CHECK(height.contains(" * vfx_height_"));
		}
	}

	SUBCASE("A colour gradient bound to a parameter that holds no gradient yet") {
		Ref<VFXSystem> system;
		system.instantiate();
		system->add_parameter("fade", VFXSystem::PARAM_GRADIENT, Variant());
		Ref<VFXEmitter> emitter = make_emitter();
		Ref<VFXBlockColor> color;
		color.instantiate();
		color->bind_property("gradient", "fade");
		emitter->add_block(VFXBlock::STAGE_INIT, color);
		system->add_emitter(emitter);
		const VFXCompileResult result = VFXCompiler::compile(system, 0);
		CHECK(result.errors.is_empty());
		CHECK(is_valid_shader(result.code));
		CHECK(result.code.contains("uniform sampler2D p_fade : repeat_disable;"));
		CHECK(result.code.contains("texture(p_fade, vec2("));
		CHECK(result.textures.is_empty());

		// The instance samples a texture without a gradient, until it is given one.
		VFXInstance3D *instance = memnew(VFXInstance3D);
		instance->set_autoplay(false);
		SceneTree::get_singleton()->get_root()->add_child(instance);
		instance->set_system(system);
		const GPUParticles3D *node = instance->get_emitter_node(0);
		VFX_REQUIRE(node != nullptr);
		const Ref<ShaderMaterial> material = node->get_process_material();
		VFX_REQUIRE(material.is_valid());
		const Ref<GradientTexture1D> texture = material->get_shader_parameter("p_fade");
		VFX_REQUIRE(texture.is_valid());
		CHECK(texture->get_gradient().is_null());
		Ref<Gradient> gradient;
		gradient.instantiate();
		instance->set_parameter("fade", gradient);
		CHECK(material->get_shader_parameter("p_fade") == Variant(texture));
		CHECK(texture->get_gradient() == gradient);
		memdelete(instance);
	}

	SUBCASE("Rotation declares angular_velocity") {
		Ref<VFXBlockRotation> block;
		block.instantiate();
		block->set_angular_velocity_max_degrees(90.0);
		const VFXCompileResult result = compile_with_block(block);
		CHECK(result.errors.is_empty());
		// angular_velocity lands next to size in USERDATA1.
		CHECK(result.code.contains("USERDATA1.y = radians("));
		CHECK(result.code.contains("CUSTOM.x = radians("));
	}

	SUBCASE("Position offsets follow the emission transform, also in local coordinates") {
		Ref<VFXBlockPositionShape> block;
		block.instantiate();
		block->set_shape(VFXBlockPositionShape::SHAPE_SPHERE);
		const VFXCompileResult global_result = compile_with_block(block, 1.0, false);
		const VFXCompileResult local_result = compile_with_block(block, 1.0, true);
		CHECK(global_result.code.contains("TRANSFORM[3].xyz += (EMISSION_TRANSFORM * vec4("));
		// EMISSION_TRANSFORM is the identity under local_coords, so the same code is right.
		CHECK(local_result.code == global_result.code);
	}

	SUBCASE("A point shape adds no offset") {
		Ref<VFXBlockPositionShape> block;
		block.instantiate();
		block->set_shape(VFXBlockPositionShape::SHAPE_POINT);
		const VFXCompileResult result = compile_with_block(block);
		CHECK(result.errors.is_empty());
		CHECK(result.code.count("TRANSFORM[3].xyz +=") == 0);
	}

	SUBCASE("Determinism") {
		Ref<VFXBlockPositionShape> a;
		a.instantiate();
		a->set_shape(VFXBlockPositionShape::SHAPE_BOX);
		a->set_surface_only(true);
		Ref<VFXBlockPositionShape> b = a->duplicate();
		CHECK(compile_with_block(a).code == compile_with_block(b).code);
	}

	SUBCASE("Blocks are Initialize-only") {
		Ref<VFXEmitter> emitter = make_emitter();
		const Ref<VFXBlock> blocks[] = {
			memnew(VFXBlockPositionShape),
			memnew(VFXBlockVelocity),
			memnew(VFXBlockLifetime),
			memnew(VFXBlockSize),
			memnew(VFXBlockColor),
			memnew(VFXBlockRotation),
		};
		for (const Ref<VFXBlock> &block : blocks) {
			CHECK(block->get_supported_stages() == VFXBlock::STAGE_INIT);
			CHECK_FALSE(emitter->add_block(VFXBlock::STAGE_UPDATE, block));
			CHECK(emitter->add_block(VFXBlock::STAGE_INIT, block));
		}
		CHECK(emitter->get_update_blocks().size() == 0);
	}

	SUBCASE("Every property edit emits changed") {
		Ref<VFXBlockPositionShape> shape;
		shape.instantiate();
		SIGNAL_WATCH(shape.ptr(), "changed");
		shape->set_shape(VFXBlockPositionShape::SHAPE_BOX);
		SIGNAL_CHECK("changed", { {} });
		shape->set_radius(2.0);
		SIGNAL_CHECK("changed", { {} });
		shape->set_inner_radius(0.5);
		SIGNAL_CHECK("changed", { {} });
		shape->set_extents(Vector3(2, 2, 2));
		SIGNAL_CHECK("changed", { {} });
		shape->set_height(3.0);
		SIGNAL_CHECK("changed", { {} });
		shape->set_angle_degrees(40.0);
		SIGNAL_CHECK("changed", { {} });
		shape->set_surface_only(true);
		SIGNAL_CHECK("changed", { {} });
		// Setting the same value again is not an edit.
		shape->set_surface_only(true);
		SIGNAL_CHECK_FALSE("changed");
		SIGNAL_UNWATCH(shape.ptr(), "changed");

		Ref<VFXBlockColor> color;
		color.instantiate();
		Ref<Gradient> gradient;
		gradient.instantiate();
		SIGNAL_WATCH(color.ptr(), "changed");
		color->set_gradient(gradient);
		SIGNAL_CHECK("changed", { {} });
		// Editing the gradient itself reaches the block, so the system recompiles.
		gradient->add_point(0.5, Color(1, 0, 0));
		SIGNAL_CHECK("changed", { {} });
		SIGNAL_UNWATCH(color.ptr(), "changed");
	}
}

// Compiles an emitter holding only the given Update block.
static VFXCompileResult compile_with_update_block(const Ref<VFXBlock> &p_block, bool p_local_coords = false) {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> emitter = make_emitter();
	emitter->set_local_coords(p_local_coords);
	system->add_emitter(emitter);
	CHECK(emitter->add_block(VFXBlock::STAGE_UPDATE, p_block));
	return VFXCompiler::compile(system, 0);
}

static void check_update_compiles(const Ref<VFXBlock> &p_block) {
	const VFXCompileResult result = compile_with_update_block(p_block);
	CHECK(result.errors.is_empty());
	CHECK(is_valid_shader(result.code));
}

static Ref<Gradient> make_gradient() {
	Ref<Gradient> gradient;
	gradient.instantiate();
	return gradient;
}

static Ref<Curve> make_curve() {
	Ref<Curve> curve;
	curve.instantiate();
	curve->add_point(Vector2(0, 1));
	curve->add_point(Vector2(1, 0));
	return curve;
}

// The part of the source from the marker to the end of the source.
static String section_after(const String &p_code, const String &p_marker) {
	const int from = p_code.find(p_marker);
	REQUIRE(from != -1);
	return from == -1 ? String() : p_code.substr(from);
}

TEST_CASE("[SceneTree][VFX] Every Update block compiles") {
	SUBCASE("Single-mode blocks") {
		Ref<VFXBlockForce> force;
		force.instantiate();
		check_update_compiles(force);
		Ref<VFXBlockDrag> drag;
		drag.instantiate();
		check_update_compiles(drag);
		Ref<VFXBlockTurbulence> turbulence;
		turbulence.instantiate();
		check_update_compiles(turbulence);
		Ref<VFXBlockAttract> attract;
		attract.instantiate();
		check_update_compiles(attract);
		attract->set_kill_radius(0.5);
		check_update_compiles(attract);
		Ref<VFXBlockAngularVelocity> angular;
		angular.instantiate();
		check_update_compiles(angular);
		Ref<VFXBlockOrientAlongVelocity> orient;
		orient.instantiate();
		check_update_compiles(orient);
	}

	SUBCASE("Collide responses") {
		const LocalVector<int> responses = enum_values("VFXBlockCollide", "Response");
		CHECK(responses.size() >= 3);
		for (const int response : responses) {
			Ref<VFXBlockCollide> block;
			block.instantiate();
			block->set_response((VFXBlockCollide::Response)response);
			CAPTURE(response);
			const VFXCompileResult result = compile_with_update_block(block);
			CHECK(result.errors.is_empty());
			CHECK(is_valid_shader(result.code));
			CHECK(result.code.contains("COLLIDED"));
			CHECK(result.code.contains("COLLISION_NORMAL") == (response != VFXBlockCollide::RESPONSE_KILL));
			CHECK(result.code.contains("COLLISION_DEPTH") == (response != VFXBlockCollide::RESPONSE_KILL));
		}
	}

	SUBCASE("Forces use the frame time and the noise is a function of position and time") {
		Ref<VFXBlockForce> force;
		force.instantiate();
		const String force_code = compile_with_update_block(force).code;
		CHECK(force_code.contains("VELOCITY += vec3(0.0, -9.8, 0.0) * DELTA;"));

		Ref<VFXBlockDrag> drag;
		drag.instantiate();
		const String drag_code = compile_with_update_block(drag).code;
		CHECK(drag_code.contains("exp("));
		CHECK(drag_code.contains("DELTA"));

		Ref<VFXBlockTurbulence> turbulence;
		turbulence.instantiate();
		const String turbulence_code = compile_with_update_block(turbulence).code;
		CHECK(turbulence_code.contains("TIME"));
		CHECK(turbulence_code.contains("DELTA"));
		// process() draws no random numbers: they would repeat every frame.
		CHECK(turbulence_code.count("uint vfx_seed") == 1);

		// Two turbulence blocks share one noise function.
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> emitter = make_emitter();
		system->add_emitter(emitter);
		emitter->add_block(VFXBlock::STAGE_UPDATE, turbulence);
		emitter->add_block(VFXBlock::STAGE_UPDATE, turbulence->duplicate());
		const VFXCompileResult result = VFXCompiler::compile(system, 0);
		CHECK(result.errors.is_empty());
		CHECK(result.code.count("float vfx_noise(") == 1);
		CHECK(is_valid_shader(result.code));
	}

	SUBCASE("Orient along velocity keeps the basis when the particle is at rest") {
		Ref<VFXBlockOrientAlongVelocity> orient;
		orient.instantiate();
		const String code = compile_with_update_block(orient).code;
		CHECK(code.contains("length(VELOCITY)"));
		CHECK(code.contains("> 0.001"));
	}

	SUBCASE("Colour over life multiplies the colour captured at spawn") {
		Ref<VFXBlockColorOverLife> block;
		block.instantiate();
		// Without a gradient the block does nothing, and nothing is captured.
		VFXCompileResult result = compile_with_update_block(block);
		CHECK(result.errors.is_empty());
		CHECK_FALSE(result.code.contains("USERDATA2"));
		CHECK(is_valid_shader(result.code));

		block->set_gradient(make_gradient());
		result = compile_with_update_block(block);
		CHECK(result.errors.is_empty());
		CHECK(is_valid_shader(result.code));
		// `size` takes USERDATA1.x, so the whole-slot vec4 goes to USERDATA2.
		const int copy = result.code.find("USERDATA2 = COLOR;");
		VFX_REQUIRE(copy != -1);
		CHECK(copy < result.code.find("void process()"));
		const String process = section_after(result.code, "void process()");
		CHECK(process.contains("COLOR = USERDATA2 * "));
		CHECK_FALSE(process.contains("COLOR *="));
		CHECK_FALSE(process.contains("COLOR = COLOR"));
		// The same sRGB to linear conversion as the Color block.
		CHECK(process.contains("12.92"));
		VFX_REQUIRE(result.textures.has("t_0"));
		CHECK(Ref<GradientTexture1D>(result.textures["t_0"]).is_valid());
		CHECK(block->get_gradient_texture()->get_gradient() == block->get_gradient());
	}

	SUBCASE("Size over life multiplies the size captured at spawn") {
		Ref<VFXBlockSizeOverLife> block;
		block.instantiate();
		VFXCompileResult result = compile_with_update_block(block);
		CHECK(result.errors.is_empty());
		// Nothing is captured either.
		CHECK_FALSE(result.code.contains("USERDATA1.y = USERDATA1.x;"));
		CHECK_FALSE(result.code.contains("USERDATA1.y"));

		block->set_curve(make_curve());
		result = compile_with_update_block(block);
		CHECK(result.errors.is_empty());
		CHECK(is_valid_shader(result.code));
		const int copy = result.code.find("USERDATA1.y = USERDATA1.x;");
		VFX_REQUIRE(copy != -1);
		CHECK(copy < result.code.find("void process()"));
		const String process = section_after(result.code, "void process()");
		CHECK(process.contains("USERDATA1.x = USERDATA1.y * "));
		CHECK_FALSE(process.contains("USERDATA1.x *="));
		VFX_REQUIRE(result.textures.has("t_0"));
		CHECK(Ref<CurveTexture>(result.textures["t_0"]).is_valid());
		CHECK(block->get_curve_texture()->get_curve() == block->get_curve());
	}

	SUBCASE("The capture happens after every Initialize block") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> emitter = make_emitter();
		system->add_emitter(emitter);
		Ref<VFXBlockSizeOverLife> over_life;
		over_life.instantiate();
		over_life->set_curve(make_curve());
		emitter->add_block(VFXBlock::STAGE_UPDATE, over_life);
		Ref<VFXBlockSize> size;
		size.instantiate();
		emitter->add_block(VFXBlock::STAGE_INIT, size);
		Ref<VFXBlockColor> color;
		color.instantiate();
		emitter->add_block(VFXBlock::STAGE_INIT, color);

		const VFXCompileResult result = VFXCompiler::compile(system, 0);
		CHECK(result.errors.is_empty());
		const int copy = result.code.find("USERDATA1.y = USERDATA1.x;");
		VFX_REQUIRE(copy != -1);
		CHECK(copy > result.code.find("// Size"));
		CHECK(copy > result.code.find("// Color"));
		CHECK(copy < result.code.find("void process()"));
		// Only the size is captured: no colour block of this kind is present.
		CHECK_FALSE(result.code.contains("USERDATA2"));
		CHECK(is_valid_shader(result.code));

		// A disabled block captures nothing.
		over_life->set_enabled(false);
		CHECK_FALSE(VFXCompiler::compile(system, 0).code.contains("USERDATA1.y"));
	}

	SUBCASE("Angular velocity integrates into the angle") {
		Ref<VFXBlockAngularVelocity> block;
		block.instantiate();
		const VFXCompileResult result = compile_with_update_block(block);
		CHECK(result.code.contains("CUSTOM.x += USERDATA1.y * DELTA;"));
		CHECK(is_valid_shader(result.code));
	}

	SUBCASE("Bound properties become uniforms") {
		Ref<VFXSystem> system;
		system.instantiate();
		CHECK(system->add_parameter("wind", VFXSystem::PARAM_VECTOR3, Vector3(1, 0, 0)) == OK);
		CHECK(system->add_parameter("thick", VFXSystem::PARAM_FLOAT, 1.0) == OK);
		CHECK(system->add_parameter("pull", VFXSystem::PARAM_VECTOR3, Vector3()) == OK);
		CHECK(system->add_parameter("fade", VFXSystem::PARAM_GRADIENT, Variant()) == OK);
		Ref<VFXEmitter> emitter = make_emitter();
		system->add_emitter(emitter);
		Ref<VFXBlockForce> force;
		force.instantiate();
		force->bind_property("force", "wind");
		Ref<VFXBlockDrag> drag;
		drag.instantiate();
		drag->bind_property("coefficient", "thick");
		Ref<VFXBlockAttract> attract;
		attract.instantiate();
		attract->bind_property("target", "pull");
		Ref<VFXBlockColorOverLife> color;
		color.instantiate();
		color->bind_property("gradient", "fade");
		emitter->add_block(VFXBlock::STAGE_UPDATE, force);
		emitter->add_block(VFXBlock::STAGE_UPDATE, drag);
		emitter->add_block(VFXBlock::STAGE_UPDATE, attract);
		emitter->add_block(VFXBlock::STAGE_UPDATE, color);

		const VFXCompileResult result = VFXCompiler::compile(system, 0);
		CHECK(result.errors.is_empty());
		CHECK(result.code.contains("uniform vec3 p_wind;"));
		CHECK(result.code.contains("uniform float p_thick;"));
		CHECK(result.code.contains("uniform vec3 p_pull;"));
		CHECK(result.code.contains("uniform sampler2D p_fade : repeat_disable;"));
		CHECK(result.code.contains("texture(p_fade, vec2("));
		// A bound gradient needs the capture even though the block holds none.
		CHECK(result.code.contains("USERDATA2 = COLOR;"));
		CHECK(result.used_parameters.size() == 4);
		CHECK(is_valid_shader(result.code));
	}

	SUBCASE("Collide kill still fires the on-collision event") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> drops = make_emitter();
		Ref<VFXEmitter> splash = make_emitter(VFXEmitter::SPAWN_EVENT);
		drops->set_event_target(1);
		drops->set_event_trigger(VFXEmitter::EVENT_ON_COLLISION);
		drops->set_event_count(2);
		system->add_emitter(drops);
		system->add_emitter(splash);
		Ref<VFXBlockCollide> collide;
		collide.instantiate();
		collide->set_response(VFXBlockCollide::RESPONSE_KILL);
		drops->add_block(VFXBlock::STAGE_UPDATE, collide);

		const VFXCompileResult result = VFXCompiler::compile(system, 0);
		CHECK(result.errors.is_empty());
		CHECK(is_valid_shader(result.code));
		const int kill = result.code.find("ACTIVE = false;", result.code.find("// Collide"));
		VFX_REQUIRE(kill != -1);
		// Nothing between the kill and the event can stop the event: no return, no else.
		const int event = result.code.find("emit_subparticle(", kill);
		VFX_REQUIRE(event != -1);
		const String between = result.code.substr(kill, event - kill);
		CHECK_FALSE(between.contains("return"));
		CHECK_FALSE(between.contains("else"));
		// The particle was not in contact before: it is the frame the contact begins.
		CHECK(between.contains("if (COLLIDED && USERDATA1.y < 0.5) {"));
		CHECK(result.code.count("emit_subparticle(") == 2);
	}

	SUBCASE("A particle that a block kills fires no on-death event") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> drops = make_emitter();
		system->add_emitter(drops);
		system->add_emitter(make_emitter(VFXEmitter::SPAWN_EVENT));
		drops->set_event_target(1);
		drops->set_event_trigger(VFXEmitter::EVENT_ON_DEATH);
		Ref<VFXBlockAttract> attract;
		attract.instantiate();
		attract->set_kill_radius(0.5);
		drops->add_block(VFXBlock::STAGE_UPDATE, attract);
		Ref<VFXBlockCollide> collide;
		collide.instantiate();
		collide->set_response(VFXBlockCollide::RESPONSE_KILL);
		drops->add_block(VFXBlock::STAGE_UPDATE, collide);

		const VFXCompileResult result = VFXCompiler::compile(system, 0);
		CHECK(result.errors.is_empty());
		CHECK(is_valid_shader(result.code));
		// Both kills come before the death branch, which only a particle still alive enters.
		const int death = result.code.find("if (ACTIVE && (CUSTOM.y >= 1.0 || (1.0 - CUSTOM.y) * CUSTOM.w <= DELTA)) {");
		VFX_REQUIRE(death != -1);
		CHECK(result.code.find("// Attract") < death);
		CHECK(result.code.find("// Collide") < death);
		CHECK(result.code.find("emit_subparticle(") > death);
		CHECK(result.code.count("emit_subparticle(") == 1);
	}

	SUBCASE("An on-collision event fires when a contact begins, not on every frame of it") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> drops = make_emitter();
		Ref<VFXEmitter> splash = make_emitter(VFXEmitter::SPAWN_EVENT);
		system->add_emitter(drops);
		system->add_emitter(splash);
		drops->set_event_target(1);
		drops->set_event_count(2);
		Ref<VFXBlockCollide> collide;
		collide.instantiate();
		drops->add_block(VFXBlock::STAGE_UPDATE, collide);

		// `size` is USERDATA1.x; the "in contact last frame" flag is the next float.
		drops->set_event_trigger(VFXEmitter::EVENT_ON_COLLISION);
		for (const int response : enum_values("VFXBlockCollide", "Response")) {
			CAPTURE(response);
			collide->set_response(VFXBlockCollide::Response(response));
			const VFXCompileResult result = VFXCompiler::compile(system, 0);
			CHECK(result.errors.is_empty());
			CHECK(is_valid_shader(result.code));
			const String events = section_after(result.code, "if (COLLIDED && USERDATA1.y < 0.5) {");
			CHECK(events.count("emit_subparticle(") == 2);
			// Written after the events, every frame, in contact or not: right after the brace that
			// closes the event `if` (both at the indentation of process()'s body), once.
			CHECK(events.contains("FLAG_EMIT_COLOR);\n\t}\n\tUSERDATA1.y = COLLIDED ? 1.0 : 0.0;\n"));
			CHECK(result.code.count("USERDATA1.y = COLLIDED") == 1);
			CHECK_FALSE(result.code.contains("if (COLLIDED) {\n\t\temit_subparticle"));
			// Cleared at spawn with the rest of the slot.
			CHECK(section_after(result.code, "void start()").contains("USERDATA1 = vec4(0.0);"));
		}

		// Other triggers, and an on-collision trigger without a target, do not use the float.
		const VFXEmitter::EventTrigger others[] = { VFXEmitter::EVENT_ON_DEATH, VFXEmitter::EVENT_INTERVAL };
		for (const VFXEmitter::EventTrigger trigger : others) {
			CAPTURE(int(trigger));
			drops->set_event_trigger(trigger);
			const VFXCompileResult result = VFXCompiler::compile(system, 0);
			CHECK(result.errors.is_empty());
			CHECK_FALSE(result.code.contains("USERDATA1.y"));
		}
		drops->set_event_trigger(VFXEmitter::EVENT_ON_COLLISION);
		drops->set_event_target(-1);
		splash->set_spawn_mode(VFXEmitter::SPAWN_RATE);
		VFXCompileResult result = VFXCompiler::compile(system, 0);
		CHECK(result.errors.is_empty());
		CHECK_FALSE(result.code.contains("USERDATA1.y"));
		drops->set_event_target(1);
		splash->set_spawn_mode(VFXEmitter::SPAWN_EVENT);

		// The flag counts toward the 24 floats: 23 custom floats and the size fill them.
		Ref<VFXBlockSetAttribute> three;
		three.instantiate();
		three->set_attribute_name("three");
		three->set_type(VFXBlockSetAttribute::TYPE_VECTOR3);
		drops->add_block(VFXBlock::STAGE_UPDATE, three);
		for (int i = 0; i < 5; i++) {
			Ref<VFXBlockSetAttribute> four;
			four.instantiate();
			four->set_attribute_name("four" + itos(i));
			four->set_type(VFXBlockSetAttribute::TYPE_VECTOR4);
			drops->add_block(VFXBlock::STAGE_UPDATE, four);
		}
		drops->set_event_trigger(VFXEmitter::EVENT_ON_DEATH);
		result = VFXCompiler::compile(system, 0);
		CHECK(result.errors.is_empty());
		drops->set_event_trigger(VFXEmitter::EVENT_ON_COLLISION);
		result = VFXCompiler::compile(system, 0);
		CHECK(result.errors.size() == 1);
		CHECK(result.errors.has("Custom attributes exceed 24 floats."));

		// A Set Attribute block cannot take the flag's name.
		Ref<VFXBlockSetAttribute> reserved;
		reserved.instantiate();
		reserved->set_attribute_name("was_colliding");
		Ref<VFXEmitter> other = make_emitter();
		other->add_block(VFXBlock::STAGE_UPDATE, reserved);
		system->add_emitter(other);
		result = VFXCompiler::compile(system, 2);
		CHECK(has_error_containing(result.errors, "reserved"));
	}

	SUBCASE("Blocks are Update-only, except the two that run in both stages") {
		Ref<VFXEmitter> emitter = make_emitter();
		const Ref<VFXBlock> update_only[] = {
			memnew(VFXBlockForce),
			memnew(VFXBlockDrag),
			memnew(VFXBlockTurbulence),
			memnew(VFXBlockAttract),
			memnew(VFXBlockColorOverLife),
			memnew(VFXBlockSizeOverLife),
			memnew(VFXBlockAngularVelocity),
			memnew(VFXBlockOrientAlongVelocity),
			memnew(VFXBlockCollide),
		};
		for (const Ref<VFXBlock> &block : update_only) {
			CHECK(block->get_supported_stages() == VFXBlock::STAGE_UPDATE);
			CHECK_FALSE(emitter->add_block(VFXBlock::STAGE_INIT, block));
			CHECK(emitter->add_block(VFXBlock::STAGE_UPDATE, block));
		}
		const Ref<VFXBlock> both[] = { memnew(VFXBlockSetAttribute), memnew(VFXBlockCustomCode) };
		for (const Ref<VFXBlock> &block : both) {
			CHECK(block->get_supported_stages() == (VFXBlock::STAGE_INIT | VFXBlock::STAGE_UPDATE));
			CHECK(emitter->add_block(VFXBlock::STAGE_INIT, block));
			// A block sits in one list only.
			CHECK(emitter->add_block(VFXBlock::STAGE_UPDATE, block->duplicate()));
		}
	}

	SUBCASE("Set attribute follows its type and works in both stages") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> emitter = make_emitter();
		system->add_emitter(emitter);
		Ref<VFXBlockSetAttribute> heat;
		heat.instantiate();
		heat->set_attribute_name("heat");
		heat->set_value(2.5);
		CHECK(heat->get_value().get_type() == Variant::FLOAT);
		emitter->add_block(VFXBlock::STAGE_INIT, heat);
		// Custom code reads the storage of `heat`: `size` is USERDATA1.x, so `heat` is USERDATA1.y.
		Ref<VFXBlockCustomCode> reader;
		reader.instantiate();
		reader->set_code("COLOR.r = USERDATA1.y;");
		emitter->add_block(VFXBlock::STAGE_UPDATE, reader);

		VFXCompileResult result = VFXCompiler::compile(system, 0);
		CHECK(result.errors.is_empty());
		CHECK(result.code.contains("USERDATA1.y = 2.5;"));
		CHECK(result.code.contains("COLOR.r = USERDATA1.y;"));
		CHECK(is_valid_shader(result.code));

		// The value follows the type, and the type decides the attribute's declaration.
		const Variant::Type types[] = { Variant::FLOAT, Variant::VECTOR2, Variant::VECTOR3, Variant::VECTOR4 };
		const LocalVector<int> type_values = enum_values("VFXBlockSetAttribute", "Type");
		// A new type needs its Variant type here.
		VFX_REQUIRE(type_values.size() == std::size(types));
		for (const int type : type_values) {
			Ref<VFXBlockSetAttribute> block;
			block.instantiate();
			block->set_attribute_name("data");
			block->set_type((VFXBlockSetAttribute::Type)type);
			CAPTURE(type);
			CHECK(block->get_value().get_type() == types[type]);
			PropertyInfo value_info;
			List<PropertyInfo> properties;
			block->get_property_list(&properties);
			for (const PropertyInfo &property : properties) {
				if (property.name == "value") {
					value_info = property;
				}
			}
			CHECK(value_info.type == types[type]);
			Ref<VFXSystem> single;
			single.instantiate();
			Ref<VFXEmitter> single_emitter = make_emitter();
			single->add_emitter(single_emitter);
			single_emitter->add_block(VFXBlock::STAGE_UPDATE, block);
			result = VFXCompiler::compile(single, 0);
			CHECK(result.errors.is_empty());
			CHECK(is_valid_shader(result.code));
		}

		Ref<VFXBlockSetAttribute> vector;
		vector.instantiate();
		vector->set_attribute_name("dir");
		vector->set_type(VFXBlockSetAttribute::TYPE_VECTOR3);
		vector->set_value(Vector3(1, 2, 3));
		CHECK(vector->get_value() == Variant(Vector3(1, 2, 3)));
		// Changing the type keeps the components that still fit.
		vector->set_type(VFXBlockSetAttribute::TYPE_VECTOR2);
		CHECK(vector->get_value() == Variant(Vector2(1, 2)));
		// A value of another type is converted to the block's type.
		vector->set_value(Vector3(4, 5, 6));
		CHECK(vector->get_value() == Variant(Vector2(4, 5)));
	}

	SUBCASE("Set attribute: bound value, fixed attributes and mistakes") {
		Ref<VFXSystem> system;
		system.instantiate();
		CHECK(system->add_parameter("amount", VFXSystem::PARAM_FLOAT, 1.0) == OK);
		Ref<VFXEmitter> emitter = make_emitter();
		system->add_emitter(emitter);
		Ref<VFXBlockSetAttribute> bound;
		bound.instantiate();
		bound->set_attribute_name("heat");
		bound->bind_property("value", "amount");
		emitter->add_block(VFXBlock::STAGE_UPDATE, bound);
		VFXCompileResult result = VFXCompiler::compile(system, 0);
		CHECK(result.errors.is_empty());
		CHECK(result.code.contains("USERDATA1.y = p_amount;"));
		CHECK(is_valid_shader(result.code));

		// A fixed attribute is written in place.
		Ref<VFXBlockSetAttribute> angle;
		angle.instantiate();
		angle->set_attribute_name("angle");
		angle->set_value(1.0);
		emitter->add_block(VFXBlock::STAGE_UPDATE, angle);
		result = VFXCompiler::compile(system, 0);
		CHECK(result.errors.is_empty());
		CHECK(result.code.contains("CUSTOM.x = 1.0;"));

		// An empty name is reported with the block's name.
		Ref<VFXBlockSetAttribute> unnamed;
		unnamed.instantiate();
		emitter->add_block(VFXBlock::STAGE_UPDATE, unnamed);
		result = VFXCompiler::compile(system, 0);
		CHECK(has_error_containing(result.errors, "Set Attribute: "));
		emitter->remove_block(VFXBlock::STAGE_UPDATE, 2);

		// The two names the over-life blocks capture into are reserved.
		Ref<VFXBlockSetAttribute> reserved;
		reserved.instantiate();
		reserved->set_attribute_name("base_color");
		reserved->set_type(VFXBlockSetAttribute::TYPE_VECTOR4);
		emitter->add_block(VFXBlock::STAGE_UPDATE, reserved);
		result = VFXCompiler::compile(system, 0);
		CHECK(has_error_containing(result.errors, "reserved"));
		emitter->remove_block(VFXBlock::STAGE_UPDATE, 2);

		// The same name with two types is an error, once.
		Ref<VFXBlockSetAttribute> clash;
		clash.instantiate();
		clash->set_attribute_name("heat");
		clash->set_type(VFXBlockSetAttribute::TYPE_VECTOR2);
		emitter->add_block(VFXBlock::STAGE_UPDATE, clash);
		result = VFXCompiler::compile(system, 0);
		int declared = 0;
		for (const String &error : result.errors) {
			declared += error.contains("already declared") ? 1 : 0;
		}
		CHECK(declared == 1);
	}

	SUBCASE("Set attribute: changing the type and back restores the value") {
		Ref<VFXBlockSetAttribute> block;
		block.instantiate();
		block->set_attribute_name("dir");
		block->set_type(VFXBlockSetAttribute::TYPE_VECTOR3);
		block->set_value(Vector3(1, 2, 3));
		block->set_type(VFXBlockSetAttribute::TYPE_FLOAT);
		CHECK(block->get_value() == Variant(1.0));
		block->set_type(VFXBlockSetAttribute::TYPE_VECTOR3);
		CHECK(block->get_value() == Variant(Vector3(1, 2, 3)));
		block->set_type(VFXBlockSetAttribute::TYPE_VECTOR2);
		CHECK(block->get_value() == Variant(Vector2(1, 2)));
		block->set_type(VFXBlockSetAttribute::TYPE_VECTOR4);
		CHECK(block->get_value() == Variant(Vector4(1, 2, 3, 0)));
		block->set_type(VFXBlockSetAttribute::TYPE_VECTOR3);
		CHECK(block->get_value() == Variant(Vector3(1, 2, 3)));

		// As the Inspector does it: the type is changed, then the value, and both are undone.
		UndoRedo *undo_redo = memnew(UndoRedo);
		undo_redo->create_action("Set type");
		undo_redo->add_do_property(block.ptr(), "type", VFXBlockSetAttribute::TYPE_FLOAT);
		undo_redo->add_undo_property(block.ptr(), "type", block->get_type());
		undo_redo->commit_action();
		CHECK(block->get_value() == Variant(1.0));
		undo_redo->create_action("Set value");
		undo_redo->add_do_property(block.ptr(), "value", 5.0);
		undo_redo->add_undo_property(block.ptr(), "value", block->get_value());
		undo_redo->commit_action();
		CHECK(block->get_value() == Variant(5.0));
		undo_redo->undo();
		CHECK(block->get_value() == Variant(1.0));
		undo_redo->undo();
		CHECK(block->get_type() == VFXBlockSetAttribute::TYPE_VECTOR3);
		CHECK(block->get_value() == Variant(Vector3(1, 2, 3)));
		// Redone, the edited first component shows through the wider type.
		undo_redo->redo();
		undo_redo->redo();
		CHECK(block->get_value() == Variant(5.0));
		block->set_type(VFXBlockSetAttribute::TYPE_VECTOR3);
		CHECK(block->get_value() == Variant(Vector3(5, 2, 3)));
		memdelete(undo_redo);

		// A value of the block's type replaces all its components; missing ones are 0.
		block->set_value(Vector2(7, 8));
		CHECK(block->get_value() == Variant(Vector3(7, 8, 0)));

		// A file saved before the full value was kept loads with the same value, and saves the same.
		const String path = TestUtils::get_temp_path("vfx_set_attribute_old.tres");
		{
			Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
			VFX_REQUIRE(file.is_valid());
			file->store_string("[gd_resource type=\"VFXBlockSetAttribute\" format=3]\n\n[resource]\nattribute_name = &\"dir\"\ntype = 2\nvalue = Vector3(1, 2, 3)\n");
		}
		Ref<VFXBlockSetAttribute> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		VFX_REQUIRE(loaded.is_valid());
		CHECK(loaded->get_attribute_name() == StringName("dir"));
		CHECK(loaded->get_type() == VFXBlockSetAttribute::TYPE_VECTOR3);
		CHECK(loaded->get_value() == Variant(Vector3(1, 2, 3)));
		const Error save_error = ResourceSaver::save(loaded, path);
		VFX_REQUIRE(save_error == OK);
		CHECK(FileAccess::get_file_as_string(path).contains("value = Vector3(1, 2, 3)"));
		CHECK(DirAccess::remove_absolute(path) == OK);
	}

	SUBCASE("Determinism") {
		Ref<VFXBlockTurbulence> a;
		a.instantiate();
		a->set_frequency(2.0);
		Ref<VFXBlockTurbulence> b = a->duplicate();
		CHECK(compile_with_update_block(a).code == compile_with_update_block(b).code);
		CHECK(compile_with_update_block(a, true).code == compile_with_update_block(b, true).code);
	}

	SUBCASE("Every property edit emits changed") {
		Ref<VFXBlockForce> force;
		force.instantiate();
		SIGNAL_WATCH(force.ptr(), "changed");
		force->set_force(Vector3(1, 2, 3));
		SIGNAL_CHECK("changed", { {} });
		force->set_force(Vector3(1, 2, 3));
		SIGNAL_CHECK_FALSE("changed");
		SIGNAL_UNWATCH(force.ptr(), "changed");

		Ref<VFXBlockDrag> drag;
		drag.instantiate();
		SIGNAL_WATCH(drag.ptr(), "changed");
		drag->set_coefficient(3.0);
		SIGNAL_CHECK("changed", { {} });
		SIGNAL_UNWATCH(drag.ptr(), "changed");

		Ref<VFXBlockTurbulence> turbulence;
		turbulence.instantiate();
		SIGNAL_WATCH(turbulence.ptr(), "changed");
		turbulence->set_strength(3.0);
		SIGNAL_CHECK("changed", { {} });
		turbulence->set_frequency(3.0);
		SIGNAL_CHECK("changed", { {} });
		turbulence->set_scroll_speed(3.0);
		SIGNAL_CHECK("changed", { {} });
		SIGNAL_UNWATCH(turbulence.ptr(), "changed");

		Ref<VFXBlockAttract> attract;
		attract.instantiate();
		SIGNAL_WATCH(attract.ptr(), "changed");
		attract->set_target(Vector3(1, 1, 1));
		SIGNAL_CHECK("changed", { {} });
		attract->set_strength(3.0);
		SIGNAL_CHECK("changed", { {} });
		attract->set_kill_radius(3.0);
		SIGNAL_CHECK("changed", { {} });
		SIGNAL_UNWATCH(attract.ptr(), "changed");

		Ref<VFXBlockCollide> collide;
		collide.instantiate();
		SIGNAL_WATCH(collide.ptr(), "changed");
		collide->set_response(VFXBlockCollide::RESPONSE_SLIDE);
		SIGNAL_CHECK("changed", { {} });
		collide->set_bounce(0.9);
		SIGNAL_CHECK("changed", { {} });
		collide->set_friction(0.9);
		SIGNAL_CHECK("changed", { {} });
		SIGNAL_UNWATCH(collide.ptr(), "changed");

		Ref<VFXBlockSetAttribute> attribute;
		attribute.instantiate();
		SIGNAL_WATCH(attribute.ptr(), "changed");
		attribute->set_attribute_name("heat");
		SIGNAL_CHECK("changed", { {} });
		attribute->set_type(VFXBlockSetAttribute::TYPE_VECTOR3);
		SIGNAL_CHECK("changed", { {} });
		attribute->set_value(Vector3(1, 1, 1));
		SIGNAL_CHECK("changed", { {} });
		SIGNAL_UNWATCH(attribute.ptr(), "changed");

		Ref<VFXBlockCustomCode> code;
		code.instantiate();
		SIGNAL_WATCH(code.ptr(), "changed");
		code->set_code("COLOR.a = 0.5;");
		SIGNAL_CHECK("changed", { {} });
		code->set_code("COLOR.a = 0.5;");
		SIGNAL_CHECK_FALSE("changed");
		SIGNAL_UNWATCH(code.ptr(), "changed");

		Ref<VFXBlockColorOverLife> color;
		color.instantiate();
		Ref<Gradient> gradient = make_gradient();
		SIGNAL_WATCH(color.ptr(), "changed");
		color->set_gradient(gradient);
		SIGNAL_CHECK("changed", { {} });
		gradient->add_point(0.5, Color(1, 0, 0));
		SIGNAL_CHECK("changed", { {} });
		SIGNAL_UNWATCH(color.ptr(), "changed");

		Ref<VFXBlockSizeOverLife> size;
		size.instantiate();
		Ref<Curve> curve = make_curve();
		SIGNAL_WATCH(size.ptr(), "changed");
		size->set_curve(curve);
		SIGNAL_CHECK("changed", { {} });
		curve->add_point(Vector2(0.5, 0.5));
		SIGNAL_CHECK("changed", { {} });
		SIGNAL_UNWATCH(size.ptr(), "changed");
	}
}

TEST_CASE("[SceneTree][VFX] Invalid custom code is contained") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> broken = make_emitter();
	Ref<VFXEmitter> healthy = make_emitter();
	system->add_emitter(broken);
	system->add_emitter(healthy);
	Ref<VFXBlockCustomCode> custom;
	custom.instantiate();
	custom->set_code("COLOR.a = 0.5;");
	broken->add_block(VFXBlock::STAGE_UPDATE, custom);
	Ref<VFXBlockCustomCode> other;
	other.instantiate();
	other->set_code("COLOR.r = 0.25;");
	healthy->add_block(VFXBlock::STAGE_UPDATE, other);

	// A valid custom block compiles, and its code is inserted verbatim in its own scope.
	system->recompile_now();
	CHECK(system->get_emitter_errors(0).is_empty());
	Ref<Shader> good_shader = system->get_emitter_shader(0);
	VFX_REQUIRE(good_shader.is_valid());
	const String good_code = good_shader->get_code();
	CHECK(good_code.contains("// Custom Code\n\t{\n\t\tCOLOR.a = 0.5;\n\t}\n"));

	ERR_PRINT_OFF;
	custom->set_code("this is not glsl;");
	system->recompile_now();
	ERR_PRINT_ON;
	PackedStringArray errors = system->get_emitter_errors(0);
	VFX_REQUIRE(errors.size() == 1);
	CHECK(errors[0].begins_with("Custom Code: "));
	CHECK(errors[0].ends_with(" (line 1 of the block)."));
	// The emitter keeps its last good shader; the other emitter is not affected.
	CHECK(system->get_emitter_shader(0) == good_shader);
	CHECK(good_shader->get_code() == good_code);
	CHECK(system->get_emitter_errors(1).is_empty());
	Ref<Shader> other_shader = system->get_emitter_shader(1);
	VFX_REQUIRE(other_shader.is_valid());
	CHECK(is_valid_shader(other_shader->get_code()));
	CHECK(other_shader->get_code().contains("COLOR.r = 0.25;"));

	// The line is relative to the block's code, wherever the block sits in the shader.
	ERR_PRINT_OFF;
	custom->set_code("float a = 1.0;\n\nthis is not glsl;\n");
	system->recompile_now();
	ERR_PRINT_ON;
	errors = system->get_emitter_errors(0);
	VFX_REQUIRE(errors.size() == 1);
	CHECK(errors[0].begins_with("Custom Code: "));
	CHECK(errors[0].ends_with(" (line 3 of the block)."));

	// Same for an Initialize block that is not the first one.
	Ref<VFXBlockSetAttribute> before;
	before.instantiate();
	before->set_attribute_name("heat");
	broken->add_block(VFXBlock::STAGE_INIT, before);
	Ref<VFXBlockCustomCode> init_code;
	init_code.instantiate();
	init_code->set_code("COLOR.rgb = vec3(1.0);\nVELOCITY.y = nope;");
	broken->add_block(VFXBlock::STAGE_INIT, init_code);
	custom->set_code("COLOR.a = 0.5;");
	ERR_PRINT_OFF;
	system->recompile_now();
	ERR_PRINT_ON;
	errors = system->get_emitter_errors(0);
	VFX_REQUIRE(errors.size() == 1);
	CHECK(errors[0].begins_with("Custom Code: "));
	CHECK(errors[0].ends_with(" (line 2 of the block)."));
	CHECK(system->get_emitter_errors(1).is_empty());

	// Fixing the code clears the error and updates the shader.
	init_code->set_code("COLOR.rgb = vec3(1.0);");
	system->recompile_now();
	CHECK(system->get_emitter_errors(0).is_empty());
	CHECK(system->get_emitter_shader(0) == good_shader);
	CHECK(good_shader->get_code() != good_code);
	CHECK(good_shader->get_code().contains("COLOR.rgb = vec3(1.0);"));
	CHECK(is_valid_shader(good_shader->get_code()));

	// An error in a builder (a fixed attribute of the wrong type) is not a shader error and is
	// not blamed on custom code.
	ERR_PRINT_OFF;
	Ref<VFXBlockSetAttribute> broken_attribute;
	broken_attribute.instantiate();
	broken_attribute->set_attribute_name("color");
	broken_attribute->set_type(VFXBlockSetAttribute::TYPE_FLOAT);
	healthy->add_block(VFXBlock::STAGE_UPDATE, broken_attribute);
	system->recompile_now();
	ERR_PRINT_ON;
	errors = system->get_emitter_errors(1);
	VFX_REQUIRE(errors.size() == 1);
	CHECK_FALSE(errors[0].begins_with("Custom Code: "));
	CHECK(system->get_emitter_errors(0).is_empty());
}

// Compiles an emitter with the given custom blocks (one per entry, in order, in Update) after
// an optional extra block, and returns the errors of the compile.
static PackedStringArray compile_custom_errors(const Vector<String> &p_codes, const Ref<VFXBlock> &p_extra = Ref<VFXBlock>()) {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> emitter = make_emitter();
	system->add_emitter(emitter);
	if (p_extra.is_valid()) {
		emitter->add_block(VFXBlock::STAGE_UPDATE, p_extra);
	}
	for (const String &code : p_codes) {
		Ref<VFXBlockCustomCode> block;
		block.instantiate();
		block->set_code(code);
		emitter->add_block(VFXBlock::STAGE_UPDATE, block);
	}
	return VFXCompiler::compile(system, 0).errors;
}

TEST_CASE("[SceneTree][VFX] Custom code errors are blamed on the block wherever they are found") {
	SUBCASE("An extra closing brace ends process() early") {
		const PackedStringArray errors = compile_custom_errors({ "float x = 1.0;\nCOLOR.a = x; }" });
		VFX_REQUIRE(errors.size() == 1);
		CHECK(errors[0].begins_with("Custom Code: "));
		CHECK(errors[0].ends_with(" (line 2 of the block)."));
	}

	SUBCASE("An unclosed brace") {
		const PackedStringArray errors = compile_custom_errors({ "if (true) {\nCOLOR.a = 0.5;" });
		VFX_REQUIRE(errors.size() == 1);
		CHECK(errors[0].begins_with("Custom Code: "));
		CHECK(errors[0].ends_with(" (line 2 of the block)."));
	}

	SUBCASE("An unterminated comment") {
		const PackedStringArray errors = compile_custom_errors({ "/* never closed\nCOLOR.a = 0.5;" });
		VFX_REQUIRE(errors.size() == 1);
		CHECK(errors[0].begins_with("Custom Code: "));
		CHECK(errors[0].ends_with(" (line 2 of the block)."));
	}

	SUBCASE("Trailing blank lines do not count") {
		const PackedStringArray errors = compile_custom_errors({ "if (true) {\nCOLOR.a = 0.5;\n\n\n" });
		VFX_REQUIRE(errors.size() == 1);
		CHECK(errors[0].ends_with(" (line 2 of the block)."));
	}

	SUBCASE("The culprit is the block that breaks it, not the one the error lands in") {
		// The first block closes process(), so the second block's lines are where the parser stops.
		const PackedStringArray errors = compile_custom_errors({ "float x = 1.0;\nCOLOR.a = x; }", "COLOR.r = 0.25;" });
		VFX_REQUIRE(errors.size() == 1);
		CHECK(errors[0].begins_with("Custom Code: "));
		CHECK(errors[0].ends_with(" (line 2 of the block)."));
		// Reversed: the culprit comes second and is the only one with two lines.
		const PackedStringArray reversed = compile_custom_errors({ "COLOR.r = 0.25;", "float x = 1.0;\nCOLOR.a = x; }" });
		VFX_REQUIRE(reversed.size() == 1);
		CHECK(reversed[0].ends_with(" (line 2 of the block)."));
	}

	SUBCASE("Of two Custom Code blocks in one stage, the broken second one is blamed") {
		// The line counts within the second block: the first one has three lines.
		const PackedStringArray errors = compile_custom_errors({ "float a = 1.0;\nfloat b = a;\nCOLOR.a = b;", "nope = 1.0;" });
		VFX_REQUIRE(errors.size() == 1);
		CHECK(errors[0].begins_with("Custom Code: "));
		CHECK(errors[0].ends_with(" (line 1 of the block)."));
	}

	SUBCASE("Code with Windows line endings") {
		CHECK(compile_custom_errors({ "COLOR.a = 0.5;\r\nCOLOR.r = 0.25;\r\n" }).is_empty());
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> emitter = make_emitter();
		system->add_emitter(emitter);
		Ref<VFXBlockCustomCode> block;
		block.instantiate();
		block->set_code("COLOR.a = 0.5;\r\nCOLOR.r = 0.25;\r\n");
		emitter->add_block(VFXBlock::STAGE_UPDATE, block);
		const String code = VFXCompiler::compile(system, 0).code;
		CHECK_FALSE(code.contains("\r"));
		CHECK(code.contains("\t\tCOLOR.a = 0.5;\n\t\tCOLOR.r = 0.25;\n"));
		// The lines of an error are counted the same way.
		const PackedStringArray errors = compile_custom_errors({ "COLOR.a = 0.5;\r\nnope = 1.0;\r\n" });
		VFX_REQUIRE(errors.size() == 1);
		CHECK(errors[0].ends_with(" (line 2 of the block)."));
	}

	SUBCASE("A valid custom block next to a broken generated block is not blamed") {
		Ref<TestBlock> broken = make_block();
		broken->raw_code = "this is not glsl;";
		const PackedStringArray errors = compile_custom_errors({ "COLOR.a = 0.5;" }, broken);
		VFX_REQUIRE(errors.size() == 1);
		CHECK(errors[0].begins_with("Generated shader is invalid: "));
	}

	SUBCASE("Without custom code the generic message stays") {
		Ref<TestBlock> broken = make_block();
		broken->raw_code = "this is not glsl;";
		const PackedStringArray errors = compile_custom_errors({}, broken);
		VFX_REQUIRE(errors.size() == 1);
		CHECK(errors[0].begins_with("Generated shader is invalid: "));
		CHECK(errors[0].contains("(line "));
	}

	SUBCASE("Both an Initialize and an Update block can be the culprit") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> emitter = make_emitter();
		system->add_emitter(emitter);
		Ref<VFXBlockCustomCode> init_code;
		init_code.instantiate();
		init_code->set_code("float x = 1.0;\nCOLOR.a = x; }");
		emitter->add_block(VFXBlock::STAGE_INIT, init_code);
		Ref<VFXBlockCustomCode> update_code;
		update_code.instantiate();
		update_code->set_code("COLOR.r = 0.25;");
		emitter->add_block(VFXBlock::STAGE_UPDATE, update_code);
		const PackedStringArray errors = VFXCompiler::compile(system, 0).errors;
		VFX_REQUIRE(errors.size() == 1);
		CHECK(errors[0].begins_with("Custom Code: "));
		CHECK(errors[0].ends_with(" (line 2 of the block)."));
	}
}

TEST_CASE("[SceneTree][VFX] Attractor nodes push every particle") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> bare = make_emitter();
	Ref<VFXEmitter> with_blocks = make_emitter(VFXEmitter::SPAWN_BURST);
	system->add_emitter(bare);
	system->add_emitter(with_blocks);
	Ref<VFXBlockForce> force;
	force.instantiate();
	with_blocks->add_block(VFXBlock::STAGE_UPDATE, force);
	Ref<VFXBlockCustomCode> custom;
	custom.instantiate();
	custom->set_code("COLOR.a = 0.5;");
	with_blocks->add_block(VFXBlock::STAGE_UPDATE, custom);

	const String statement = "VELOCITY += ATTRACTOR_FORCE * DELTA;";
	for (int i = 0; i < 2; i++) {
		const VFXCompileResult result = VFXCompiler::compile(system, i);
		CAPTURE(i);
		CHECK(result.errors.is_empty());
		CHECK(is_valid_shader(result.code));
		CHECK(result.code.count(statement) == 1);
		const int process = result.code.find("void process()");
		const int attractor = result.code.find(statement);
		VFX_REQUIRE(process != -1);
		// In process(), not in start(), before the ageing and before every update block's code.
		CHECK(attractor > process);
		CHECK(attractor < result.code.find("CUSTOM.y += DELTA"));
		if (i == 1) {
			CHECK(attractor < result.code.find("// Force"));
			CHECK(attractor < result.code.find("// Custom Code"));
		}
	}
}

TEST_CASE("[SceneTree][VFX] Billboard output") {
	Ref<VFXOutputBillboard> output;
	output.instantiate();
	CHECK(output->get_h_frames() == 1);
	CHECK(output->get_v_frames() == 1);
	CHECK(output->get_flipbook_fps() == 0.0);
	CHECK_FALSE(output->is_flipbook_loop());
	CHECK(output->get_blend_mode() == BaseMaterial3D::BLEND_MODE_MIX);
	CHECK(output->is_unshaded());
	CHECK(output->get_soft_particle_distance() == 0.0);
	CHECK(output->get_emission_multiplier() == doctest::Approx(1.0));
	CHECK_FALSE(output->uses_trails());

	output->set_h_frames(4);
	output->set_v_frames(2);
	output->set_blend_mode(BaseMaterial3D::BLEND_MODE_ADD);

	Ref<BaseMaterial3D> material = output->get_draw_material();
	VFX_REQUIRE(material.is_valid());
	CHECK(material->get_class() == "StandardMaterial3D");
	CHECK(material->get_billboard_mode() == BaseMaterial3D::BILLBOARD_PARTICLES);
	CHECK(material->get_particles_anim_h_frames() == 4);
	CHECK(material->get_particles_anim_v_frames() == 2);
	CHECK(material->get_blend_mode() == BaseMaterial3D::BLEND_MODE_ADD);
	CHECK(material->get_feature(BaseMaterial3D::FEATURE_PARTICLES_ANIMATION));
	CHECK(material->get_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR));
	CHECK_FALSE(material->get_flag(BaseMaterial3D::FLAG_SRGB_VERTEX_COLOR));
	CHECK(material->get_flag(BaseMaterial3D::FLAG_BILLBOARD_KEEP_SCALE));
	CHECK(material->get_shading_mode() == BaseMaterial3D::SHADING_MODE_UNSHADED);
	CHECK_FALSE(material->is_proximity_fade_enabled());
	CHECK_FALSE(material->get_particles_anim_loop());
	CHECK(Object::cast_to<QuadMesh>(output->get_draw_mesh().ptr()) != nullptr);

	SUBCASE("Property edits update the cached mesh and material in place") {
		const Ref<Mesh> mesh = output->get_draw_mesh();
		SIGNAL_WATCH(output.ptr(), "changed");
		output->set_h_frames(8);
		SIGNAL_CHECK("changed", { {} });
		SIGNAL_UNWATCH(output.ptr(), "changed");
		CHECK(output->get_draw_material() == Ref<Material>(material));
		CHECK(output->get_draw_mesh() == mesh);
		CHECK(material->get_particles_anim_h_frames() == 8);
		output->set_flipbook_loop(true);
		CHECK(material->get_particles_anim_loop());
		output->set_soft_particle_distance(0.5);
		CHECK(material->is_proximity_fade_enabled());
		CHECK(material->get_proximity_fade_distance() == doctest::Approx(0.5));
		output->set_soft_particle_distance(0.0);
		CHECK_FALSE(material->is_proximity_fade_enabled());
	}

	SUBCASE("Unshaded multiplies the albedo, lit uses emission") {
		output->set_emission_multiplier(3.0);
		// The renderer converts the (source_color) albedo to linear: that must give the multiplier.
		CHECK(material->get_albedo().srgb_to_linear().r == doctest::Approx(3.0));
		CHECK(material->get_albedo().srgb_to_linear().b == doctest::Approx(3.0));
		output->set_emission_multiplier(0.5);
		CHECK(material->get_albedo().srgb_to_linear().r == doctest::Approx(0.5));
		output->set_emission_multiplier(3.0);
		CHECK_FALSE(material->get_feature(BaseMaterial3D::FEATURE_EMISSION));
		output->set_unshaded(false);
		CHECK(material->get_shading_mode() != BaseMaterial3D::SHADING_MODE_UNSHADED);
		CHECK(material->get_albedo().r == doctest::Approx(1.0));
		CHECK(material->get_feature(BaseMaterial3D::FEATURE_EMISSION));
		CHECK(material->get_emission_energy_multiplier() == doctest::Approx(3.0));
	}

	SUBCASE("The texture is the albedo texture") {
		Ref<PlaceholderTexture2D> texture;
		texture.instantiate();
		output->set_texture(texture);
		CHECK(material->get_texture(BaseMaterial3D::TEXTURE_ALBEDO) == Ref<Texture2D>(texture));
	}

	SUBCASE("The flipbook phase is the age or the elapsed time in frames") {
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> emitter = make_emitter();
		emitter->set_output(output);
		system->add_emitter(emitter);

		const VFXCompileResult stretched = VFXCompiler::compile(system, 0);
		CHECK(stretched.errors.is_empty());
		CHECK(is_valid_shader(stretched.code));
		// The phase stays below 1 on the death frame (age 1), which would be frame 0 of a loop.
		CHECK(stretched.code.contains("CUSTOM.z = min(CUSTOM.y, 0.99999);"));
		CHECK_FALSE(stretched.code.contains("12.0"));
		output->set_flipbook_loop(true);
		const VFXCompileResult stretched_loop = VFXCompiler::compile(system, 0);
		CHECK(is_valid_shader(stretched_loop.code));
		CHECK(stretched_loop.code.contains("CUSTOM.z = min(CUSTOM.y, 0.99999);"));
		output->set_flipbook_loop(false);

		output->set_flipbook_fps(12.0);
		const VFXCompileResult clamped = VFXCompiler::compile(system, 0);
		CHECK(clamped.errors.is_empty());
		CHECK(is_valid_shader(clamped.code));
		CHECK(clamped.code.contains("12.0"));
		CHECK(clamped.code.contains("CUSTOM.z = min(CUSTOM.y * CUSTOM.w * 12.0 / 8.0, 1.0);"));

		output->set_flipbook_loop(true);
		const VFXCompileResult looped = VFXCompiler::compile(system, 0);
		CHECK(is_valid_shader(looped.code));
		CHECK(looped.code.contains("CUSTOM.z = fract(CUSTOM.y * CUSTOM.w * 12.0 / 8.0);"));
	}
}

TEST_CASE("[SceneTree][VFX] Mesh and ribbon outputs") {
	SUBCASE("Mesh") {
		Ref<VFXOutputMesh> output;
		output.instantiate();
		CHECK(output->get_draw_mesh().is_null());
		CHECK(output->get_draw_material().is_null());
		CHECK_FALSE(output->uses_trails());

		Ref<BoxMesh> mesh;
		mesh.instantiate();
		Ref<StandardMaterial3D> material;
		material.instantiate();
		SIGNAL_WATCH(output.ptr(), "changed");
		output->set_mesh(mesh);
		SIGNAL_CHECK("changed", { {} });
		output->set_material(material);
		SIGNAL_CHECK("changed", { {} });
		SIGNAL_UNWATCH(output.ptr(), "changed");
		CHECK(output->get_draw_mesh() == Ref<Mesh>(mesh));
		CHECK(output->get_draw_material() == Ref<Material>(material));
		// The material is the user's: it is not changed.
		CHECK_FALSE(material->get_flag(BaseMaterial3D::FLAG_PARTICLE_TRAILS_MODE));

		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> emitter = make_emitter();
		emitter->set_output(output);
		system->add_emitter(emitter);
		const VFXCompileResult result = VFXCompiler::compile(system, 0);
		CHECK(result.errors.is_empty());
		CHECK(is_valid_shader(result.code));
		CHECK_FALSE(result.code.contains("// Output"));
	}

	SUBCASE("Ribbon") {
		Ref<VFXOutputRibbon> output;
		output.instantiate();
		CHECK(output->uses_trails());
		CHECK(output->get_trail_lifetime() == doctest::Approx(0.5));
		CHECK(output->get_sections() == 8);
		CHECK(output->get_width() == doctest::Approx(0.2));

		Ref<RibbonTrailMesh> mesh = output->get_draw_mesh();
		VFX_REQUIRE(mesh.is_valid());
		CHECK(mesh->get_sections() == 8);
		CHECK(mesh->get_size() == doctest::Approx(0.2));

		// Without a material of its own, the default one has trails enabled.
		Ref<BaseMaterial3D> default_material = output->get_draw_material();
		VFX_REQUIRE(default_material.is_valid());
		CHECK(default_material->get_flag(BaseMaterial3D::FLAG_PARTICLE_TRAILS_MODE));

		output->set_sections(16);
		output->set_width(0.5);
		output->set_trail_lifetime(1.5);
		CHECK(output->get_draw_mesh() == Ref<Mesh>(mesh));
		CHECK(mesh->get_sections() == 16);
		CHECK(mesh->get_size() == doctest::Approx(0.5));
		CHECK(output->get_trail_lifetime() == doctest::Approx(1.5));

		// A material of the user gets the trails flag.
		Ref<StandardMaterial3D> material;
		material.instantiate();
		CHECK_FALSE(material->get_flag(BaseMaterial3D::FLAG_PARTICLE_TRAILS_MODE));
		output->set_material(material);
		CHECK(material->get_flag(BaseMaterial3D::FLAG_PARTICLE_TRAILS_MODE));
		CHECK(output->get_draw_material() == Ref<Material>(material));
		output->set_material(Ref<Material>());
		CHECK(output->get_draw_material() == Ref<Material>(default_material));

		// The limits of RibbonTrailMesh and of a trail.
		output->set_sections(1);
		CHECK(output->get_sections() == 2);
		CHECK(mesh->get_sections() == 2);
		output->set_sections(1000);
		CHECK(output->get_sections() == 128);
		CHECK(mesh->get_sections() == 128);
		output->set_width(0.0);
		CHECK(output->get_width() == doctest::Approx(0.001));
		CHECK(mesh->get_size() == doctest::Approx(0.001));
		output->set_trail_lifetime(0.0);
		CHECK(output->get_trail_lifetime() == doctest::Approx(0.01));

		// `trail_lifetime` is a property (its getter is the base class's).
		CHECK(ClassDB::has_property("VFXOutputRibbon", "trail_lifetime"));
		output->set("trail_lifetime", 1.25);
		CHECK(output->get("trail_lifetime") == Variant(1.25));
		CHECK(output->get_trail_lifetime() == doctest::Approx(1.25));

		// A ribbon emitter compiles; the ribbon adds no code of its own.
		Ref<VFXSystem> system;
		system.instantiate();
		Ref<VFXEmitter> emitter = make_emitter();
		emitter->set_output(output);
		system->add_emitter(emitter);
		const VFXCompileResult result = VFXCompiler::compile(system, 0);
		CHECK(result.errors.is_empty());
		CHECK(is_valid_shader(result.code));
		CHECK_FALSE(result.code.contains("// Output"));
	}
}

// Counts the warnings and errors printed while it lives; they are counted even while printing is
// off. The text of the warnings is kept.
class WarningCounter {
	ErrorHandlerList handler;

	static void _handle(void *p_self, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		WarningCounter *self = static_cast<WarningCounter *>(p_self);
		if (p_type == ERR_HANDLER_WARNING) {
			self->count++;
			self->warnings.push_back(String::utf8(p_error) + " " + String::utf8(p_message));
		} else {
			self->error_count++;
		}
	}

public:
	int count = 0;
	int error_count = 0;
	LocalVector<String> warnings;

	WarningCounter() {
		handler.errfunc = _handle;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~WarningCounter() {
		remove_error_handler(&handler);
	}
};

// Not autoplayed: the tests start the timeline themselves.
static VFXInstance3D *add_instance(const Ref<VFXSystem> &p_system) {
	VFXInstance3D *instance = memnew(VFXInstance3D);
	instance->set_autoplay(false);
	SceneTree::get_singleton()->get_root()->add_child(instance);
	instance->set_system(p_system);
	return instance;
}

static Ref<ShaderMaterial> process_material(const VFXInstance3D *p_instance, int p_emitter) {
	const GPUParticles3D *node = p_instance->get_emitter_node(p_emitter);
	return node ? Ref<ShaderMaterial>(node->get_process_material()) : Ref<ShaderMaterial>();
}

static int internal_child_count(const Node *p_node) {
	return p_node->get_child_count(true) - p_node->get_child_count(false);
}

static Node *sub_emitter_node(const GPUParticles3D *p_node) {
	const NodePath path = p_node->get_sub_emitter();
	return path.is_empty() ? nullptr : p_node->get_node_or_null(path);
}

static bool find_property(const Object *p_object, const String &p_name, PropertyInfo &r_info) {
	List<PropertyInfo> list;
	p_object->get_property_list(&list);
	for (const PropertyInfo &info : list) {
		if (info.name == p_name) {
			r_info = info;
			return true;
		}
	}
	return false;
}

static int changed_connection_count(const Ref<VFXSystem> &p_system) {
	List<Object::Connection> connections;
	p_system->get_signal_connection_list(CoreStringName(changed), &connections);
	return connections.size();
}

// An emitter with an update block whose amount is bound to the "lift" parameter.
static Ref<VFXEmitter> make_lift_emitter() {
	Ref<VFXEmitter> emitter = make_emitter();
	Ref<TestBlock> block = make_block();
	block->write_velocity = true;
	block->bind_property("amount", "lift");
	emitter->add_block(VFXBlock::STAGE_UPDATE, block);
	return emitter;
}

// The errors of a compile in which every given property of the block is bound to a parameter of
// the wrong type.
static PackedStringArray wrong_binding_errors(const Ref<VFXBlock> &p_block, VFXBlock::Stage p_stage, const Vector<String> &p_properties) {
	Ref<VFXSystem> system;
	system.instantiate();
	system->add_parameter("tint", VFXSystem::PARAM_COLOR, Color(1, 1, 1));
	Ref<VFXEmitter> emitter = make_emitter();
	system->add_emitter(emitter);
	for (const String &property : p_properties) {
		p_block->bind_property(property, "tint");
	}
	emitter->add_block(p_stage, p_block);
	return VFXCompiler::compile(system, 0).errors;
}

TEST_CASE("[SceneTree][VFX] Properties read in one line report their errors in list order") {
	const struct {
		Ref<VFXBlock> block;
		VFXBlock::Stage stage;
		Vector<String> properties;
	} cases[] = {
		{ memnew(VFXBlockVelocity), VFXBlock::STAGE_INIT, { "speed_min", "speed_max" } },
		{ memnew(VFXBlockLifetime), VFXBlock::STAGE_INIT, { "min", "max" } },
		{ memnew(VFXBlockSize), VFXBlock::STAGE_INIT, { "min", "max" } },
		{ memnew(VFXBlockRotation), VFXBlock::STAGE_INIT, { "angle_min_degrees", "angle_max_degrees", "angular_velocity_min_degrees", "angular_velocity_max_degrees" } },
		{ memnew(VFXBlockTurbulence), VFXBlock::STAGE_UPDATE, { "frequency", "scroll_speed" } },
	};
	for (const auto &entry : cases) {
		CAPTURE(entry.block->get_block_name());
		const PackedStringArray errors = wrong_binding_errors(entry.block, entry.stage, entry.properties);
		VFX_REQUIRE(errors.size() == entry.properties.size());
		for (int i = 0; i < errors.size(); i++) {
			CHECK(errors[i].ends_with("has the wrong type for " + entry.properties[i] + "."));
		}
	}
}

TEST_CASE("[SceneTree][VFX] Gradients keep colours above 1") {
	Ref<VFXBlockColor> color;
	color.instantiate();
	CHECK(color->get_gradient_texture()->is_using_hdr());
	Ref<VFXBlockColorOverLife> over_life;
	over_life.instantiate();
	CHECK(over_life->get_gradient_texture()->is_using_hdr());

	// A colour below 0 (allowed in a gradient that keeps HDR values) does not reach pow().
	Ref<Gradient> gradient = make_gradient();
	gradient->set_color(0, Color(4.0, -1.0, 0.5));
	color->set_gradient(gradient);
	const VFXCompileResult result = compile_with_block(color);
	CHECK(result.errors.is_empty());
	CHECK(is_valid_shader(result.code));
	CHECK(result.code.contains(".rgb * (1.0 / 12.92), pow((max(vfx_sample_"));

	// The texture an instance makes for a gradient parameter keeps them too.
	Ref<VFXSystem> system;
	system.instantiate();
	system->add_parameter("fade", VFXSystem::PARAM_GRADIENT, gradient);
	Ref<VFXEmitter> emitter = make_emitter();
	Ref<VFXBlockColorOverLife> bound;
	bound.instantiate();
	bound->bind_property("gradient", "fade");
	emitter->add_block(VFXBlock::STAGE_UPDATE, bound);
	system->add_emitter(emitter);
	VFXInstance3D *instance = add_instance(system);
	VFX_REQUIRE(process_material(instance, 0).is_valid());
	const Ref<GradientTexture1D> texture = process_material(instance, 0)->get_shader_parameter("p_fade");
	VFX_REQUIRE(texture.is_valid());
	CHECK(texture->is_using_hdr());
	CHECK(texture->get_gradient() == gradient);
	memdelete(instance);
}

static bool is_shown(const Object *p_object, const String &p_property) {
	PropertyInfo info;
	return find_property(p_object, p_property, info) && (info.usage & PROPERTY_USAGE_EDITOR);
}

static bool is_stored(const Object *p_object, const String &p_property) {
	PropertyInfo info;
	return find_property(p_object, p_property, info) && (info.usage & PROPERTY_USAGE_STORAGE);
}

TEST_CASE("[VFX] The Inspector hides the properties a shape or mode does not use") {
	Ref<VFXBlockPositionShape> shape;
	shape.instantiate();
	SIGNAL_WATCH(shape.ptr(), "property_list_changed");
	// Point: nothing but the shape.
	CHECK(is_shown(shape.ptr(), "shape"));
	for (const char *property : { "radius", "inner_radius", "extents", "height", "angle_degrees", "surface_only" }) {
		CAPTURE(property);
		CHECK_FALSE(is_shown(shape.ptr(), property));
		// Hidden, still saved.
		CHECK(is_stored(shape.ptr(), property));
	}
	shape->set_shape(VFXBlockPositionShape::SHAPE_SPHERE);
	SIGNAL_CHECK("property_list_changed", { {} });
	CHECK(is_shown(shape.ptr(), "radius"));
	CHECK(is_shown(shape.ptr(), "inner_radius"));
	CHECK(is_shown(shape.ptr(), "surface_only"));
	CHECK_FALSE(is_shown(shape.ptr(), "extents"));
	CHECK_FALSE(is_shown(shape.ptr(), "height"));
	shape->set_surface_only(true);
	SIGNAL_CHECK("property_list_changed", { {} });
	CHECK_FALSE(is_shown(shape.ptr(), "inner_radius"));
	shape->set_shape(VFXBlockPositionShape::SHAPE_BOX);
	CHECK(is_shown(shape.ptr(), "extents"));
	CHECK_FALSE(is_shown(shape.ptr(), "radius"));
	shape->set_shape(VFXBlockPositionShape::SHAPE_CONE);
	CHECK(is_shown(shape.ptr(), "radius"));
	CHECK(is_shown(shape.ptr(), "height"));
	CHECK(is_shown(shape.ptr(), "angle_degrees"));
	CHECK_FALSE(is_shown(shape.ptr(), "inner_radius"));
	shape->set_surface_only(false);
	CHECK_FALSE(is_shown(shape.ptr(), "inner_radius"));
	// A bound property stays in view, so its binding can be seen and removed.
	shape->bind_property("inner_radius", "hole");
	CHECK(is_shown(shape.ptr(), "inner_radius"));
	// A value edit does not rebuild the Inspector (it would interrupt a slider drag).
	SIGNAL_DISCARD("property_list_changed");
	shape->set_radius(3.0);
	SIGNAL_CHECK_FALSE("property_list_changed");
	SIGNAL_UNWATCH(shape.ptr(), "property_list_changed");

	Ref<VFXBlockVelocity> velocity;
	velocity.instantiate();
	CHECK(is_shown(velocity.ptr(), "direction"));
	CHECK_FALSE(is_shown(velocity.ptr(), "spread_degrees"));
	velocity->set_mode(VFXBlockVelocity::MODE_CONE);
	CHECK(is_shown(velocity.ptr(), "direction"));
	CHECK(is_shown(velocity.ptr(), "spread_degrees"));
	velocity->set_mode(VFXBlockVelocity::MODE_RADIAL);
	CHECK_FALSE(is_shown(velocity.ptr(), "direction"));
	CHECK_FALSE(is_shown(velocity.ptr(), "spread_degrees"));
	CHECK(is_shown(velocity.ptr(), "speed_min"));
	CHECK(is_shown(velocity.ptr(), "speed_max"));

	Ref<VFXBlockCollide> collide;
	collide.instantiate();
	CHECK(is_shown(collide.ptr(), "bounce"));
	CHECK(is_shown(collide.ptr(), "friction"));
	collide->set_response(VFXBlockCollide::RESPONSE_SLIDE);
	CHECK_FALSE(is_shown(collide.ptr(), "bounce"));
	CHECK(is_shown(collide.ptr(), "friction"));
	collide->set_response(VFXBlockCollide::RESPONSE_KILL);
	CHECK_FALSE(is_shown(collide.ptr(), "bounce"));
	CHECK_FALSE(is_shown(collide.ptr(), "friction"));
	CHECK(is_stored(collide.ptr(), "friction"));

	Ref<VFXBlockColor> color;
	color.instantiate();
	CHECK(is_shown(color.ptr(), "color"));
	color->set_gradient(make_gradient());
	CHECK_FALSE(is_shown(color.ptr(), "color"));
	CHECK(is_shown(color.ptr(), "gradient"));
	color->set_gradient(Ref<Gradient>());
	CHECK(is_shown(color.ptr(), "color"));

	Ref<VFXOutputBillboard> billboard;
	billboard.instantiate();
	CHECK_FALSE(is_shown(billboard.ptr(), "flipbook_fps"));
	CHECK_FALSE(is_shown(billboard.ptr(), "flipbook_loop"));
	CHECK(is_stored(billboard.ptr(), "flipbook_fps"));
	SIGNAL_WATCH(billboard.ptr(), "property_list_changed");
	billboard->set_h_frames(4);
	SIGNAL_CHECK("property_list_changed", { {} });
	CHECK(is_shown(billboard.ptr(), "flipbook_fps"));
	CHECK(is_shown(billboard.ptr(), "flipbook_loop"));
	// More frames: the list does not change.
	billboard->set_v_frames(2);
	SIGNAL_CHECK_FALSE("property_list_changed");
	SIGNAL_UNWATCH(billboard.ptr(), "property_list_changed");
}

// The parameter type a property can be bound to, or -1 if it cannot be (a choice the code is
// generated from, such as an enum or a flag, is not read through a parameter).
static int bindable_type(const PropertyInfo &p_info) {
	if (p_info.hint == PROPERTY_HINT_ENUM) {
		return -1;
	}
	switch (p_info.type) {
		case Variant::FLOAT:
			return VFXSystem::PARAM_FLOAT;
		case Variant::INT:
			return VFXSystem::PARAM_INT;
		case Variant::VECTOR2:
			return VFXSystem::PARAM_VECTOR2;
		case Variant::VECTOR3:
			return VFXSystem::PARAM_VECTOR3;
		case Variant::COLOR:
			return VFXSystem::PARAM_COLOR;
		case Variant::OBJECT:
			if (p_info.hint_string == "Gradient") {
				return VFXSystem::PARAM_GRADIENT;
			}
			if (p_info.hint_string == "Curve") {
				return VFXSystem::PARAM_CURVE;
			}
			if (p_info.hint_string == "Texture2D") {
				return VFXSystem::PARAM_TEXTURE;
			}
			return -1;
		default:
			return -1;
	}
}

TEST_CASE("[SceneTree][VFX] Every property a block reads in a mode can be bound, and the Inspector shows exactly those") {
	const struct {
		const char *name;
		VFXBlock::Stage stage;
		// The enum property the block's code depends on, if any.
		const char *mode;
		const char *mode_enum;
	} blocks[] = {
		{ "VFXBlockPositionShape", VFXBlock::STAGE_INIT, "shape", "Shape" },
		{ "VFXBlockVelocity", VFXBlock::STAGE_INIT, "mode", "Mode" },
		{ "VFXBlockLifetime", VFXBlock::STAGE_INIT, nullptr, nullptr },
		{ "VFXBlockSize", VFXBlock::STAGE_INIT, nullptr, nullptr },
		{ "VFXBlockColor", VFXBlock::STAGE_INIT, nullptr, nullptr },
		{ "VFXBlockRotation", VFXBlock::STAGE_INIT, nullptr, nullptr },
		{ "VFXBlockForce", VFXBlock::STAGE_UPDATE, nullptr, nullptr },
		{ "VFXBlockDrag", VFXBlock::STAGE_UPDATE, nullptr, nullptr },
		{ "VFXBlockTurbulence", VFXBlock::STAGE_UPDATE, nullptr, nullptr },
		{ "VFXBlockAttract", VFXBlock::STAGE_UPDATE, nullptr, nullptr },
		{ "VFXBlockColorOverLife", VFXBlock::STAGE_UPDATE, nullptr, nullptr },
		{ "VFXBlockSizeOverLife", VFXBlock::STAGE_UPDATE, nullptr, nullptr },
		{ "VFXBlockCollide", VFXBlock::STAGE_UPDATE, "response", "Response" },
		{ "VFXBlockSetAttribute", VFXBlock::STAGE_UPDATE, "type", "Type" },
	};
	int bound_count = 0;
	for (const auto &entry : blocks) {
		const LocalVector<int> modes = entry.mode ? enum_values(entry.name, entry.mode_enum) : LocalVector<int>({ 0 });
		for (const int mode : modes) {
			for (const bool surface_only : { false, true }) {
				auto make = [&]() {
					Ref<VFXBlock> block = Object::cast_to<VFXBlock>(ClassDB::instantiate(entry.name));
					if (entry.mode) {
						block->set(entry.mode, mode);
					}
					block->set("surface_only", surface_only);
					block->set("attribute_name", "heat");
					return block;
				};
				const Ref<VFXBlock> shown_block = make();
				VFX_REQUIRE(shown_block.is_valid());
				List<PropertyInfo> properties;
				shown_block->get_property_list(&properties);
				for (const PropertyInfo &property : properties) {
					const int type = bindable_type(property);
					if (type == -1 || !(property.usage & PROPERTY_USAGE_STORAGE)) {
						continue;
					}
					CAPTURE(entry.name);
					CAPTURE(mode);
					CAPTURE(surface_only);
					CAPTURE(property.name);
					const bool shown = (property.usage & PROPERTY_USAGE_EDITOR) != 0;
					Ref<VFXSystem> system;
					system.instantiate();
					system->add_parameter(property.name, VFXSystem::ParameterType(type), VFXSystem::get_type_default(VFXSystem::ParameterType(type)));
					Ref<VFXEmitter> emitter = make_emitter();
					system->add_emitter(emitter);
					const Ref<VFXBlock> block = make();
					block->bind_property(property.name, property.name);
					emitter->add_block(entry.stage, block);
					const VFXCompileResult result = VFXCompiler::compile(system, 0);
					CHECK(result.errors.is_empty());
					CHECK(is_valid_shader(result.code));
					// Shown in the Inspector exactly when the generated code reads it.
					CHECK(result.code.contains("p_" + String(property.name)) == shown);
					bound_count++;
				}
			}
		}
	}
	// Every block above has at least one bindable property.
	CHECK(bound_count > 100);
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[VFX] Binding a property can change what the Inspector shows") {
	Ref<VFXBlockColor> color;
	color.instantiate();
	SIGNAL_WATCH(color.ptr(), "property_list_changed");
	CHECK(is_shown(color.ptr(), "color"));
	// A bound gradient replaces the colour.
	color->bind_property("gradient", "fade");
	SIGNAL_CHECK("property_list_changed", { {} });
	CHECK_FALSE(is_shown(color.ptr(), "color"));
	color->bind_property("gradient", "fade");
	SIGNAL_CHECK_FALSE("property_list_changed");
	color->unbind_property("gradient");
	SIGNAL_CHECK("property_list_changed", { {} });
	CHECK(is_shown(color.ptr(), "color"));
	color->unbind_property("gradient");
	SIGNAL_CHECK_FALSE("property_list_changed");

	// The saved form too, when the bound properties change.
	Dictionary bindings;
	bindings["gradient"] = "fade";
	color->set_bindings(bindings);
	SIGNAL_CHECK("property_list_changed", { {} });
	CHECK_FALSE(is_shown(color.ptr(), "color"));
	color->set_bindings(bindings);
	SIGNAL_CHECK_FALSE("property_list_changed");
	color->set_bindings(Dictionary());
	SIGNAL_CHECK("property_list_changed", { {} });
	CHECK(is_shown(color.ptr(), "color"));
	SIGNAL_UNWATCH(color.ptr(), "property_list_changed");
}

TEST_CASE("[SceneTree][VFX] Radial velocity follows the emission transform like the other modes") {
	Ref<VFXBlockVelocity> block;
	block.instantiate();
	block->set_mode(VFXBlockVelocity::MODE_RADIAL);
	const VFXCompileResult result = compile_with_block(block);
	CHECK(result.errors.is_empty());
	CHECK(is_valid_shader(result.code));
	// The offset is carried back into emitter space (a basis of scale 0 has no inverse and leaves
	// none), and the direction out again, so the node's scale scales the speed as for Direction.
	CHECK(result.code.contains("mat3(EMISSION_TRANSFORM)"));
	CHECK(result.code.contains("determinant("));
	CHECK(result.code.contains("inverse("));
	CHECK(result.code.contains("VELOCITY = (EMISSION_TRANSFORM * vec4("));
	CHECK_FALSE(result.code.contains("VELOCITY = vfx_dir_"));
}

TEST_CASE("[VFX] An empty entry of a block or emitter list is dropped without an error") {
	Ref<VFXEmitter> emitter;
	emitter.instantiate();
	TypedArray<VFXBlock> init_blocks;
	init_blocks.push_back(make_block());
	// What the Inspector's "Add Element" of an array of resources gives.
	init_blocks.push_back(Variant());
	TypedArray<VFXBlock> update_blocks;
	update_blocks.push_back(Variant());
	update_blocks.push_back(make_block());
	WarningCounter counter;
	emitter->set_init_blocks(init_blocks);
	emitter->set_update_blocks(update_blocks);
	CHECK(counter.error_count == 0);
	CHECK(emitter->get_init_blocks().size() == 1);
	CHECK(emitter->get_update_blocks().size() == 1);

	Ref<VFXSystem> system;
	system.instantiate();
	TypedArray<VFXEmitter> emitters;
	emitters.push_back(emitter);
	emitters.push_back(Variant());
	system->set("emitters", emitters);
	CHECK(counter.error_count == 0);
	CHECK(system->get_emitter_count() == 1);
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[VFX] Renaming a parameter rewrites every binding of it, in place") {
	Ref<TestBlock> block = make_block();
	block->bind_property("one", "speed");
	block->bind_property("two", "other");
	block->bind_property("three", "speed");
	SIGNAL_WATCH(block.ptr(), "changed");
	CHECK(block->rename_bound_parameter("speed", "velocity"));
	SIGNAL_CHECK("changed", { {} });
	SIGNAL_UNWATCH(block.ptr(), "changed");
	const Dictionary bindings = block->get_bindings();
	VFX_REQUIRE(bindings.size() == 3);
	CHECK(StringName(bindings.get_key_at_index(0)) == StringName("one"));
	CHECK(StringName(bindings.get_key_at_index(1)) == StringName("two"));
	CHECK(StringName(bindings.get_key_at_index(2)) == StringName("three"));
	CHECK(block->get_binding("one") == StringName("velocity"));
	CHECK(block->get_binding("two") == StringName("other"));
	CHECK(block->get_binding("three") == StringName("velocity"));
	CHECK_FALSE(block->rename_bound_parameter("speed", "velocity"));
}

TEST_CASE("[SceneTree][VFX] Instance builds one particle node per emitter") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> a = make_emitter(VFXEmitter::SPAWN_RATE, 2.0);
	a->set_rate(10.0);
	a->set_capacity(100);
	a->set_local_coords(true);
	Ref<VFXOutputBillboard> billboard;
	billboard.instantiate();
	a->set_output(billboard);
	Ref<VFXEmitter> b = make_emitter(VFXEmitter::SPAWN_EVENT);
	system->add_emitter(a);
	system->add_emitter(b);
	a->set_event_target(1);

	VFXInstance3D *instance = add_instance(system);
	CHECK(internal_child_count(instance) == 2);
	GPUParticles3D *node_a = instance->get_emitter_node(0);
	GPUParticles3D *node_b = instance->get_emitter_node(1);
	VFX_REQUIRE(node_a != nullptr);
	VFX_REQUIRE(node_b != nullptr);
	CHECK(node_a->get_parent() == instance);
	CHECK(node_a->get_owner() == nullptr);
	CHECK(node_a->get_amount() == 100);
	CHECK(node_a->get_lifetime() == doctest::Approx(2.0));
	CHECK(node_a->get_use_local_coordinates());
	CHECK_FALSE(node_b->get_use_local_coordinates());
	CHECK(node_a->get_amount_ratio() == doctest::Approx(0.2));
	CHECK(node_b->get_amount_ratio() == doctest::Approx(1.0));
	CHECK(node_a->get_visibility_aabb() == AABB(Vector3(-4, -4, -4), Vector3(8, 8, 8)));
	CHECK(node_a->get_explosiveness_ratio() == 0);
	CHECK_FALSE(node_a->get_one_shot());
	CHECK_FALSE(node_a->is_emitting());
	CHECK_FALSE(node_b->is_emitting());
	CHECK(sub_emitter_node(node_a) == node_b);
	CHECK(node_b->get_sub_emitter().is_empty());

	// Each node draws with its emitter's output and processes with its emitter's shared shader.
	VFX_REQUIRE(node_a->get_draw_passes() == 1);
	CHECK(node_a->get_draw_pass_mesh(0) == billboard->get_draw_mesh());
	CHECK(node_a->get_material_override() == billboard->get_draw_material());
	CHECK_FALSE(node_a->is_trail_enabled());
	Ref<ShaderMaterial> material_a = node_a->get_process_material();
	VFX_REQUIRE(material_a.is_valid());
	VFX_REQUIRE(system->get_emitter_shader(0).is_valid());
	CHECK(material_a->get_shader() == system->get_emitter_shader(0));
	VFX_REQUIRE(process_material(instance, 1).is_valid());
	CHECK(process_material(instance, 1)->get_shader() == system->get_emitter_shader(1));

	// Property edits update the nodes in place.
	a->set_rate(20.0);
	CHECK(instance->get_emitter_node(0) == node_a);
	CHECK(instance->get_emitter_node(1) == node_b);
	CHECK(node_a->get_process_material() == Ref<Material>(material_a));
	CHECK(node_a->get_amount_ratio() == doctest::Approx(0.4));
	a->set_capacity(50);
	CHECK(node_a->get_amount() == 50);
	CHECK(node_a->get_amount_ratio() == doctest::Approx(0.8));
	a->set_capacity(100);

	Ref<VFXOutputRibbon> ribbon;
	ribbon.instantiate();
	ribbon->set_trail_lifetime(1.5);
	a->set_output(ribbon);
	CHECK(instance->get_emitter_node(0) == node_a);
	CHECK(node_a->get_draw_pass_mesh(0) == ribbon->get_draw_mesh());
	CHECK(node_a->get_material_override() == ribbon->get_draw_material());
	CHECK(node_a->is_trail_enabled());
	CHECK(node_a->get_trail_lifetime() == doctest::Approx(1.5));

	// The instance's own properties reach every node.
	const AABB box(Vector3(-1, -1, -1), Vector3(2, 2, 2));
	instance->set_visibility_aabb(box);
	CHECK(node_a->get_visibility_aabb() == box);
	CHECK(node_b->get_visibility_aabb() == box);
	instance->set_speed_scale(2.0);
	CHECK(node_b->get_speed_scale() == doctest::Approx(2.0));
	instance->set_seed(7);
	CHECK(node_a->get_use_fixed_seed());
	CHECK(node_b->get_use_fixed_seed());
	CHECK(node_a->get_seed() != node_b->get_seed());
	instance->set_seed(0);
	CHECK_FALSE(node_a->get_use_fixed_seed());

	// A rate of zero stops emission without touching the buffer size.
	a->set_rate(0.0);
	CHECK(node_a->get_amount_ratio() == 0);
	CHECK(node_a->get_amount() == 100);

	// A rate that needs more than the capacity is clamped, with one warning while it lasts.
	WarningCounter warnings;
	ERR_PRINT_OFF;
	a->set_rate(1000.0);
	a->set_rate(2000.0);
	ERR_PRINT_ON;
	CHECK(node_a->get_amount_ratio() == doctest::Approx(1.0));
	CHECK(node_a->get_amount() == 100);
	CHECK(warnings.count == 1);
	a->set_rate(10.0);
	CHECK(node_a->get_amount_ratio() == doctest::Approx(0.2));
	ERR_PRINT_OFF;
	a->set_rate(1000.0);
	ERR_PRINT_ON;
	CHECK(warnings.count == 2);

	memdelete(instance);
}

TEST_CASE("[SceneTree][VFX] Parameters are per instance") {
	Ref<VFXSystem> system;
	system.instantiate();
	system->add_parameter("lift", VFXSystem::PARAM_FLOAT, 1.0);
	Ref<VFXEmitter> emitter = make_lift_emitter();
	system->add_emitter(emitter);

	VFXInstance3D *a = add_instance(system);
	VFXInstance3D *b = add_instance(system);
	Ref<ShaderMaterial> material_a = process_material(a, 0);
	Ref<ShaderMaterial> material_b = process_material(b, 0);
	VFX_REQUIRE(material_a.is_valid());
	VFX_REQUIRE(material_b.is_valid());
	CHECK(material_a != material_b);
	VFX_REQUIRE(material_a->get_shader().is_valid());
	CHECK(material_a->get_shader() == material_b->get_shader());
	CHECK(material_a->get_shader()->get_code().contains("uniform float p_lift;"));
	// The uniform has no default in the shader: every instance writes it.
	CHECK(material_a->get_shader_parameter("p_lift") == Variant(1.0));
	CHECK(material_b->get_shader_parameter("p_lift") == Variant(1.0));

	a->set_parameter("lift", 5.0);
	CHECK(material_a->get_shader_parameter("p_lift") == Variant(5.0));
	CHECK(material_b->get_shader_parameter("p_lift") == Variant(1.0));
	CHECK(a->get_parameter("lift") == Variant(5.0));
	CHECK(b->get_parameter("lift") == Variant(1.0));
	CHECK(a->get("parameters/lift") == Variant(5.0));
	CHECK(b->get("parameters/lift") == Variant(1.0));

	// A new default reaches the instances that do not override the parameter, at once.
	system->set_parameter_default("lift", 3.0);
	CHECK(material_b->get_shader_parameter("p_lift") == Variant(3.0));
	CHECK(b->get_parameter("lift") == Variant(3.0));
	CHECK(material_a->get_shader_parameter("p_lift") == Variant(5.0));
	system->set_parameter_default("lift", 1.0);
	CHECK(material_b->get_shader_parameter("p_lift") == Variant(1.0));

	// In the Inspector every parameter is listed; only overrides are stored, and they revert to
	// the system default.
	PropertyInfo info;
	VFX_REQUIRE(find_property(a, "parameters/lift", info));
	CHECK(info.type == Variant::FLOAT);
	CHECK((info.usage & PROPERTY_USAGE_EDITOR));
	CHECK((info.usage & PROPERTY_USAGE_STORAGE));
	VFX_REQUIRE(find_property(b, "parameters/lift", info));
	CHECK((info.usage & PROPERTY_USAGE_EDITOR));
	CHECK_FALSE((info.usage & PROPERTY_USAGE_STORAGE));
	CHECK(a->property_can_revert("parameters/lift"));
	CHECK(a->property_get_revert("parameters/lift") == Variant(1.0));
	CHECK_FALSE(b->property_can_revert("parameters/lift"));

	a->clear_parameter("lift");
	CHECK(a->get_parameter("lift") == Variant(1.0));
	CHECK(a->get("parameters/lift") == Variant(1.0));
	CHECK(material_a->get_shader_parameter("p_lift") == Variant(1.0));
	CHECK_FALSE(a->property_can_revert("parameters/lift"));

	// Set as the Inspector and the scene loader do; an int is converted to the parameter's type.
	bool valid = false;
	a->set("parameters/lift", 3, &valid);
	CHECK(valid);
	CHECK(a->get_parameter("lift").get_type() == Variant::FLOAT);
	CHECK(a->get_parameter("lift") == Variant(3.0));
	CHECK(material_a->get_shader_parameter("p_lift") == Variant(3.0));
	// The system default is not an override.
	a->set("parameters/lift", 1.0);
	CHECK_FALSE(a->property_can_revert("parameters/lift"));
	CHECK(material_a->get_shader_parameter("p_lift") == Variant(1.0));

	// Unknown names and values of the wrong type are refused.
	ERR_PRINT_OFF;
	a->set_parameter("nope", 1.0);
	a->set_parameter("lift", Color(1, 0, 0));
	ERR_PRINT_ON;
	CHECK(a->get_parameter("nope") == Variant());
	CHECK(a->get_parameter("lift") == Variant(1.0));
	CHECK_FALSE(find_property(a, "parameters/nope", info));

	// Curves and gradients reach the shader as textures, one per instance.
	Ref<Curve> curve = make_curve();
	Ref<Gradient> gradient = make_gradient();
	system->add_parameter("shape", VFXSystem::PARAM_CURVE, curve);
	system->add_parameter("tint", VFXSystem::PARAM_GRADIENT, gradient);
	Ref<VFXBlockSizeOverLife> size;
	size.instantiate();
	size->bind_property("curve", "shape");
	emitter->add_block(VFXBlock::STAGE_UPDATE, size);
	Ref<VFXBlockColorOverLife> color;
	color.instantiate();
	color->bind_property("gradient", "tint");
	emitter->add_block(VFXBlock::STAGE_UPDATE, color);
	system->recompile_now();
	VFX_REQUIRE(system->get_emitter_errors(0).is_empty());
	VFX_REQUIRE(material_a->get_shader().is_valid());
	CHECK(material_a->get_shader()->get_code().contains("p_shape"));

	Ref<CurveTexture> curve_a = material_a->get_shader_parameter("p_shape");
	Ref<CurveTexture> curve_b = material_b->get_shader_parameter("p_shape");
	VFX_REQUIRE(curve_a.is_valid());
	VFX_REQUIRE(curve_b.is_valid());
	CHECK(curve_a != curve_b);
	CHECK(curve_a->get_curve() == curve);
	CHECK(curve_b->get_curve() == curve);
	// An edit of the bound curve reaches the textures, with nothing recompiled.
	SIGNAL_WATCH(curve_b.ptr(), "changed");
	SIGNAL_WATCH(system.ptr(), "shaders_changed");
	curve->add_point(Vector2(0.5, 0.25));
	SIGNAL_CHECK("changed", { {} });
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK_FALSE("shaders_changed");
	SIGNAL_UNWATCH(system.ptr(), "shaders_changed");
	SIGNAL_UNWATCH(curve_b.ptr(), "changed");
	CHECK(curve_b->get_curve() == curve);
	Ref<GradientTexture1D> gradient_a = material_a->get_shader_parameter("p_tint");
	VFX_REQUIRE(gradient_a.is_valid());
	CHECK(gradient_a->get_gradient() == gradient);

	Ref<Curve> other_curve = make_curve();
	a->set_parameter("shape", other_curve);
	CHECK(material_a->get_shader_parameter("p_shape") == Variant(curve_a));
	CHECK(curve_a->get_curve() == other_curve);
	CHECK(curve_b->get_curve() == curve);
	CHECK(a->get_parameter("shape") == Variant(other_curve));

	VFX_REQUIRE(find_property(a, "parameters/shape", info));
	CHECK(info.type == Variant::OBJECT);
	CHECK(info.hint == PROPERTY_HINT_RESOURCE_TYPE);
	CHECK(info.hint_string == "Curve");
	VFX_REQUIRE(find_property(a, "parameters/tint", info));
	CHECK(info.hint_string == "Gradient");

	memdelete(a);
	memdelete(b);
}

TEST_CASE("[SceneTree][VFX] An instance given its system before it enters the tree, and a duplicate of one") {
	Ref<VFXSystem> system;
	system.instantiate();
	system->set_duration(1.0);
	system->add_parameter("lift", VFXSystem::PARAM_FLOAT, 1.0);
	system->add_emitter(make_lift_emitter());

	// The nodes are built at once, outside the tree, and work once it enters.
	VFXInstance3D *instance = memnew(VFXInstance3D);
	instance->set_autoplay(false);
	instance->set_system(system);
	instance->set_parameter("lift", 5.0);
	CHECK(internal_child_count(instance) == 1);
	SceneTree::get_singleton()->get_root()->add_child(instance);
	Ref<ShaderMaterial> material = process_material(instance, 0);
	VFX_REQUIRE(material.is_valid());
	VFX_REQUIRE(material->get_shader().is_valid());
	CHECK(material->get_shader() == system->get_emitter_shader(0));
	CHECK(material->get_shader_parameter("p_lift") == Variant(5.0));
	instance->play();
	CHECK(instance->is_processing_internal());
	VFX_REQUIRE(instance->get_emitter_node(0) != nullptr);
	CHECK(instance->get_emitter_node(0)->is_emitting());

	// A duplicate has the system and the overrides, and nodes and materials of its own.
	VFXInstance3D *copy = Object::cast_to<VFXInstance3D>(instance->duplicate());
	VFX_REQUIRE(copy != nullptr);
	SceneTree::get_singleton()->get_root()->add_child(copy);
	CHECK(copy->get_system() == system);
	CHECK(copy->get_parameter("lift") == Variant(5.0));
	CHECK_FALSE(copy->is_autoplay());
	CHECK(internal_child_count(copy) == 1);
	CHECK(copy->get_child_count(false) == 0);
	CHECK(copy->get_emitter_node(0) != instance->get_emitter_node(0));
	Ref<ShaderMaterial> copy_material = process_material(copy, 0);
	VFX_REQUIRE(copy_material.is_valid());
	CHECK(copy_material != material);
	CHECK(copy_material->get_shader() == material->get_shader());
	CHECK(copy_material->get_shader_parameter("p_lift") == Variant(5.0));
	// Their values are their own.
	copy->set_parameter("lift", 2.0);
	CHECK(copy_material->get_shader_parameter("p_lift") == Variant(2.0));
	CHECK(material->get_shader_parameter("p_lift") == Variant(5.0));
	memdelete(copy);
	memdelete(instance);
}

TEST_CASE("[SceneTree][VFX] Play, stop and restart in the middle of things") {
	Ref<VFXSystem> system;
	system.instantiate();
	system->set_duration(1.0);
	Ref<VFXEmitter> a = make_emitter(VFXEmitter::SPAWN_RATE, 0.5);
	a->set_rate(10.0);
	Ref<VFXEmitter> b = make_emitter(VFXEmitter::SPAWN_EVENT, 0.25);
	system->add_emitter(a);
	system->add_emitter(b);
	a->set_event_target(1);
	VFXInstance3D *instance = add_instance(system);
	GPUParticles3D *node_a = instance->get_emitter_node(0);
	GPUParticles3D *node_b = instance->get_emitter_node(1);
	VFX_REQUIRE(node_a != nullptr);
	VFX_REQUIRE(node_b != nullptr);
	// The tail is the source's lifetime plus its target's.
	VFX_REQUIRE(system->get_tail_time() == doctest::Approx(0.75));
	SIGNAL_WATCH(instance, "finished");

	SUBCASE("Play while playing does nothing") {
		instance->play();
		instance->advance(0.3);
		instance->play();
		CHECK(instance->is_playing());
		CHECK(instance->get_time() == doctest::Approx(0.3));
	}
	SUBCASE("Play during the tail starts a new run, which ends with its own finished") {
		instance->play();
		instance->advance(1.2);
		VFX_REQUIRE(!instance->is_playing());
		instance->play();
		CHECK(instance->is_playing());
		CHECK(instance->get_time() == 0);
		CHECK(node_a->is_emitting());
		// The earlier run's tail would have ended here.
		instance->advance(0.7);
		SIGNAL_CHECK_FALSE("finished");
		instance->advance(0.4);
		CHECK_FALSE(instance->is_playing());
		SIGNAL_CHECK_FALSE("finished");
		instance->advance(0.75);
		SIGNAL_CHECK("finished", { {} });
	}
	SUBCASE("stop(true) during the tail finishes at once, once") {
		instance->play();
		instance->advance(1.2);
		VFX_REQUIRE(instance->is_processing_internal());
		instance->stop(true);
		SIGNAL_CHECK("finished", { {} });
		CHECK_FALSE(instance->is_processing_internal());
		instance->advance(1.0);
		SIGNAL_CHECK_FALSE("finished");
	}
	SUBCASE("stop() on a looping system waits for the tail") {
		system->set_loop(true);
		instance->play();
		instance->advance(2.5);
		CHECK(instance->is_playing());
		instance->stop();
		CHECK_FALSE(instance->is_playing());
		CHECK_FALSE(node_a->is_emitting());
		instance->advance(0.7);
		SIGNAL_CHECK_FALSE("finished");
		instance->advance(0.1);
		SIGNAL_CHECK("finished", { {} });
	}
	SUBCASE("A duration shortened behind the clock ends emission at the next step") {
		system->set_duration(3.0);
		instance->play();
		instance->advance(1.5);
		system->set_duration(1.0);
		CHECK(instance->is_playing());
		instance->advance(0.1);
		CHECK_FALSE(instance->is_playing());
		CHECK_FALSE(node_a->is_emitting());
		// The tail counts from now, less the step that went past the new end.
		instance->advance(0.6);
		SIGNAL_CHECK_FALSE("finished");
		instance->advance(0.1);
		SIGNAL_CHECK("finished", { {} });
	}
	SUBCASE("A looping duration shortened behind the clock wraps at the next step") {
		system->set_loop(true);
		system->set_duration(2.0);
		instance->play();
		instance->advance(1.5);
		system->set_duration(1.0);
		instance->advance(0.1);
		CHECK(instance->is_playing());
		CHECK(instance->get_time() == doctest::Approx(0.1));
	}
	SUBCASE("restart() keeps the event target linked and not emitting") {
		instance->play();
		instance->advance(0.5);
		instance->restart();
		CHECK(instance->is_playing());
		CHECK(node_a->is_emitting());
		CHECK_FALSE(node_b->is_emitting());
		CHECK(sub_emitter_node(node_a) == node_b);
	}
	SUBCASE("restart() reseeds, unless the seed is fixed") {
		CHECK_FALSE(node_a->get_use_fixed_seed());
		instance->restart();
		const uint32_t first = node_a->get_seed();
		instance->restart();
		CHECK(node_a->get_seed() != first);
		instance->set_seed(7);
		CHECK(node_a->get_use_fixed_seed());
		const uint32_t fixed = node_a->get_seed();
		instance->restart();
		CHECK(node_a->get_seed() == fixed);
		instance->restart();
		CHECK(node_a->get_seed() == fixed);
	}
	SIGNAL_UNWATCH(instance, "finished");
	memdelete(instance);
}

TEST_CASE("[SceneTree][VFX] A retyped parameter keeps an override that fits, converted") {
	Ref<VFXSystem> system;
	system.instantiate();
	system->add_parameter("count", VFXSystem::PARAM_FLOAT, 0.0);
	system->add_parameter("small", VFXSystem::PARAM_FLOAT, 0.0);
	Ref<VFXEmitter> emitter = make_emitter();
	Ref<VFXBlockCustomCode> custom;
	custom.instantiate();
	custom->set_code("VELOCITY.y = float(p_count) + float(p_small);");
	emitter->add_block(VFXBlock::STAGE_UPDATE, custom);
	system->add_emitter(emitter);
	VFXInstance3D *instance = add_instance(system);
	Ref<ShaderMaterial> material = process_material(instance, 0);
	VFX_REQUIRE(material.is_valid());
	instance->set_parameter("count", 2.5);
	instance->set_parameter("small", 0.25);
	CHECK(material->get_shader_parameter("p_count") == Variant(2.5));

	CHECK(system->set_parameter_type("count", VFXSystem::PARAM_INT) == OK);
	CHECK(system->set_parameter_type("small", VFXSystem::PARAM_INT) == OK);
	const Variant count = instance->get_parameter("count");
	CHECK(count.get_type() == Variant::INT);
	CHECK(count == Variant(2));
	CHECK(instance->get("parameters/count").get_type() == Variant::INT);
	// 0.25 is 0 as an int, the new default: no longer an override.
	CHECK(instance->get_parameter("small") == Variant(0));
	CHECK_FALSE(instance->property_can_revert("parameters/small"));
	CHECK(instance->property_can_revert("parameters/count"));

	// The shader's uniform is an int now, and gets one.
	system->recompile_now();
	VFX_REQUIRE(material->get_shader().is_valid());
	CHECK(material->get_shader()->get_code().contains("uniform int p_count;"));
	const Variant uniform = material->get_shader_parameter("p_count");
	CHECK(uniform.get_type() == Variant::INT);
	CHECK(uniform == Variant(2));
	CHECK(material->get_shader_parameter("p_small") == Variant(0));
	memdelete(instance);
}

TEST_CASE("[SceneTree][VFX] A material gets the values of new uniforms as soon as its shared shader reads them") {
	MessageQueue::get_singleton()->flush();
	Ref<VFXSystem> system;
	system.instantiate();
	system->add_parameter("lift", VFXSystem::PARAM_FLOAT, 1.0);
	Ref<VFXEmitter> emitter = make_emitter();
	Ref<TestBlock> block = make_block();
	block->write_velocity = true;
	emitter->add_block(VFXBlock::STAGE_UPDATE, block);
	system->add_emitter(emitter);
	VFXInstance3D *first = add_instance(system);
	first->set_parameter("lift", 5.0);
	Ref<ShaderMaterial> material = process_material(first, 0);
	VFX_REQUIRE(material.is_valid());
	VFX_REQUIRE(material->get_shader().is_valid());
	CHECK_FALSE(material->get_shader()->get_code().contains("p_lift"));
	MessageQueue::get_singleton()->flush();

	// The block is bound, and in the same frame another instance asks for the shared shader, which
	// compiles it at once: the first instance's material reads the new uniform right away.
	block->bind_property("amount", "lift");
	VFXInstance3D *second = add_instance(system);
	VFX_REQUIRE(material->get_shader().is_valid());
	CHECK(material->get_shader()->get_code().contains("uniform float p_lift;"));
	// No deferred call has run yet.
	CHECK(material->get_shader_parameter("p_lift") == Variant(5.0));
	VFX_REQUIRE(process_material(second, 0).is_valid());
	CHECK(process_material(second, 0)->get_shader() == material->get_shader());
	CHECK(process_material(second, 0)->get_shader_parameter("p_lift") == Variant(1.0));
	MessageQueue::get_singleton()->flush();
	CHECK(material->get_shader_parameter("p_lift") == Variant(5.0));
	memdelete(second);
	memdelete(first);
}

TEST_CASE("[SceneTree][VFX] A listener of shaders_changed can drive an instance while it builds its nodes") {
	MessageQueue::get_singleton()->flush();
	Ref<VFXSystem> system;
	system.instantiate();
	system->set_duration(2.0);
	Ref<TestBlock> first_block;
	for (int i = 0; i < 3; i++) {
		Ref<VFXEmitter> emitter = make_emitter();
		Ref<TestBlock> block = make_block();
		block->write_velocity = true;
		emitter->add_block(VFXBlock::STAGE_UPDATE, block);
		system->add_emitter(emitter);
		if (i == 0) {
			first_block = block;
		}
	}
	system->recompile_now();
	MessageQueue::get_singleton()->flush();
	// The first emitter's shader is out of date: the instance's first node compiles it, which
	// announces it before the other nodes are built.
	first_block->set_amount(2.0);

	VFXInstance3D *instance = memnew(VFXInstance3D);
	instance->set_autoplay(false);
	SceneTree::get_singleton()->get_root()->add_child(instance);
	const Callable restart = callable_mp(instance, &VFXInstance3D::restart);
	const Callable advance = callable_mp(instance, &VFXInstance3D::advance).bind(0.25);
	system->connect(SNAME("shaders_changed"), restart);
	system->connect(SNAME("shaders_changed"), advance);
	SIGNAL_WATCH(system.ptr(), "shaders_changed");
	WarningCounter counter;
	instance->set_system(system);
	SIGNAL_CHECK("shaders_changed", { {} });
	system->disconnect(SNAME("shaders_changed"), restart);
	system->disconnect(SNAME("shaders_changed"), advance);
	SIGNAL_UNWATCH(system.ptr(), "shaders_changed");

	// Nothing went wrong, and the instance is whole and plays.
	CHECK(counter.error_count == 0);
	CHECK(internal_child_count(instance) == 3);
	for (int i = 0; i < 3; i++) {
		CAPTURE(i);
		const GPUParticles3D *node = instance->get_emitter_node(i);
		VFX_REQUIRE(node != nullptr);
		CHECK(node->get_parent() == instance);
		const Ref<ShaderMaterial> material = node->get_process_material();
		VFX_REQUIRE(material.is_valid());
		CHECK(material->get_shader() == system->get_emitter_shader(i));
		CHECK(node->is_emitting());
	}
	CHECK(instance->is_playing());
	CHECK(instance->get_time() == doctest::Approx(0.25));
	VFX_REQUIRE(system->get_emitter_shader(0).is_valid());
	CHECK(system->get_emitter_shader(0)->get_code().contains("VELOCITY.y = 2.0;"));
	memdelete(instance);
}

// A system of `p_count` Rate emitters, each with a velocity block, compiled and flushed. The blocks
// are returned, so a test can make one emitter's shader out of date.
static Ref<VFXSystem> make_compiled_system(int p_count, LocalVector<Ref<TestBlock>> &r_blocks) {
	Ref<VFXSystem> system;
	system.instantiate();
	for (int i = 0; i < p_count; i++) {
		Ref<VFXEmitter> emitter = make_emitter();
		Ref<TestBlock> block = make_block();
		block->write_velocity = true;
		emitter->add_block(VFXBlock::STAGE_UPDATE, block);
		system->add_emitter(emitter);
		r_blocks.push_back(block);
	}
	system->recompile_now();
	MessageQueue::get_singleton()->flush();
	return system;
}

// The instance has one node per emitter of its system, each with its emitter's shader.
static void check_whole(VFXInstance3D *p_instance, const Ref<VFXSystem> &p_system) {
	CHECK(p_instance->get_system() == p_system);
	CHECK(internal_child_count(p_instance) == p_system->get_emitter_count());
	for (int i = 0; i < p_system->get_emitter_count(); i++) {
		CAPTURE(i);
		const GPUParticles3D *node = p_instance->get_emitter_node(i);
		VFX_REQUIRE(node != nullptr);
		CHECK(node->get_parent() == p_instance);
		const Ref<ShaderMaterial> material = node->get_process_material();
		VFX_REQUIRE(material.is_valid());
		CHECK(material->get_shader().is_valid());
		CHECK(material->get_shader() == p_system->get_emitter_shader(i));
	}
}

TEST_CASE("[SceneTree][VFX] A listener that replaces the system while an instance builds its nodes") {
	MessageQueue::get_singleton()->flush();
	LocalVector<Ref<TestBlock>> blocks;
	Ref<VFXSystem> system = make_compiled_system(3, blocks);
	LocalVector<Ref<TestBlock>> other_blocks;
	Ref<VFXSystem> other = make_compiled_system(2, other_blocks);
	const int base_connections = changed_connection_count(system);
	// The first node compiles its emitter's shader, which announces it.
	blocks[0]->set_amount(2.0);

	VFXInstance3D *instance = memnew(VFXInstance3D);
	instance->set_autoplay(false);
	SceneTree::get_singleton()->get_root()->add_child(instance);
	system->connect(SNAME("shaders_changed"), callable_mp(instance, &VFXInstance3D::set_system).bind(other), Object::CONNECT_ONE_SHOT);
	WarningCounter counter;
	instance->set_system(system);
	CHECK(counter.error_count == 0);
	CHECK(counter.count == 0);
	// The instance follows the system it was given last; the first one is let go.
	check_whole(instance, other);
	CHECK(changed_connection_count(system) == base_connections);
	instance->play();
	instance->advance(0.1);
	CHECK(instance->is_playing());
	memdelete(instance);
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[SceneTree][VFX] A listener that removes the emitter whose node is being built") {
	MessageQueue::get_singleton()->flush();
	LocalVector<Ref<TestBlock>> blocks;
	Ref<VFXSystem> system = make_compiled_system(3, blocks);
	// The last node compiles its emitter's shader, which announces it, and the listener removes
	// that emitter.
	blocks[2]->set_amount(2.0);

	VFXInstance3D *instance = memnew(VFXInstance3D);
	instance->set_autoplay(false);
	SceneTree::get_singleton()->get_root()->add_child(instance);
	system->connect(SNAME("shaders_changed"), callable_mp(system.ptr(), &VFXSystem::remove_emitter).bind(2), Object::CONNECT_ONE_SHOT);
	WarningCounter counter;
	instance->set_system(system);
	CHECK(counter.error_count == 0);
	CHECK(counter.count == 0);
	CHECK(system->get_emitter_count() == 2);
	check_whole(instance, system);
	instance->play();
	instance->advance(0.1);
	CHECK(instance->is_playing());
	memdelete(instance);
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[SceneTree][VFX] A listener that replaces the system while an instance refreshes its shaders") {
	MessageQueue::get_singleton()->flush();
	LocalVector<Ref<TestBlock>> blocks;
	Ref<VFXSystem> system = make_compiled_system(2, blocks);
	// As many emitters, so a node of the new system is there for the old system's shader to land on.
	LocalVector<Ref<TestBlock>> other_blocks;
	Ref<VFXSystem> other = make_compiled_system(2, other_blocks);
	VFXInstance3D *first = add_instance(system);
	// Both shaders are out of date. A second instance's first node compiles the first one, which
	// the first instance hears; its refresh compiles the second one, and on that announcement the
	// listener gives the first instance another system.
	blocks[0]->set_amount(2.0);
	blocks[1]->set_amount(3.0);
	system->connect(SNAME("shaders_changed"), callable_mp(first, &VFXInstance3D::set_system).bind(other), Object::CONNECT_ONE_SHOT);
	WarningCounter counter;
	VFXInstance3D *second = add_instance(system);
	CHECK(counter.error_count == 0);
	CHECK(counter.count == 0);
	check_whole(first, other);
	check_whole(second, system);
	memdelete(second);
	memdelete(first);
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[SceneTree][VFX] A listener of a cached shader can call the system back") {
	MessageQueue::get_singleton()->flush();
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> emitter = make_emitter();
	Ref<TestBlock> block = make_block();
	block->write_velocity = true;
	block->sample_texture = true;
	Ref<PlaceholderTexture2D> texture;
	texture.instantiate();
	block->set_texture(texture);
	emitter->add_block(VFXBlock::STAGE_UPDATE, block);
	system->add_emitter(emitter);
	const Ref<Shader> shader = system->get_emitter_shader(0);
	VFX_REQUIRE(shader.is_valid());

	// The Shader's `changed` comes while the system holds its cache lock; on the same thread the
	// listener can use the system, and the code is on the Shader already.
	ShaderListener *listener = memnew(ShaderListener);
	listener->system = system.ptr();
	const Callable callable = callable_mp(listener, &ShaderListener::shader_changed);
	shader->connect_changed(callable);
	block->set_amount(3.0);
	Ref<PlaceholderTexture2D> other;
	other.instantiate();
	block->set_texture(other);
	system->recompile_now();
	// Once for the code and once for the texture.
	CHECK(listener->calls == 2);
	CHECK(listener->same_shader);
	VFX_REQUIRE(listener->codes.size() == 2);
	CHECK(listener->codes[0].contains("VELOCITY.y = 3.0;"));
	CHECK(shader->get_code().contains("VELOCITY.y = 3.0;"));
	CHECK(shader->get_default_texture_parameter("t_0").ptr() == other.ptr());

	// The same at a lazy compile in a getter.
	block->set_amount(4.0);
	CHECK(system->get_emitter_shader(0) == shader);
	CHECK(listener->calls == 3);
	CHECK(shader->get_code().contains("VELOCITY.y = 4.0;"));
	shader->disconnect_changed(callable);
	memdelete(listener);
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[SceneTree][VFX] A listener of a cached shader that removes the emitter being compiled") {
	MessageQueue::get_singleton()->flush();
	// Two emitters whose blocks sample a constant texture, so a compile calls several setters of
	// the Shader (the code, then each texture) and each one emits its `changed`.
	const auto make_system = [](LocalVector<Ref<TestBlock>> &r_blocks) {
		Ref<VFXSystem> system;
		system.instantiate();
		for (int i = 0; i < 2; i++) {
			Ref<VFXEmitter> emitter = make_emitter();
			Ref<TestBlock> block = make_block();
			block->write_velocity = true;
			block->sample_texture = true;
			Ref<PlaceholderTexture2D> texture;
			texture.instantiate();
			block->set_texture(texture);
			emitter->add_block(VFXBlock::STAGE_UPDATE, block);
			system->add_emitter(emitter);
			r_blocks.push_back(block);
		}
		system->recompile_now();
		return system;
	};
	const auto new_texture = []() {
		Ref<PlaceholderTexture2D> texture;
		texture.instantiate();
		return texture;
	};

	SUBCASE("At the queued recompile") {
		LocalVector<Ref<TestBlock>> blocks;
		Ref<VFXSystem> system = make_system(blocks);
		const Ref<VFXEmitter> second = system->get_emitter(1);
		const Ref<Shader> shader = system->get_emitter_shader(0);
		VFX_REQUIRE(shader.is_valid());
		ShaderEditingListener *listener = memnew(ShaderEditingListener);
		listener->system = system.ptr();
		const Callable callable = callable_mp(listener, &ShaderEditingListener::shader_changed);
		shader->connect_changed(callable);
		// New code and a new texture for both emitters.
		for (const Ref<TestBlock> &block : blocks) {
			block->set_amount(3.0);
			block->set_texture(new_texture());
		}
		system->recompile_now();
		// The first setter (the code) removed the emitter; its texture was left out.
		CHECK(listener->calls == 1);
		CHECK(shader->get_code().contains("VELOCITY.y = 3.0;"));
		CHECK(system->get_emitter_count() == 1);
		CHECK(system->get_emitter(0) == second);
		// The emitter that is left is compiled whole (at the latest by the recompile its removal
		// queued).
		MessageQueue::get_singleton()->flush();
		const Ref<Shader> second_shader = system->get_emitter_shader(0);
		VFX_REQUIRE(second_shader.is_valid());
		CHECK(second_shader != shader);
		CHECK(second_shader->get_code().contains("VELOCITY.y = 3.0;"));
		CHECK(second_shader->get_default_texture_parameter("t_0").ptr() == blocks[1]->get_texture().ptr());
		CHECK(system->get_emitter_errors(0).is_empty());
		shader->disconnect_changed(callable);
		memdelete(listener);
	}

	SUBCASE("At a lazy compile in a getter") {
		LocalVector<Ref<TestBlock>> blocks;
		Ref<VFXSystem> system = make_system(blocks);
		const Ref<VFXEmitter> second = system->get_emitter(1);
		const Ref<Shader> shader = system->get_emitter_shader(0);
		VFX_REQUIRE(shader.is_valid());
		ShaderEditingListener *listener = memnew(ShaderEditingListener);
		listener->system = system.ptr();
		const Callable callable = callable_mp(listener, &ShaderEditingListener::shader_changed);
		shader->connect_changed(callable);
		// Only a texture changes: the first setter is a texture's.
		blocks[0]->set_texture(new_texture());
		const Ref<Shader> asked = system->get_emitter_shader(0);
		CHECK(listener->calls == 1);
		// The emitter it was asked for is gone: its shader is no longer cached.
		CHECK(asked.is_null());
		CHECK(system->get_emitter_count() == 1);
		CHECK(system->get_emitter(0) == second);
		const Ref<Shader> second_shader = system->get_emitter_shader(0);
		VFX_REQUIRE(second_shader.is_valid());
		CHECK(second_shader->get_default_texture_parameter("t_0").ptr() == blocks[1]->get_texture().ptr());
		shader->disconnect_changed(callable);
		memdelete(listener);
	}

	SUBCASE("The listener removes another emitter") {
		LocalVector<Ref<TestBlock>> blocks;
		Ref<VFXSystem> system = make_system(blocks);
		const Ref<VFXEmitter> first = system->get_emitter(0);
		const Ref<Shader> shader = system->get_emitter_shader(0);
		VFX_REQUIRE(shader.is_valid());
		ShaderEditingListener *listener = memnew(ShaderEditingListener);
		listener->system = system.ptr();
		listener->remove_index = 1;
		const Callable callable = callable_mp(listener, &ShaderEditingListener::shader_changed);
		shader->connect_changed(callable);
		blocks[0]->set_amount(5.0);
		const Ref<Texture2D> texture = new_texture();
		blocks[0]->set_texture(texture);
		system->recompile_now();
		// The compiling emitter stays: its update goes on to the texture.
		CHECK(system->get_emitter_count() == 1);
		CHECK(system->get_emitter(0) == first);
		CHECK(listener->calls == 2);
		CHECK(shader->get_code().contains("VELOCITY.y = 5.0;"));
		CHECK(shader->get_default_texture_parameter("t_0").ptr() == texture.ptr());
		MessageQueue::get_singleton()->flush();
		CHECK(system->get_emitter_shader(0) == shader);
		shader->disconnect_changed(callable);
		memdelete(listener);
	}
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[SceneTree][VFX] Saved overrides survive a scene round trip; stale ones are dropped with one warning") {
	Ref<VFXSystem> system;
	system.instantiate();
	system->add_parameter("lift", VFXSystem::PARAM_FLOAT, 1.0);
	system->add_parameter("gone", VFXSystem::PARAM_VECTOR3, Vector3());
	system->add_parameter("count", VFXSystem::PARAM_FLOAT, 0.0);
	system->add_emitter(make_lift_emitter());

	VFXInstance3D *instance = memnew(VFXInstance3D);
	instance->set_name("FX");
	instance->set_autoplay(false);
	instance->set_system(system);
	instance->set_parameter("lift", 5.0);
	instance->set_parameter("gone", Vector3(1, 2, 3));
	instance->set_parameter("count", 3.0);

	// A scene sets `system` before the overrides, so they are checked against it as they come in.
	List<PropertyInfo> properties;
	instance->get_property_list(&properties);
	int system_index = -1;
	int first_override = -1;
	int index = 0;
	for (const PropertyInfo &property : properties) {
		if (property.name == "system") {
			system_index = index;
		} else if (first_override == -1 && property.name.begins_with("parameters/")) {
			first_override = index;
		}
		index++;
	}
	VFX_REQUIRE(system_index != -1);
	VFX_REQUIRE(first_override != -1);
	CHECK(system_index < first_override);

	Ref<PackedScene> scene;
	scene.instantiate();
	const Error pack_error = scene->pack(instance);
	VFX_REQUIRE(pack_error == OK);
	memdelete(instance);

	// Valid overrides come back, without a word.
	{
		WarningCounter counter;
		VFXInstance3D *copy = Object::cast_to<VFXInstance3D>(scene->instantiate());
		VFX_REQUIRE(copy != nullptr);
		MessageQueue::get_singleton()->flush();
		CHECK(counter.count == 0);
		CHECK(counter.error_count == 0);
		CHECK(copy->get_parameter("lift") == Variant(5.0));
		CHECK(copy->get_parameter("gone") == Variant(Vector3(1, 2, 3)));
		CHECK(copy->get_parameter("count") == Variant(3.0));
		memdelete(copy);
	}

	// One parameter is removed and another retyped, so its saved float no longer fits.
	system->remove_parameter("gone");
	CHECK(system->set_parameter_type("count", VFXSystem::PARAM_COLOR) == OK);
	{
		WarningCounter counter;
		ERR_PRINT_OFF;
		VFXInstance3D *copy = Object::cast_to<VFXInstance3D>(scene->instantiate());
		// The warning waits for the end of the load, when the node has its name.
		MessageQueue::get_singleton()->flush();
		ERR_PRINT_ON;
		VFX_REQUIRE(copy != nullptr);
		CHECK(counter.error_count == 0);
		CHECK(counter.count == 1);
		const String warning = counter.warnings.is_empty() ? String() : counter.warnings[0];
		CHECK(warning.contains("\"FX\""));
		CHECK(warning.contains("\"gone\""));
		CHECK(warning.contains("\"count\""));
		CHECK(copy->get_parameter("lift") == Variant(5.0));
		CHECK(copy->get_parameter("count") == Variant(Color(1, 1, 1)));
		PropertyInfo info;
		CHECK_FALSE(find_property(copy, "parameters/gone", info));
		VFX_REQUIRE(find_property(copy, "parameters/count", info));
		CHECK_FALSE((info.usage & PROPERTY_USAGE_STORAGE));
		VFX_REQUIRE(find_property(copy, "parameters/lift", info));
		CHECK((info.usage & PROPERTY_USAGE_STORAGE));

		// Nothing more later; saving again keeps only the valid override.
		MessageQueue::get_singleton()->flush();
		CHECK(counter.count == 1);
		Ref<PackedScene> resaved;
		resaved.instantiate();
		const Error resave_error = resaved->pack(copy);
		VFX_REQUIRE(resave_error == OK);
		memdelete(copy);
		VFXInstance3D *again = Object::cast_to<VFXInstance3D>(resaved->instantiate());
		VFX_REQUIRE(again != nullptr);
		MessageQueue::get_singleton()->flush();
		CHECK(counter.count == 1);
		CHECK(again->get_parameter("lift") == Variant(5.0));
		memdelete(again);
	}

	// A script that names a parameter the system does not have is still told off.
	{
		WarningCounter counter;
		ERR_PRINT_OFF;
		VFXInstance3D *copy = Object::cast_to<VFXInstance3D>(scene->instantiate());
		MessageQueue::get_singleton()->flush();
		ERR_PRINT_ON;
		VFX_REQUIRE(copy != nullptr);
		const int load_errors = counter.error_count;
		ERR_PRINT_OFF;
		copy->set_parameter("gone", Vector3(1, 2, 3));
		copy->set_parameter("lift", Color(1, 0, 0));
		ERR_PRINT_ON;
		CHECK(counter.error_count - load_errors == 2);
		CHECK(copy->get_parameter("lift") == Variant(5.0));

		// set() is the property path: a warning, which names the node by its path in the tree.
		SceneTree::get_singleton()->get_root()->add_child(copy);
		const int warnings_before = counter.count;
		ERR_PRINT_OFF;
		copy->set("parameters/gone", Vector3(1, 2, 3));
		copy->set("parameters/lift", Color(1, 0, 0));
		MessageQueue::get_singleton()->flush();
		ERR_PRINT_ON;
		CHECK(counter.error_count - load_errors == 2);
		CHECK(counter.count - warnings_before == 1);
		const String warning = counter.warnings.is_empty() ? String() : counter.warnings[counter.warnings.size() - 1];
		CHECK(warning.contains("\"" + String(copy->get_path()) + "\""));
		CHECK(warning.contains("\"gone\", \"lift\""));
		CHECK(copy->get_parameter("lift") == Variant(5.0));
		memdelete(copy);
	}

	// Overrides set before the system wait for it, which keeps those that fit.
	{
		WarningCounter counter;
		VFXInstance3D *bare = memnew(VFXInstance3D);
		bare->set_autoplay(false);
		bare->set("parameters/lift", 4.0);
		bare->set("parameters/gone", 2.0);
		CHECK(bare->get_parameter("lift") == Variant(4.0));
		bare->set_system(system);
		MessageQueue::get_singleton()->flush();
		CHECK(counter.error_count == 0);
		CHECK(bare->get_parameter("lift") == Variant(4.0));
		CHECK(bare->get_parameter("gone") == Variant());
		memdelete(bare);
	}
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[SceneTree][VFX] Overrides survive a saved scene that uses a saved system") {
	MessageQueue::get_singleton()->flush();
	const String system_path = TestUtils::get_temp_path("vfx_override_system.tres");
	const String scene_path = TestUtils::get_temp_path("vfx_override_scene.tscn");
	{
		Ref<VFXSystem> system;
		system.instantiate();
		system->add_parameter("lift", VFXSystem::PARAM_FLOAT, 1.0);
		system->add_parameter("gone", VFXSystem::PARAM_VECTOR3, Vector3());
		Ref<VFXEmitter> emitter;
		emitter.instantiate();
		Ref<VFXOutputBillboard> output;
		output.instantiate();
		emitter->set_output(output);
		Ref<VFXBlockDrag> drag;
		drag.instantiate();
		drag->bind_property("coefficient", "lift");
		emitter->add_block(VFXBlock::STAGE_UPDATE, drag);
		system->add_emitter(emitter);
		const Error save_error = ResourceSaver::save(system, system_path);
		VFX_REQUIRE(save_error == OK);
	}
	Ref<VFXSystem> system = ResourceLoader::load(system_path);
	VFX_REQUIRE(system.is_valid());

	VFXInstance3D *instance = memnew(VFXInstance3D);
	instance->set_name("FX");
	instance->set_autoplay(false);
	instance->set_system(system);
	instance->set_parameter("lift", 5.0);
	instance->set_parameter("gone", Vector3(1, 2, 3));
	Ref<PackedScene> scene;
	scene.instantiate();
	const Error pack_error = scene->pack(instance);
	memdelete(instance);
	VFX_REQUIRE(pack_error == OK);
	const Error scene_error = ResourceSaver::save(scene, scene_path);
	VFX_REQUIRE(scene_error == OK);

	// The system is a file of its own; the scene keeps the overrides only.
	const String text = FileAccess::get_file_as_string(scene_path);
	CHECK(text.contains("[ext_resource type=\"VFXSystem\""));
	CHECK(text.contains("vfx_override_system.tres"));
	CHECK_FALSE(text.contains("[sub_resource type=\"VFXSystem\""));
	CHECK(text.contains("parameters/lift = 5.0"));
	CHECK(text.contains("parameters/gone = Vector3(1, 2, 3)"));

	{
		WarningCounter counter;
		const Ref<PackedScene> loaded = ResourceLoader::load(scene_path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		VFX_REQUIRE(loaded.is_valid());
		VFXInstance3D *copy = Object::cast_to<VFXInstance3D>(loaded->instantiate());
		MessageQueue::get_singleton()->flush();
		VFX_REQUIRE(copy != nullptr);
		CHECK(counter.count == 0);
		CHECK(counter.error_count == 0);
		CHECK(copy->get_system() == system);
		CHECK(copy->get_parameter("lift") == Variant(5.0));
		CHECK(copy->get_parameter("gone") == Variant(Vector3(1, 2, 3)));
		memdelete(copy);
	}

	// The system file loses a parameter; the scene, loaded with a fresh system, drops its override
	// with one warning and keeps the other.
	system->remove_parameter("gone");
	const Error resave_error = ResourceSaver::save(system, system_path);
	VFX_REQUIRE(resave_error == OK);
	{
		WarningCounter counter;
		ERR_PRINT_OFF;
		const Ref<PackedScene> loaded = ResourceLoader::load(scene_path, "", ResourceFormatLoader::CACHE_MODE_IGNORE_DEEP);
		VFXInstance3D *copy = loaded.is_valid() ? Object::cast_to<VFXInstance3D>(loaded->instantiate()) : nullptr;
		MessageQueue::get_singleton()->flush();
		ERR_PRINT_ON;
		VFX_REQUIRE(copy != nullptr);
		CHECK(copy->get_system() != system);
		CHECK(counter.error_count == 0);
		CHECK(counter.count == 1);
		const String warning = counter.warnings.is_empty() ? String() : counter.warnings[0];
		CHECK(warning.contains("\"FX\""));
		CHECK(warning.contains("\"gone\""));
		CHECK(copy->get_parameter("lift") == Variant(5.0));
		CHECK(copy->get_parameter("gone") == Variant());
		memdelete(copy);
	}
	CHECK(DirAccess::remove_absolute(scene_path) == OK);
	CHECK(DirAccess::remove_absolute(system_path) == OK);
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[SceneTree][VFX] Custom Code reads parameters") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<PlaceholderTexture2D> image;
	image.instantiate();
	system->add_parameter("image", VFXSystem::PARAM_TEXTURE, image);
	system->add_parameter("spe", VFXSystem::PARAM_FLOAT, 9.0); // The start of another name.
	system->add_parameter("unused", VFXSystem::PARAM_FLOAT, 1.0);
	system->add_parameter("speed", VFXSystem::PARAM_FLOAT, 2.0);
	Ref<VFXEmitter> emitter = make_emitter();
	Ref<VFXBlockCustomCode> custom;
	custom.instantiate();
	// Only whole identifiers count: `xp_unused` and `p_unusedness` are not `p_unused`.
	custom->set_code("VELOCITY *= p_speed;\nCOLOR = texture(p_image, vec2(0.5));\nfloat xp_unused = 1.0;\n// p_unusedness\n");
	emitter->add_block(VFXBlock::STAGE_UPDATE, custom);
	system->add_emitter(emitter);

	VFXCompileResult result = VFXCompiler::compile(system, 0);
	CHECK(result.errors.is_empty());
	CHECK(result.code.contains("uniform float p_speed;"));
	CHECK(result.code.contains("uniform sampler2D p_image;"));
	CHECK_FALSE(result.code.contains("p_spe;"));
	CHECK_FALSE(result.code.contains("uniform float p_unused"));
	// In parameter order, as for bindings.
	VFX_REQUIRE(result.used_parameters.size() == 2);
	CHECK(result.used_parameters[0] == StringName("image"));
	CHECK(result.used_parameters[1] == StringName("speed"));
	CHECK(result.code.find("uniform sampler2D p_image;") < result.code.find("uniform float p_speed;"));
	CHECK(is_valid_shader(result.code));
	CHECK(VFXCompiler::compile(system, 0).code == result.code);

	// A disabled block reads nothing.
	custom->set_enabled(false);
	result = VFXCompiler::compile(system, 0);
	CHECK(result.used_parameters.is_empty());
	CHECK_FALSE(result.code.contains("p_speed"));
	custom->set_enabled(true);

	// An instance writes the values it reads.
	system->recompile_now();
	VFX_REQUIRE(system->get_emitter_errors(0).is_empty());
	VFXInstance3D *instance = add_instance(system);
	Ref<ShaderMaterial> material = process_material(instance, 0);
	VFX_REQUIRE(material.is_valid());
	VFX_REQUIRE(material->get_shader().is_valid());
	CHECK(material->get_shader()->get_code().contains("VELOCITY *= p_speed;"));
	CHECK(material->get_shader_parameter("p_speed") == Variant(2.0));
	CHECK(material->get_shader_parameter("p_image") == Variant(image));
	instance->set_parameter("speed", 5.0);
	CHECK(material->get_shader_parameter("p_speed") == Variant(5.0));
	Ref<PlaceholderTexture2D> other;
	other.instantiate();
	instance->set_parameter("image", other);
	CHECK(material->get_shader_parameter("p_image") == Variant(other));
	memdelete(instance);
}

TEST_CASE("[SceneTree][VFX] Editing a live system keeps instances valid") {
	Ref<VFXSystem> system;
	system.instantiate();
	system->add_parameter("lift", VFXSystem::PARAM_FLOAT, 1.0);
	Ref<VFXEmitter> a = make_lift_emitter();
	Ref<VFXEmitter> b = make_emitter(VFXEmitter::SPAWN_EVENT);
	system->add_emitter(a);
	system->add_emitter(b);
	a->set_event_target(1);
	const int base_connections = changed_connection_count(system);

	VFXInstance3D *instance = add_instance(system);
	CHECK(changed_connection_count(system) == base_connections + 1);
	instance->set_parameter("lift", 5.0);
	GPUParticles3D *node_a = instance->get_emitter_node(0);
	GPUParticles3D *node_b = instance->get_emitter_node(1);
	VFX_REQUIRE(node_a != nullptr);
	CHECK(sub_emitter_node(node_a) == node_b);
	Ref<ShaderMaterial> material_a = process_material(instance, 0);
	const Ref<Shader> shader_a = system->get_emitter_shader(0);
	VFX_REQUIRE(shader_a.is_valid());

	// Removing the event target: its node goes, the link is cleared, the source node stays.
	system->remove_emitter(1);
	CHECK(internal_child_count(instance) == 1);
	CHECK(instance->get_emitter_node(0) == node_a);
	CHECK(node_a->get_sub_emitter().is_empty());

	// A new target, then moved in front of its source: the nodes and the link follow.
	Ref<VFXEmitter> c = make_emitter(VFXEmitter::SPAWN_EVENT);
	system->add_emitter(c);
	a->set_event_target(1);
	CHECK(internal_child_count(instance) == 2);
	GPUParticles3D *node_c = instance->get_emitter_node(1);
	VFX_REQUIRE(node_c != nullptr);
	// The target had no source when its node was made, so it did not compile: it is wired once
	// the recompile gives it a shader.
	CHECK(node_a->get_sub_emitter().is_empty());
	system->recompile_now();
	CHECK(sub_emitter_node(node_a) == node_c);
	system->move_emitter(1, 0);
	CHECK(internal_child_count(instance) == 2);
	CHECK(instance->get_emitter_node(0) == node_c);
	CHECK(instance->get_emitter_node(1) == node_a);
	CHECK(sub_emitter_node(node_a) == node_c);
	CHECK(material_a->get_shader() == shader_a);
	system->remove_emitter(0);
	CHECK(internal_child_count(instance) == 1);
	CHECK(instance->get_emitter_node(0) == node_a);
	CHECK(node_a->get_sub_emitter().is_empty());

	// Deleting a bound parameter drops the override; the last good shader keeps its value.
	system->remove_parameter("lift");
	CHECK(instance->get_parameter("lift") == Variant());
	PropertyInfo info;
	CHECK_FALSE(find_property(instance, "parameters/lift", info));
	ERR_PRINT_OFF;
	system->recompile_now();
	ERR_PRINT_ON;
	CHECK(system->get_emitter_errors(0).has("Missing parameter: lift."));
	CHECK(system->get_emitter_shader(0) == shader_a);
	CHECK(material_a->get_shader() == shader_a);
	CHECK(material_a->get_shader_parameter("p_lift") == Variant(5.0));

	// A new instance still fills that uniform, with the default the shader was compiled with.
	VFXInstance3D *late = add_instance(system);
	VFX_REQUIRE(process_material(late, 0).is_valid());
	CHECK(process_material(late, 0)->get_shader() == shader_a);
	CHECK(process_material(late, 0)->get_shader_parameter("p_lift") == Variant(1.0));
	memdelete(late);

	// The parameter comes back: its default reaches the material again.
	system->add_parameter("lift", VFXSystem::PARAM_FLOAT, 2.0);
	CHECK(instance->get_parameter("lift") == Variant(2.0));
	CHECK(material_a->get_shader_parameter("p_lift") == Variant(2.0));

	// Adding an emitter adds a node.
	system->add_emitter(make_emitter());
	CHECK(internal_child_count(instance) == 2);
	CHECK(instance->get_emitter_node(0) == node_a);

	// Another system: the nodes are rebuilt from it and the old system is let go.
	Ref<VFXSystem> other;
	other.instantiate();
	other->add_emitter(make_emitter());
	const int other_connections = changed_connection_count(other);
	instance->set_system(other);
	CHECK(internal_child_count(instance) == 1);
	CHECK(changed_connection_count(system) == base_connections);
	CHECK(changed_connection_count(other) == other_connections + 1);
	system->add_emitter(make_emitter());
	CHECK(internal_child_count(instance) == 1);

	instance->set_system(Ref<VFXSystem>());
	CHECK(internal_child_count(instance) == 0);
	CHECK(changed_connection_count(other) == other_connections);

	// Freeing an instance lets its system go.
	instance->set_system(other);
	CHECK(changed_connection_count(other) == other_connections + 1);
	memdelete(instance);
	CHECK(changed_connection_count(other) == other_connections);
}

TEST_CASE("[SceneTree][VFX] Only valid event links are wired") {
	// The renderer stops and clears any sub-emitter target that is emitting, so a link to an
	// emitter that is not in Event mode would kill it.
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> a = make_emitter();
	Ref<VFXEmitter> b = make_emitter(VFXEmitter::SPAWN_EVENT);
	Ref<VFXEmitter> c = make_emitter();
	system->add_emitter(a);
	system->add_emitter(b);
	system->add_emitter(c);
	a->set_event_target(1);

	VFXInstance3D *instance = add_instance(system);
	GPUParticles3D *node_a = instance->get_emitter_node(0);
	GPUParticles3D *node_b = instance->get_emitter_node(1);
	GPUParticles3D *node_c = instance->get_emitter_node(2);
	VFX_REQUIRE(node_a != nullptr);
	VFX_REQUIRE(node_b != nullptr);
	VFX_REQUIRE(node_c != nullptr);
	CHECK(sub_emitter_node(node_a) == node_b);

	// Onto a Rate emitter: not wired; back onto the Event one: wired again.
	a->set_event_target(2);
	CHECK(node_a->get_sub_emitter().is_empty());
	a->set_event_target(1);
	CHECK(sub_emitter_node(node_a) == node_b);

	// The target leaves the Event mode, then comes back to it.
	b->set_spawn_mode(VFXEmitter::SPAWN_BURST);
	CHECK(node_a->get_sub_emitter().is_empty());
	b->set_spawn_mode(VFXEmitter::SPAWN_EVENT);
	CHECK(sub_emitter_node(node_a) == node_b);

	// Itself and out of range.
	ERR_PRINT_OFF;
	a->set_event_target(0);
	ERR_PRINT_ON;
	CHECK(node_a->get_sub_emitter().is_empty());
	ERR_PRINT_OFF;
	a->set_event_target(7);
	ERR_PRINT_ON;
	CHECK(node_a->get_sub_emitter().is_empty());

	// Two sources for one target: neither is wired until one lets go.
	a->set_event_target(1);
	c->set_event_target(1);
	CHECK(node_a->get_sub_emitter().is_empty());
	CHECK(node_c->get_sub_emitter().is_empty());
	c->set_event_target(-1);
	CHECK(sub_emitter_node(node_a) == node_b);
	CHECK(node_c->get_sub_emitter().is_empty());

	// A disabled source or target is not wired: the live particles of a disabled source spawn
	// nothing more.
	a->set_enabled(false);
	CHECK(node_a->get_sub_emitter().is_empty());
	a->set_enabled(true);
	CHECK(sub_emitter_node(node_a) == node_b);
	b->set_enabled(false);
	CHECK(node_a->get_sub_emitter().is_empty());
	b->set_enabled(true);
	CHECK(sub_emitter_node(node_a) == node_b);

	// A cycle (a -> b -> a, both in Event mode) is not wired, although both keep the last good
	// shaders they compiled before.
	system->recompile_now();
	a->set_spawn_mode(VFXEmitter::SPAWN_EVENT);
	b->set_event_target(0);
	ERR_PRINT_OFF;
	system->recompile_now();
	ERR_PRINT_ON;
	CHECK(system->get_emitter_errors(0).has("Event links form a cycle."));
	VFX_REQUIRE(process_material(instance, 0).is_valid());
	CHECK(process_material(instance, 0)->get_shader().is_valid());
	VFX_REQUIRE(process_material(instance, 1).is_valid());
	CHECK(process_material(instance, 1)->get_shader().is_valid());
	CHECK(node_a->get_sub_emitter().is_empty());
	CHECK(node_b->get_sub_emitter().is_empty());
	b->set_event_target(-1);
	a->set_spawn_mode(VFXEmitter::SPAWN_RATE);
	CHECK(sub_emitter_node(node_a) == node_b);

	memdelete(instance);
}

TEST_CASE("[SceneTree][VFX] Internal nodes never clash with saved children") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> a = make_emitter();
	Ref<VFXEmitter> b = make_emitter(VFXEmitter::SPAWN_EVENT);
	system->add_emitter(a);
	system->add_emitter(b);
	a->set_event_target(1);

	// Saved children with names a user can pick, added before the system as a scene does.
	VFXInstance3D *instance = memnew(VFXInstance3D);
	const char *names[] = { "Emitter0", "Emitter1", "GPUParticles3D" };
	for (const char *name : names) {
		Node3D *child = memnew(Node3D);
		child->set_name(name);
		instance->add_child(child);
		child->set_owner(instance);
	}
	instance->set_system(system);
	VFX_REQUIRE(instance->get_emitter_node(1) != nullptr);
	for (int i = 0; i < 2; i++) {
		// '@' is reserved for generated names: no saved node can have one.
		VFX_REQUIRE(instance->get_emitter_node(i) != nullptr);
		CHECK(String(instance->get_emitter_node(i)->get_name()).begins_with("@"));
	}

	Ref<PackedScene> scene;
	scene.instantiate();
	const Error pack_error = scene->pack(instance);
	VFX_REQUIRE(pack_error == OK);
	memdelete(instance);

	// Instantiating sets `system` (which builds the internal nodes) before it adds the saved
	// children, without checking their names.
	VFXInstance3D *copy = Object::cast_to<VFXInstance3D>(scene->instantiate());
	VFX_REQUIRE(copy != nullptr);
	SceneTree::get_singleton()->get_root()->add_child(copy);
	CHECK(internal_child_count(copy) == 2);
	VFX_REQUIRE(copy->get_child_count(false) == 3);
	for (int i = 0; i < 3; i++) {
		VFX_REQUIRE(copy->get_child(i, false) != nullptr);
		CHECK(String(copy->get_child(i, false)->get_name()) == names[i]);
		CHECK(Object::cast_to<Node3D>(copy->get_node_or_null(NodePath(names[i]))) == copy->get_child(i, false));
	}
	GPUParticles3D *node_a = copy->get_emitter_node(0);
	GPUParticles3D *node_b = copy->get_emitter_node(1);
	VFX_REQUIRE(node_a != nullptr);
	VFX_REQUIRE(node_b != nullptr);
	CHECK(sub_emitter_node(node_a) == node_b);

	// Removing the target node leaves the saved children alone.
	system->remove_emitter(1);
	CHECK(internal_child_count(copy) == 1);
	CHECK(copy->get_child_count(false) == 3);
	for (int i = 0; i < 3; i++) {
		CHECK(copy->get_node_or_null(NodePath(names[i])) == copy->get_child(i, false));
	}
	memdelete(copy);
}

TEST_CASE("[SceneTree][VFX] Emitter windows") {
	Ref<VFXSystem> system;
	system.instantiate();
	system->set_duration(4.0);
	Ref<VFXEmitter> a = make_emitter();
	a->set_rate(10.0);
	a->set_start_delay(1.0);
	a->set_duration(2.0);
	// Duration 0: until the system's duration.
	Ref<VFXEmitter> whole = make_emitter();
	Ref<VFXEmitter> disabled = make_emitter();
	disabled->set_enabled(false);
	Ref<VFXEmitter> burst = make_emitter(VFXEmitter::SPAWN_BURST);
	burst->add_burst(0.0, 3);
	Ref<VFXEmitter> event = make_emitter(VFXEmitter::SPAWN_EVENT);
	system->add_emitter(a);
	system->add_emitter(whole);
	system->add_emitter(disabled);
	system->add_emitter(burst);
	system->add_emitter(event);
	whole->set_event_target(4);

	VFXInstance3D *instance = add_instance(system);
	GPUParticles3D *node_a = instance->get_emitter_node(0);
	GPUParticles3D *node_whole = instance->get_emitter_node(1);
	VFX_REQUIRE(node_a != nullptr);
	VFX_REQUIRE(node_whole != nullptr);
	VFX_REQUIRE(instance->get_emitter_node(4) != nullptr);
	VFX_REQUIRE(sub_emitter_node(node_whole) == instance->get_emitter_node(4));
	// Disabled, burst and event emitters never emit continuously.
	auto check_never_emitting = [&]() {
		for (int i = 2; i < 5; i++) {
			VFX_REQUIRE(instance->get_emitter_node(i) != nullptr);
			CHECK_FALSE(instance->get_emitter_node(i)->is_emitting());
		}
	};

	CHECK_FALSE(instance->is_playing());
	instance->play();
	CHECK(instance->is_playing());
	CHECK(instance->get_time() == 0);
	CHECK_FALSE(node_a->is_emitting());
	CHECK(node_whole->is_emitting());
	check_never_emitting();

	instance->advance(0.5);
	CHECK_FALSE(node_a->is_emitting());
	CHECK(instance->get_last_burst_count(3) == 3);
	check_never_emitting();
	instance->advance(1.0);
	CHECK(node_a->is_emitting());
	check_never_emitting();
	instance->advance(2.0);
	CHECK_FALSE(node_a->is_emitting());
	CHECK(node_whole->is_emitting());
	check_never_emitting();

	// The end of the system's duration ends every emitter.
	instance->advance(1.0);
	CHECK_FALSE(node_whole->is_emitting());
	CHECK_FALSE(instance->is_playing());
	check_never_emitting();

	memdelete(instance);
}

TEST_CASE("[SceneTree][VFX] Burst scheduling") {
	Ref<VFXSystem> system;
	system.instantiate();
	system->set_duration(2.0);
	system->set_loop(true);
	Ref<VFXEmitter> a = make_emitter(VFXEmitter::SPAWN_BURST);
	a->set_capacity(10);
	a->add_burst(0.0, 4);
	a->add_burst(1.0, 8);
	a->add_burst(1.5, 2);
	// A burst at exactly the system's duration: it fires at the loop point, as does the one at 0
	// of the next cycle.
	Ref<VFXEmitter> b = make_emitter(VFXEmitter::SPAWN_BURST);
	b->set_capacity(100);
	b->add_burst(0.0, 1);
	b->add_burst(2.0, 10);
	// Delayed: its burst at 0 fires once the delay is over, in every cycle.
	Ref<VFXEmitter> c = make_emitter(VFXEmitter::SPAWN_BURST);
	c->set_capacity(10);
	c->set_start_delay(0.5);
	c->add_burst(0.0, 3);
	Ref<VFXEmitter> off = make_emitter(VFXEmitter::SPAWN_BURST);
	off->add_burst(0.0, 5);
	off->set_enabled(false);
	system->add_emitter(a);
	system->add_emitter(b);
	system->add_emitter(c);
	system->add_emitter(off);

	VFXInstance3D *instance = add_instance(system);
	VFX_REQUIRE(instance->get_emitter_node(3) != nullptr);
	auto check_counts = [&](int p_a, int p_b, int p_c) {
		CHECK(instance->get_last_burst_count(0) == p_a);
		CHECK(instance->get_last_burst_count(1) == p_b);
		CHECK(instance->get_last_burst_count(2) == p_c);
		CHECK(instance->get_last_burst_count(3) == 0);
		// Bursts are injected; the nodes never emit continuously (that would clear them).
		for (int i = 0; i < 4; i++) {
			VFX_REQUIRE(instance->get_emitter_node(i) != nullptr);
			CHECK_FALSE(instance->get_emitter_node(i)->is_emitting());
		}
	};

	instance->play();
	instance->advance(0.1);
	check_counts(4, 1, 0);
	instance->advance(1.5);
	check_counts(10, 0, 3);
	// Wraps: the end of the cycle, then the start of the next.
	instance->advance(0.6);
	check_counts(4, 11, 0);
	CHECK(instance->get_time() == doctest::Approx(0.2));

	// One long frame from a fresh start is capped at the capacity.
	instance->restart();
	CHECK(instance->get_time() == 0);
	instance->advance(1.9);
	check_counts(10, 1, 3);

	// A zero-length step at the start fires the bursts at 0, once.
	instance->restart();
	instance->advance(0.0);
	check_counts(4, 1, 0);
	instance->advance(0.0);
	check_counts(0, 0, 0);
	// A step that ends exactly on a burst fires it; the next step does not fire it again.
	instance->advance(1.0);
	check_counts(8, 0, 3);
	instance->advance(0.5);
	check_counts(2, 0, 0);
	// Exactly onto the loop point: the burst at the duration and the next cycle's burst at 0.
	instance->advance(0.5);
	check_counts(4, 11, 0);
	CHECK(instance->get_time() == 0);
	instance->advance(0.25);
	check_counts(0, 0, 0);

	// A step over several cycles fires each burst once (those of the last cycle of the step),
	// still capped at the capacity.
	instance->restart();
	instance->advance(0.3);
	check_counts(4, 1, 0);
	instance->advance(6.3);
	check_counts(10, 11, 3);
	CHECK(instance->get_time() == doctest::Approx(0.6));
	CHECK(instance->is_playing());

	memdelete(instance);
}

TEST_CASE("[SceneTree][VFX] An emitter that never compiled spawns nothing") {
	MessageQueue::get_singleton()->flush();
	Ref<VFXSystem> system;
	system.instantiate();
	system->set_duration(1.0);
	system->set_loop(true);
	auto add_broken_block = [](const Ref<VFXEmitter> &p_emitter) {
		Ref<TestBlock> block = make_block();
		block->error_message = "boom";
		p_emitter->add_block(VFXBlock::STAGE_UPDATE, block);
	};
	Ref<VFXEmitter> rate = make_emitter(VFXEmitter::SPAWN_RATE);
	rate->set_rate(10.0);
	add_broken_block(rate);
	Ref<VFXEmitter> burst = make_emitter(VFXEmitter::SPAWN_BURST);
	burst->add_burst(0.5, 4);
	add_broken_block(burst);
	// A good source whose event target never compiled.
	Ref<VFXEmitter> source = make_emitter(VFXEmitter::SPAWN_RATE);
	Ref<VFXEmitter> target = make_emitter(VFXEmitter::SPAWN_EVENT);
	add_broken_block(target);
	system->add_emitter(rate);
	system->add_emitter(burst);
	system->add_emitter(source);
	system->add_emitter(target);
	source->set_event_target(3);

	// The renderer would run its default shader (white quads) for them: they stay idle.
	VFXInstance3D *instance = add_instance(system);
	VFX_REQUIRE(instance->get_emitter_node(3) != nullptr);
	VFX_REQUIRE(process_material(instance, 0).is_valid());
	CHECK(process_material(instance, 0)->get_shader().is_null());
	VFX_REQUIRE(process_material(instance, 1).is_valid());
	CHECK(process_material(instance, 1)->get_shader().is_null());
	VFX_REQUIRE(process_material(instance, 2).is_valid());
	CHECK(process_material(instance, 2)->get_shader().is_valid());
	VFX_REQUIRE(process_material(instance, 3).is_valid());
	CHECK(process_material(instance, 3)->get_shader().is_null());
	VFX_REQUIRE(instance->get_emitter_node(0) != nullptr);
	CHECK(instance->get_emitter_node(0)->get_amount_ratio() == 0);
	CHECK(sub_emitter_node(instance->get_emitter_node(2)) == nullptr);
	instance->play();
	instance->advance(0.6);
	VFX_REQUIRE(instance->get_emitter_node(0) != nullptr);
	CHECK_FALSE(instance->get_emitter_node(0)->is_emitting());
	CHECK(instance->get_last_burst_count(1) == 0);
	VFX_REQUIRE(instance->get_emitter_node(2) != nullptr);
	CHECK(instance->get_emitter_node(2)->is_emitting());
	CHECK(instance->is_playing());

	// Once they compile they spawn like any other emitter.
	rate->remove_block(VFXBlock::STAGE_UPDATE, 0);
	burst->remove_block(VFXBlock::STAGE_UPDATE, 0);
	target->remove_block(VFXBlock::STAGE_UPDATE, 0);
	VFX_REQUIRE(instance->get_emitter_node(0) != nullptr);
	CHECK_FALSE(instance->get_emitter_node(0)->is_emitting());
	MessageQueue::get_singleton()->flush();
	VFX_REQUIRE(process_material(instance, 0).is_valid());
	VFX_REQUIRE(process_material(instance, 0)->get_shader().is_valid());
	CHECK(process_material(instance, 0)->get_shader() == system->get_emitter_shader(0));
	VFX_REQUIRE(process_material(instance, 1).is_valid());
	CHECK(process_material(instance, 1)->get_shader().is_valid());
	VFX_REQUIRE(process_material(instance, 3).is_valid());
	CHECK(process_material(instance, 3)->get_shader().is_valid());
	VFX_REQUIRE(instance->get_emitter_node(0) != nullptr);
	CHECK(instance->get_emitter_node(0)->is_emitting());
	CHECK(instance->get_emitter_node(0)->get_amount_ratio() == doctest::Approx(10.0 / 256.0));
	CHECK(sub_emitter_node(instance->get_emitter_node(2)) == instance->get_emitter_node(3));
	// Past the loop point, then the burst at 0.5 of the new cycle.
	instance->advance(0.5);
	CHECK(instance->get_last_burst_count(1) == 0);
	instance->advance(0.5);
	CHECK(instance->get_last_burst_count(1) == 4);
	memdelete(instance);
}

TEST_CASE("[SceneTree][VFX] Finished and stop") {
	// A system that ends: `finished` comes once its last particles are dead.
	Ref<VFXSystem> system;
	system.instantiate();
	system->set_duration(1.0);
	Ref<VFXEmitter> a = make_emitter(VFXEmitter::SPAWN_RATE, 0.5);
	a->set_rate(10.0);
	system->add_emitter(a);
	VFXInstance3D *instance = add_instance(system);
	GPUParticles3D *node = instance->get_emitter_node(0);
	VFX_REQUIRE(node != nullptr);
	SIGNAL_WATCH(instance, "finished");

	instance->play();
	CHECK(instance->is_processing_internal());
	instance->advance(1.2);
	SIGNAL_CHECK_FALSE("finished");
	CHECK_FALSE(node->is_emitting());
	CHECK_FALSE(instance->is_playing());
	// Counting down the tail.
	CHECK(instance->is_processing_internal());
	instance->advance(0.4);
	SIGNAL_CHECK("finished", { {} });
	CHECK_FALSE(instance->is_playing());
	CHECK_FALSE(instance->is_processing_internal());
	instance->advance(1.0);
	SIGNAL_CHECK_FALSE("finished");

	// play() after the end starts over from 0.
	instance->play();
	CHECK(instance->is_playing());
	CHECK(instance->get_time() == 0);
	CHECK(node->is_emitting());
	CHECK(instance->is_processing_internal());
	instance->advance(0.5);
	CHECK(instance->get_time() == doctest::Approx(0.5));
	SIGNAL_CHECK_FALSE("finished");
	SIGNAL_UNWATCH(instance, "finished");
	memdelete(instance);

	// An endless system of steady emitters needs no processing once started; stop() waits for
	// the tail.
	Ref<VFXSystem> endless;
	endless.instantiate();
	Ref<VFXEmitter> b = make_emitter(VFXEmitter::SPAWN_RATE, 0.5);
	b->set_rate(10.0);
	endless->add_emitter(b);
	VFXInstance3D *other = add_instance(endless);
	GPUParticles3D *node_b = other->get_emitter_node(0);
	VFX_REQUIRE(node_b != nullptr);
	SIGNAL_WATCH(other, "finished");

	other->play();
	CHECK(node_b->is_emitting());
	CHECK_FALSE(other->is_processing_internal());
	other->advance(1.0);
	CHECK(other->is_playing());
	CHECK(node_b->is_emitting());
	other->stop();
	CHECK_FALSE(other->is_playing());
	CHECK_FALSE(node_b->is_emitting());
	CHECK(other->is_processing_internal());
	other->advance(0.4);
	SIGNAL_CHECK_FALSE("finished");
	other->advance(0.2);
	SIGNAL_CHECK("finished", { {} });
	CHECK_FALSE(other->is_processing_internal());
	// Stopping what does not play does nothing.
	other->stop();
	other->advance(1.0);
	SIGNAL_CHECK_FALSE("finished");

	// stop(true) clears the particles and finishes at once.
	other->play();
	other->advance(0.5);
	other->stop(true);
	SIGNAL_CHECK("finished", { {} });
	CHECK_FALSE(other->is_playing());
	CHECK_FALSE(node_b->is_emitting());
	CHECK_FALSE(other->is_processing_internal());
	other->advance(1.0);
	SIGNAL_CHECK_FALSE("finished");

	// The clock runs at the speed scale.
	other->set_speed_scale(2.0);
	other->play();
	other->advance(0.5);
	CHECK(other->get_time() == doctest::Approx(1.0));

	SIGNAL_UNWATCH(other, "finished");
	memdelete(other);
}

TEST_CASE("[SceneTree][VFX] Clearing the system ends the effect like stop(true)") {
	Ref<VFXSystem> system;
	system.instantiate();
	system->set_duration(1.0);
	Ref<VFXEmitter> emitter = make_emitter(VFXEmitter::SPAWN_RATE, 0.5);
	emitter->set_rate(10.0);
	system->add_emitter(emitter);
	VFXInstance3D *instance = add_instance(system);
	SIGNAL_WATCH(instance, "finished");

	// While playing.
	instance->play();
	instance->advance(0.2);
	VFX_REQUIRE(instance->is_playing());
	VFX_REQUIRE(instance->is_processing_internal());
	instance->set_system(Ref<VFXSystem>());
	CHECK_FALSE(instance->is_playing());
	CHECK_FALSE(instance->is_processing_internal());
	CHECK(internal_child_count(instance) == 0);
	SIGNAL_CHECK("finished", { {} });
	instance->advance(1.0);
	SIGNAL_CHECK_FALSE("finished");
	// A system assigned later does not start by itself.
	instance->set_system(system);
	CHECK_FALSE(instance->is_playing());
	VFX_REQUIRE(instance->get_emitter_node(0) != nullptr);
	CHECK_FALSE(instance->get_emitter_node(0)->is_emitting());
	CHECK_FALSE(instance->is_processing_internal());

	// While waiting for the tail.
	instance->play();
	instance->advance(0.2);
	instance->stop();
	VFX_REQUIRE(instance->is_processing_internal());
	SIGNAL_CHECK_FALSE("finished");
	instance->set_system(Ref<VFXSystem>());
	CHECK_FALSE(instance->is_processing_internal());
	SIGNAL_CHECK("finished", { {} });
	instance->advance(1.0);
	SIGNAL_CHECK_FALSE("finished");

	// Not running: nothing to finish.
	instance->set_system(system);
	instance->set_system(Ref<VFXSystem>());
	SIGNAL_CHECK_FALSE("finished");

	// Another system while playing plays from its start, as before.
	instance->set_system(system);
	instance->play();
	instance->advance(0.3);
	Ref<VFXSystem> other;
	other.instantiate();
	other->set_duration(1.0);
	Ref<VFXEmitter> other_emitter = make_emitter(VFXEmitter::SPAWN_RATE, 0.5);
	other_emitter->set_rate(10.0);
	other->add_emitter(other_emitter);
	instance->set_system(other);
	CHECK(instance->is_playing());
	CHECK(instance->get_time() == 0.0);
	SIGNAL_CHECK_FALSE("finished");

	SIGNAL_UNWATCH(instance, "finished");
	memdelete(instance);
}

TEST_CASE("[SceneTree][VFX] Endless systems finish when their emitters are done") {
	// The one-shot explosion with the defaults (durations 0): one burst at 0.
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> burst = make_emitter(VFXEmitter::SPAWN_BURST, 0.5);
	burst->add_burst(0.0, 5);
	system->add_emitter(burst);
	// An event target does not keep the effect alive on its own.
	Ref<VFXEmitter> event = make_emitter(VFXEmitter::SPAWN_EVENT, 0.25);
	system->add_emitter(event);
	VFXInstance3D *instance = add_instance(system);
	SIGNAL_WATCH(instance, "finished");

	instance->play();
	CHECK(instance->is_processing_internal());
	instance->advance(0.1);
	CHECK(instance->get_last_burst_count(0) == 5);
	CHECK_FALSE(instance->is_playing());
	CHECK(instance->is_processing_internal());
	SIGNAL_CHECK_FALSE("finished");
	instance->advance(0.3);
	SIGNAL_CHECK_FALSE("finished");
	instance->advance(0.2);
	SIGNAL_CHECK("finished", { {} });
	CHECK_FALSE(instance->is_processing_internal());
	instance->advance(1.0);
	SIGNAL_CHECK_FALSE("finished");
	SIGNAL_UNWATCH(instance, "finished");
	memdelete(instance);

	// A rate emitter with a duration of its own: finished after its window and its lifetime.
	Ref<VFXSystem> windowed;
	windowed.instantiate();
	// Loop with duration 0 is endless too.
	windowed->set_loop(true);
	Ref<VFXEmitter> rate = make_emitter(VFXEmitter::SPAWN_RATE, 0.5);
	rate->set_rate(10.0);
	rate->set_duration(1.0);
	windowed->add_emitter(rate);
	VFXInstance3D *other = add_instance(windowed);
	GPUParticles3D *node = other->get_emitter_node(0);
	VFX_REQUIRE(node != nullptr);
	SIGNAL_WATCH(other, "finished");

	other->play();
	other->advance(0.5);
	CHECK(other->is_playing());
	CHECK(node->is_emitting());
	CHECK(other->is_processing_internal());
	other->advance(0.6);
	CHECK_FALSE(other->is_playing());
	CHECK_FALSE(node->is_emitting());
	SIGNAL_CHECK_FALSE("finished");
	other->advance(0.3);
	SIGNAL_CHECK_FALSE("finished");
	other->advance(0.2);
	SIGNAL_CHECK("finished", { {} });
	CHECK_FALSE(other->is_processing_internal());

	// play() after that starts over from 0.
	other->play();
	CHECK(other->is_playing());
	CHECK(other->get_time() == 0);
	CHECK(node->is_emitting());

	// A rate window that never closes keeps the effect alive.
	rate->set_duration(0.0);
	other->advance(10.0);
	CHECK(other->is_playing());
	CHECK(node->is_emitting());
	CHECK_FALSE(other->is_processing_internal());
	other->advance(10.0);
	SIGNAL_CHECK_FALSE("finished");

	// Disabling it while playing leaves nothing to emit: the effect ends, and its last particles
	// still get their lifetime.
	rate->set_enabled(false);
	CHECK(other->is_processing_internal());
	other->advance(0.1);
	CHECK_FALSE(other->is_playing());
	SIGNAL_CHECK_FALSE("finished");
	other->advance(0.5);
	SIGNAL_CHECK("finished", { {} });

	SIGNAL_UNWATCH(other, "finished");
	memdelete(other);
}

TEST_CASE("[SceneTree][VFX] Timeline follows edits while playing") {
	Ref<VFXSystem> system;
	system.instantiate();
	Ref<VFXEmitter> a = make_emitter();
	system->add_emitter(a);
	VFXInstance3D *instance = add_instance(system);
	GPUParticles3D *node_a = instance->get_emitter_node(0);
	VFX_REQUIRE(node_a != nullptr);
	instance->play();
	instance->advance(1.0);
	CHECK(node_a->is_emitting());
	CHECK_FALSE(instance->is_processing_internal());

	// New emitters start in the state the timeline gives them.
	system->add_emitter(make_emitter());
	VFX_REQUIRE(instance->get_emitter_node(1) != nullptr);
	CHECK(instance->get_emitter_node(1)->is_emitting());
	Ref<VFXEmitter> late = make_emitter();
	late->set_start_delay(2.0);
	system->add_emitter(late);
	VFX_REQUIRE(instance->get_emitter_node(2) != nullptr);
	CHECK_FALSE(instance->get_emitter_node(2)->is_emitting());
	CHECK(instance->is_processing_internal());
	instance->advance(1.5);
	CHECK(instance->get_emitter_node(2)->is_emitting());
	CHECK_FALSE(instance->is_processing_internal());

	// A node whose emitter turns to bursts stops emitting continuously; disabling stops it too.
	a->set_spawn_mode(VFXEmitter::SPAWN_BURST);
	CHECK_FALSE(node_a->is_emitting());
	a->set_spawn_mode(VFXEmitter::SPAWN_RATE);
	CHECK(node_a->is_emitting());
	a->set_enabled(false);
	CHECK_FALSE(node_a->is_emitting());
	a->set_enabled(true);
	CHECK(node_a->is_emitting());

	// A burst added behind the clock does not fire; one ahead of it fires once.
	Ref<VFXEmitter> b = make_emitter(VFXEmitter::SPAWN_BURST);
	b->add_burst(1.0, 2);
	b->add_burst(4.0, 3);
	system->add_emitter(b);
	VFX_REQUIRE(instance->get_emitter_node(3) != nullptr);
	CHECK_FALSE(instance->get_emitter_node(3)->is_emitting());
	CHECK(instance->is_processing_internal());
	instance->advance(1.0);
	CHECK(instance->get_last_burst_count(3) == 0);
	instance->advance(1.0);
	CHECK(instance->get_last_burst_count(3) == 3);
	CHECK_FALSE(instance->is_processing_internal());
	instance->advance(1.0);
	CHECK(instance->get_last_burst_count(3) == 0);

	// Removing an emitter while playing keeps the other nodes and their state.
	GPUParticles3D *node_1 = instance->get_emitter_node(1);
	system->remove_emitter(0);
	VFX_REQUIRE(instance->get_emitter_node(2) != nullptr);
	CHECK(instance->get_emitter_node(0) == node_1);
	CHECK(node_1->is_emitting());
	instance->advance(1.0);
	CHECK(instance->get_last_burst_count(2) == 0);

	// restart() clears every node; only the rate emitters active at 0 emit again.
	instance->restart();
	VFX_REQUIRE(instance->get_emitter_node(0) != nullptr);
	CHECK(instance->get_emitter_node(0)->is_emitting());
	VFX_REQUIRE(instance->get_emitter_node(1) != nullptr);
	CHECK_FALSE(instance->get_emitter_node(1)->is_emitting());
	VFX_REQUIRE(instance->get_emitter_node(2) != nullptr);
	CHECK_FALSE(instance->get_emitter_node(2)->is_emitting());
	instance->stop(true);
	for (int i = 0; i < 3; i++) {
		VFX_REQUIRE(instance->get_emitter_node(i) != nullptr);
		CHECK_FALSE(instance->get_emitter_node(i)->is_emitting());
	}

	// Another system while playing starts over with it.
	instance->play();
	instance->advance(0.5);
	Ref<VFXSystem> other;
	other.instantiate();
	other->add_emitter(make_emitter());
	instance->set_system(other);
	CHECK(instance->is_playing());
	CHECK(instance->get_time() == 0);
	VFX_REQUIRE(instance->get_emitter_node(0) != nullptr);
	CHECK(instance->get_emitter_node(0)->is_emitting());

	memdelete(instance);
}

TEST_CASE("[SceneTree][VFX] Autoplay") {
	Ref<VFXSystem> system;
	system.instantiate();
	system->set_duration(1.0);
	system->add_emitter(make_emitter());

	VFXInstance3D *instance = memnew(VFXInstance3D);
	instance->set_system(system);
	CHECK(instance->is_autoplay());
	SceneTree::get_singleton()->get_root()->add_child(instance);
	CHECK(instance->is_playing());
	VFX_REQUIRE(instance->get_emitter_node(0) != nullptr);
	CHECK(instance->get_emitter_node(0)->is_emitting());
	// The tree drives the timeline.
	SceneTree::get_singleton()->process(0.25);
	CHECK(instance->get_time() == doctest::Approx(0.25));
	memdelete(instance);

	// In the editor an instance plays only when the VFX editor previews it.
	{
		// Restores the editor hint however the block is left.
		struct EditorHint {
			const bool was = Engine::get_singleton()->is_editor_hint();
			EditorHint() { Engine::get_singleton()->set_editor_hint(true); }
			~EditorHint() { Engine::get_singleton()->set_editor_hint(was); }
		} editor_hint;
		VFXInstance3D *edited = memnew(VFXInstance3D);
		edited->set_system(system);
		SceneTree::get_singleton()->get_root()->add_child(edited);
		CHECK_FALSE(edited->is_playing());
		VFX_REQUIRE(edited->get_emitter_node(0) != nullptr);
		CHECK_FALSE(edited->get_emitter_node(0)->is_emitting());
		memdelete(edited);
	}
	CHECK_FALSE(Engine::get_singleton()->is_editor_hint());

	VFXInstance3D *manual = memnew(VFXInstance3D);
	manual->set_autoplay(false);
	manual->set_system(system);
	SceneTree::get_singleton()->get_root()->add_child(manual);
	CHECK_FALSE(manual->is_playing());
	memdelete(manual);
}

static void check_same_value(const Variant &p_a, const Variant &p_b, const String &p_path, int p_depth);

// Every stored property of the two objects is the same, and so are those of the resources and
// arrays they hold.
static void check_same_stored_properties(const Object *p_a, const Object *p_b, const String &p_path, int p_depth = 0) {
	INFO(p_path);
	VFX_REQUIRE(p_a != nullptr);
	VFX_REQUIRE(p_b != nullptr);
	VFX_REQUIRE(p_depth < 8);
	CHECK(p_a->get_class() == p_b->get_class());
	List<PropertyInfo> list_a;
	p_a->get_property_list(&list_a);
	List<PropertyInfo> list_b;
	p_b->get_property_list(&list_b);
	PackedStringArray names_a;
	for (const PropertyInfo &info : list_a) {
		if (info.usage & PROPERTY_USAGE_STORAGE) {
			names_a.push_back(info.name);
		}
	}
	PackedStringArray names_b;
	for (const PropertyInfo &info : list_b) {
		if (info.usage & PROPERTY_USAGE_STORAGE) {
			names_b.push_back(info.name);
		}
	}
	CHECK(names_a == names_b);
	for (const String &name : names_a) {
		check_same_value(p_a->get(name), p_b->get(name), p_path + "/" + name, p_depth + 1);
	}
}

static void check_same_value(const Variant &p_a, const Variant &p_b, const String &p_path, int p_depth) {
	INFO(p_path);
	CHECK(p_a.get_type() == p_b.get_type());
	if (p_a.get_type() != p_b.get_type()) {
		return;
	}
	if (p_a.get_type() == Variant::OBJECT) {
		const Object *a = p_a.get_validated_object();
		const Object *b = p_b.get_validated_object();
		CHECK((a == nullptr) == (b == nullptr));
		if (a && b) {
			check_same_stored_properties(a, b, p_path, p_depth);
		}
	} else if (p_a.get_type() == Variant::ARRAY) {
		const Array a = p_a;
		const Array b = p_b;
		VFX_REQUIRE(a.size() == b.size());
		for (int i = 0; i < a.size(); i++) {
			check_same_value(a[i], b[i], p_path + "[" + itos(i) + "]", p_depth + 1);
		}
	} else {
		CHECK_MESSAGE(p_a == p_b, (p_a.stringify() + " != " + p_b.stringify()));
	}
}

TEST_CASE("[SceneTree][VFX] A system saved as .tres loads back the same") {
	Ref<VFXSystem> system;
	system.instantiate();
	system->set_duration(3.0);
	system->set_loop(true);
	system->add_parameter("speed", VFXSystem::PARAM_FLOAT, 4.0);
	system->add_parameter("tint", VFXSystem::PARAM_COLOR, Color(1, 0.5, 0.25));

	// Sparks: bursts, a bound velocity, a gradient, a curve and a billboard flipbook. Its events
	// spawn the smoke.
	Ref<VFXEmitter> sparks;
	sparks.instantiate();
	sparks->set_emitter_name("Sparks");
	sparks->set_capacity(64);
	sparks->set_lifetime(1.5);
	sparks->set_local_coords(true);
	sparks->set_start_delay(0.25);
	sparks->set_spawn_mode(VFXEmitter::SPAWN_BURST);
	sparks->add_burst(0.5, 8);
	sparks->add_burst(0.0, 20);
	Ref<VFXBlockPositionShape> shape;
	shape.instantiate();
	shape->set_shape(VFXBlockPositionShape::SHAPE_SPHERE);
	shape->set_radius(0.75);
	shape->set_surface_only(true);
	sparks->add_block(VFXBlock::STAGE_INIT, shape);
	Ref<VFXBlockVelocity> velocity;
	velocity.instantiate();
	velocity->set_mode(VFXBlockVelocity::MODE_CONE);
	velocity->set_direction(Vector3(0, 1, 0.5));
	velocity->set_spread_degrees(30.0);
	velocity->set_speed_min(2.0);
	velocity->bind_property("speed_max", "speed");
	sparks->add_block(VFXBlock::STAGE_INIT, velocity);
	Ref<Gradient> gradient;
	gradient.instantiate();
	gradient->set_color(0, Color(1, 0.8, 0.2));
	gradient->add_point(0.5, Color(1, 0.2, 0.1));
	Ref<VFXBlockColor> color;
	color.instantiate();
	color->set_gradient(gradient);
	sparks->add_block(VFXBlock::STAGE_INIT, color);
	Ref<VFXBlockForce> force;
	force.instantiate();
	force->set_force(Vector3(0, -9.8, 0));
	sparks->add_block(VFXBlock::STAGE_UPDATE, force);
	Ref<VFXBlockSizeOverLife> size_over_life;
	size_over_life.instantiate();
	size_over_life->set_curve(make_curve());
	sparks->add_block(VFXBlock::STAGE_UPDATE, size_over_life);
	Ref<VFXBlockCollide> collide;
	collide.instantiate();
	collide->set_response(VFXBlockCollide::RESPONSE_SLIDE);
	collide->set_enabled(false);
	sparks->add_block(VFXBlock::STAGE_UPDATE, collide);
	Ref<VFXOutputBillboard> billboard;
	billboard.instantiate();
	billboard->set_h_frames(4);
	billboard->set_v_frames(2);
	billboard->set_flipbook_fps(12.0);
	billboard->set_flipbook_loop(true);
	billboard->set_blend_mode(BaseMaterial3D::BLEND_MODE_ADD);
	billboard->set_unshaded(false);
	billboard->set_emission_multiplier(2.5);
	sparks->set_output(billboard);
	sparks->set_meta("_vfx_graph_position", Vector2(40, 80));
	system->add_emitter(sparks);

	Ref<VFXEmitter> smoke;
	smoke.instantiate();
	smoke->set_emitter_name("Smoke");
	smoke->set_spawn_mode(VFXEmitter::SPAWN_EVENT);
	smoke->set_lifetime(2.0);
	Ref<VFXBlockLifetime> lifetime;
	lifetime.instantiate();
	lifetime->set_min(1.0);
	lifetime->set_max(2.0);
	smoke->add_block(VFXBlock::STAGE_INIT, lifetime);
	Ref<VFXBlockColor> tint;
	tint.instantiate();
	tint->bind_property("color", "tint");
	smoke->add_block(VFXBlock::STAGE_INIT, tint);
	Ref<VFXBlockDrag> drag;
	drag.instantiate();
	drag->set_coefficient(0.5);
	smoke->add_block(VFXBlock::STAGE_UPDATE, drag);
	Ref<VFXOutputBillboard> smoke_output;
	smoke_output.instantiate();
	smoke->set_output(smoke_output);
	smoke->set_meta("_vfx_graph_position", Vector2(400, 80));
	system->add_emitter(smoke);

	sparks->set_event_target(1);
	sparks->set_event_trigger(VFXEmitter::EVENT_INTERVAL);
	sparks->set_event_count(2);
	sparks->set_event_interval(0.25);

	String code[2];
	for (int i = 0; i < 2; i++) {
		const VFXCompileResult result = VFXCompiler::compile(system, i);
		CHECK(result.errors.is_empty());
		CHECK(is_valid_shader(result.code));
		code[i] = result.code;
	}

	const String path = TestUtils::get_temp_path("vfx_round_trip.tres");
	const Error save_error = ResourceSaver::save(system, path);
	VFX_REQUIRE(save_error == OK);
	Ref<VFXSystem> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	VFX_REQUIRE(loaded.is_valid());
	CHECK(DirAccess::remove_absolute(path) == OK);
	CHECK(loaded != system);

	VFX_REQUIRE(loaded->get_emitter_count() == 2);
	CHECK(loaded->get_duration() == 3.0);
	CHECK(loaded->is_loop());
	VFX_REQUIRE(loaded->get_parameter_count() == 2);
	CHECK(loaded->get_parameter_name(0) == StringName("speed"));
	CHECK(loaded->get_parameter_type(0) == VFXSystem::PARAM_FLOAT);
	CHECK(loaded->get_parameter_default(0) == Variant(4.0));
	CHECK(loaded->get_parameter_name(1) == StringName("tint"));
	CHECK(loaded->get_parameter_default(1) == Variant(Color(1, 0.5, 0.25)));

	const Ref<VFXEmitter> loaded_sparks = loaded->get_emitter(0);
	const Ref<VFXEmitter> loaded_smoke = loaded->get_emitter(1);
	VFX_REQUIRE(loaded_sparks.is_valid());
	VFX_REQUIRE(loaded_smoke.is_valid());
	CHECK(loaded_sparks != sparks);
	CHECK(loaded_sparks->get_emitter_name() == "Sparks");
	CHECK(loaded_sparks->get_spawn_mode() == VFXEmitter::SPAWN_BURST);
	// Bursts keep their list order.
	CHECK(loaded_sparks->get_bursts() == sparks->get_bursts());
	VFX_REQUIRE(loaded_sparks->get_burst_count() == 2);
	CHECK(loaded_sparks->get_burst_time(0) == 0.0);
	CHECK(loaded_sparks->get_burst_amount(0) == 20);
	CHECK(loaded_sparks->get_event_target() == 1);
	CHECK(loaded_sparks->get_event_trigger() == VFXEmitter::EVENT_INTERVAL);
	CHECK(loaded_sparks->get_event_count() == 2);
	CHECK(loaded_sparks->get_event_interval() == 0.25);
	CHECK(loaded_sparks->get_meta("_vfx_graph_position", Variant()) == Variant(Vector2(40, 80)));
	CHECK(loaded_smoke->get_meta("_vfx_graph_position", Variant()) == Variant(Vector2(400, 80)));
	VFX_REQUIRE(loaded_sparks->get_blocks(VFXBlock::STAGE_INIT).size() == 3);
	VFX_REQUIRE(loaded_sparks->get_blocks(VFXBlock::STAGE_UPDATE).size() == 3);
	VFX_REQUIRE(loaded_smoke->get_blocks(VFXBlock::STAGE_INIT).size() == 2);
	const Ref<VFXBlockVelocity> loaded_velocity = loaded_sparks->get_blocks(VFXBlock::STAGE_INIT)[1];
	VFX_REQUIRE(loaded_velocity.is_valid());
	CHECK(loaded_velocity->get_binding("speed_max") == StringName("speed"));
	CHECK(loaded_velocity->get_bindings() == velocity->get_bindings());
	const Ref<VFXBlockColor> loaded_tint = loaded_smoke->get_blocks(VFXBlock::STAGE_INIT)[1];
	VFX_REQUIRE(loaded_tint.is_valid());
	CHECK(loaded_tint->get_binding("color") == StringName("tint"));
	const Ref<VFXBlockColor> loaded_color = loaded_sparks->get_blocks(VFXBlock::STAGE_INIT)[2];
	VFX_REQUIRE(loaded_color.is_valid());
	VFX_REQUIRE(loaded_color->get_gradient().is_valid());
	CHECK(loaded_color->get_gradient() != gradient);
	CHECK(loaded_color->get_gradient()->get_point_count() == 3);
	const Ref<VFXBlockSizeOverLife> loaded_size = loaded_sparks->get_blocks(VFXBlock::STAGE_UPDATE)[1];
	VFX_REQUIRE(loaded_size.is_valid());
	VFX_REQUIRE(loaded_size->get_curve().is_valid());
	CHECK(loaded_size->get_curve()->get_point_count() == 2);
	CHECK_FALSE(loaded_sparks->get_blocks(VFXBlock::STAGE_UPDATE)[2]->is_enabled());
	const Ref<VFXOutputBillboard> loaded_billboard = loaded_sparks->get_output();
	VFX_REQUIRE(loaded_billboard.is_valid());
	CHECK(loaded_billboard->get_flipbook_fps() == 12.0);
	CHECK(loaded_billboard->get_blend_mode() == BaseMaterial3D::BLEND_MODE_ADD);

	// Everything else that is stored, down to the gradient and curve points.
	check_same_stored_properties(system.ptr(), loaded.ptr(), "system");

	// The loaded system compiles to the same code, byte for byte.
	for (int i = 0; i < 2; i++) {
		const VFXCompileResult result = VFXCompiler::compile(loaded, i);
		CHECK(result.errors.is_empty());
		CHECK(result.code == code[i]);
	}
	// The deferred compiles of both systems.
	MessageQueue::get_singleton()->flush();
}

// The messages of the entries, in order.
static PackedStringArray entry_messages(const LocalVector<VFXCompileError> &p_entries) {
	PackedStringArray ret;
	for (const VFXCompileError &entry : p_entries) {
		ret.push_back(entry.message);
	}
	return ret;
}

static bool has_block_source(const VFXCompileError &p_entry, VFXBlock::Stage p_stage, int p_index, const Ref<VFXBlock> &p_block) {
	for (const VFXCompileError::Block &source : p_entry.blocks) {
		if (source.stage == p_stage && source.index == p_index && source.block == p_block->get_instance_id()) {
			return true;
		}
	}
	return false;
}

TEST_CASE("[SceneTree][VFX] Each error says which blocks, output or emitter it is about") {
	MessageQueue::get_singleton()->flush();
	Ref<VFXSystem> system;
	system.instantiate();
	system->add_parameter("flag", VFXSystem::PARAM_BOOL, false);
	Ref<VFXEmitter> emitter = make_emitter();
	// Blocks of the same name in Initialize and Update.
	Ref<TestBlock> init_block = make_block();
	Ref<TestBlock> update_block = make_block();
	Ref<TestBlock> second_update = make_block();
	Ref<TestBlock> disabled_block = make_block();
	init_block->write_velocity = true;
	update_block->write_velocity = true;
	emitter->add_block(VFXBlock::STAGE_INIT, init_block);
	emitter->add_block(VFXBlock::STAGE_UPDATE, update_block);
	emitter->add_block(VFXBlock::STAGE_UPDATE, second_update);
	emitter->add_block(VFXBlock::STAGE_UPDATE, disabled_block);
	system->add_emitter(emitter);
	system->add_emitter(make_emitter());

	const auto check_strings = [&](int p_index) -> LocalVector<VFXCompileError> {
		// The entries carry exactly the messages the string accessors return, in their order.
		LocalVector<VFXCompileError> entries = system->get_emitter_error_entries(p_index);
		CHECK(entry_messages(entries) == system->get_emitter_errors(p_index));
		CHECK(entry_messages(system->validate_emitter_entries(p_index)) == system->validate_emitter(p_index));
		const VFXCompileResult result = VFXCompiler::compile(system, p_index);
		CHECK(entry_messages(result.error_entries) == result.errors);
		return entries;
	};

	SUBCASE("A block's own error is about that block only") {
		update_block->error_message = "Broken.";
		const LocalVector<VFXCompileError> entries = check_strings(0);
		VFX_REQUIRE(entries.size() == 1);
		CHECK(entries[0].message == "Test Block: Broken.");
		CHECK(entries[0].source == VFXCompileError::SOURCE_BLOCKS);
		VFX_REQUIRE(entries[0].blocks.size() == 1);
		CHECK(has_block_source(entries[0], VFXBlock::STAGE_UPDATE, 0, update_block));
		// Not the block of the same name in Initialize.
		CHECK_FALSE(has_block_source(entries[0], VFXBlock::STAGE_INIT, 0, init_block));
	}

	SUBCASE("A missing parameter is about every enabled block bound to it") {
		init_block->bind_property("amount", "gone");
		second_update->bind_property("amount", "gone");
		disabled_block->bind_property("amount", "gone");
		disabled_block->set_enabled(false);
		const LocalVector<VFXCompileError> entries = check_strings(0);
		VFX_REQUIRE(entries.size() == 1);
		CHECK(entries[0].message == "Missing parameter: gone.");
		CHECK(entries[0].source == VFXCompileError::SOURCE_BLOCKS);
		CHECK(entries[0].blocks.size() == 2);
		CHECK(has_block_source(entries[0], VFXBlock::STAGE_INIT, 0, init_block));
		CHECK(has_block_source(entries[0], VFXBlock::STAGE_UPDATE, 1, second_update));
		CHECK_FALSE(has_block_source(entries[0], VFXBlock::STAGE_UPDATE, 0, update_block));
	}

	SUBCASE("A parameter of the wrong type is about the block bound to it") {
		update_block->bind_property("amount", "flag");
		const LocalVector<VFXCompileError> entries = check_strings(0);
		VFX_REQUIRE(entries.size() == 1);
		CHECK(entries[0].message == "Test Block: Parameter flag has the wrong type for amount.");
		CHECK(entries[0].source == VFXCompileError::SOURCE_BLOCKS);
		VFX_REQUIRE(entries[0].blocks.size() == 1);
		CHECK(has_block_source(entries[0], VFXBlock::STAGE_UPDATE, 0, update_block));
	}

	SUBCASE("Custom Code blamed for a shader error is that block, not its namesake") {
		Ref<VFXBlockCustomCode> good;
		good.instantiate();
		good->set_code("VELOCITY.x += 1.0;");
		Ref<VFXBlockCustomCode> bad;
		bad.instantiate();
		bad->set_code("VELOCITY.x += ;");
		emitter->add_block(VFXBlock::STAGE_INIT, good);
		emitter->add_block(VFXBlock::STAGE_UPDATE, bad);
		const LocalVector<VFXCompileError> entries = check_strings(0);
		VFX_REQUIRE(entries.size() == 1);
		CHECK(entries[0].message.begins_with(good->get_block_name() + ": "));
		CHECK(entries[0].source == VFXCompileError::SOURCE_BLOCKS);
		VFX_REQUIRE(entries[0].blocks.size() == 1);
		CHECK(has_block_source(entries[0], VFXBlock::STAGE_UPDATE, 3, bad));
	}

	SUBCASE("The output and the emitter as a whole") {
		emitter->set_output(Ref<VFXOutput>());
		emitter->set_event_target(5);
		const LocalVector<VFXCompileError> entries = check_strings(0);
		VFX_REQUIRE(entries.size() == 2);
		CHECK(entries[0].message == "Event target is out of range.");
		CHECK(entries[0].source == VFXCompileError::SOURCE_EMITTER);
		CHECK(entries[0].blocks.is_empty());
		CHECK(entries[1].message == "Emitter has no output.");
		CHECK(entries[1].source == VFXCompileError::SOURCE_OUTPUT);
		CHECK(entries[1].blocks.is_empty());
	}

	SUBCASE("The room for custom attributes is the emitter's") {
		Ref<VFXBlockSetAttribute> wide;
		wide.instantiate();
		wide->set_attribute_name("wide");
		wide->set_type(VFXBlockSetAttribute::TYPE_VECTOR4);
		emitter->add_block(VFXBlock::STAGE_INIT, wide);
		for (int i = 0; i < 6; i++) {
			Ref<VFXBlockSetAttribute> more;
			more.instantiate();
			more->set_attribute_name(vformat("more_%d", i));
			more->set_type(VFXBlockSetAttribute::TYPE_VECTOR4);
			emitter->add_block(VFXBlock::STAGE_INIT, more);
		}
		const LocalVector<VFXCompileError> entries = check_strings(0);
		VFX_REQUIRE(entries.size() == 1);
		CHECK(entries[0].message == "Custom attributes exceed 24 floats.");
		CHECK(entries[0].source == VFXCompileError::SOURCE_EMITTER);
	}

	SUBCASE("No errors") {
		CHECK(check_strings(0).is_empty());
		CHECK(check_strings(1).is_empty());
	}
	MessageQueue::get_singleton()->flush();
}

// Records the order of an instance's `finished` and `system_changed` and what the instance has
// as its system at `system_changed`.
class SystemChangedProbe : public Object {
	GDCLASS(SystemChangedProbe, Object);

public:
	VFXInstance3D *instance = nullptr;
	LocalVector<String> events;
	LocalVector<Ref<VFXSystem>> systems;

	void finished() { events.push_back("finished"); }
	void system_changed() {
		events.push_back("system_changed");
		systems.push_back(instance->get_system());
	}
};

TEST_CASE("[SceneTree][VFX] system_changed comes with every assignment of the system") {
	Ref<VFXSystem> system_a;
	system_a.instantiate();
	Ref<VFXEmitter> emitter = make_emitter(VFXEmitter::SPAWN_RATE, 0.5);
	emitter->set_rate(10.0);
	system_a->add_emitter(emitter);
	Ref<VFXSystem> system_b;
	system_b.instantiate();
	VFXInstance3D *instance = add_instance(Ref<VFXSystem>());
	SystemChangedProbe *probe = memnew(SystemChangedProbe);
	probe->instance = instance;
	instance->connect("finished", callable_mp(probe, &SystemChangedProbe::finished));
	instance->connect("system_changed", callable_mp(probe, &SystemChangedProbe::system_changed));

	instance->set_system(system_a);
	// The same system again is no change.
	instance->set_system(system_a);
	instance->set_system(system_b);
	CHECK(probe->events.size() == 2);
	VFX_REQUIRE(probe->systems.size() == 2);
	CHECK(probe->systems[0] == system_a);
	CHECK(probe->systems[1] == system_b);
	// Edits of the system are not assignments.
	system_b->set_duration(2.0);
	CHECK(probe->events.size() == 2);

	// A, then null, then A within a frame: every step is reported. Clearing a playing effect ends
	// it, and `finished` comes before `system_changed`.
	instance->set_system(system_a);
	instance->play();
	probe->events.clear();
	probe->systems.clear();
	instance->set_system(Ref<VFXSystem>());
	instance->set_system(system_a);
	VFX_REQUIRE(probe->events.size() == 3);
	CHECK(probe->events[0] == "finished");
	CHECK(probe->events[1] == "system_changed");
	CHECK(probe->events[2] == "system_changed");
	VFX_REQUIRE(probe->systems.size() == 2);
	CHECK(probe->systems[0].is_null());
	CHECK(probe->systems[1] == system_a);
	memdelete(instance);
	memdelete(probe);
	MessageQueue::get_singleton()->flush();
}

#ifdef TOOLS_ENABLED
static LocalVector<ObjectID> pruned_instances;

static void record_pruned(VFXInstance3D *p_instance) {
	pruned_instances.push_back(p_instance->get_instance_id());
}

TEST_CASE("[SceneTree][VFX] The editor hears of overrides an edit of the system drops or converts") {
	Ref<VFXSystem> system;
	system.instantiate();
	system->add_parameter("lift", VFXSystem::PARAM_FLOAT, 0.0);
	system->add_parameter("count", VFXSystem::PARAM_FLOAT, 0.0);
	system->add_parameter("tint", VFXSystem::PARAM_COLOR, Color(1, 1, 1));
	system->add_emitter(make_emitter());
	VFXInstance3D *instance = add_instance(system);
	VFXInstance3D *plain = add_instance(system);
	instance->set_parameter("lift", 2.0);
	instance->set_parameter("count", 2.5);
	pruned_instances.clear();
	VFXInstance3D::overrides_pruned_callback = &record_pruned;
	// Also on an early return (a failed VFX_REQUIRE): the static hook must not outlive the test,
	// nor the instances stay in the tree.
	struct Cleanup {
		VFXInstance3D *instance = nullptr;
		VFXInstance3D *plain = nullptr;
		~Cleanup() {
			VFXInstance3D::overrides_pruned_callback = nullptr;
			pruned_instances.clear();
			memdelete(instance);
			memdelete(plain);
			MessageQueue::get_singleton()->flush();
		}
	} cleanup;
	cleanup.instance = instance;
	cleanup.plain = plain;

	// Edits that leave the overrides as they are.
	system->set_parameter_default("lift", 1.0);
	system->add_parameter("other", VFXSystem::PARAM_FLOAT, 0.0);
	system->set_parameter_type("tint", VFXSystem::PARAM_VECTOR3);
	system->move_parameter(0, 1);
	CHECK(pruned_instances.is_empty());

	// Retyped: the override is converted (2.5 becomes 2).
	system->set_parameter_type("count", VFXSystem::PARAM_INT);
	VFX_REQUIRE(pruned_instances.size() == 1);
	CHECK(pruned_instances[0] == instance->get_instance_id());
	CHECK(instance->get_parameter("count") == Variant(2));

	// Removed: the override is dropped. The instance without overrides is never reported.
	pruned_instances.clear();
	system->remove_parameter("lift");
	VFX_REQUIRE(pruned_instances.size() == 1);
	CHECK(pruned_instances[0] == instance->get_instance_id());
	CHECK_FALSE(instance->property_can_revert("parameters/lift"));

	// Renamed: the override of the old name is dropped.
	pruned_instances.clear();
	system->rename_parameter("count", "amount");
	CHECK(pruned_instances.size() == 1);
	pruned_instances.clear();
	system->set_duration(1.0);
	CHECK(pruned_instances.is_empty());
}
#endif

} // namespace TestVFX

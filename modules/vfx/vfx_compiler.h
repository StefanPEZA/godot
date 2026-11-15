/**************************************************************************/
/*  vfx_compiler.h                                                        */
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

#include "core/object/object_id.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/variant/variant.h"
#include "scene/resources/texture.h"

class VFXEmitter;
class VFXSystem;

// What blocks and outputs write their particle-shader code through. It turns block properties
// into literals or parameter uniforms, packs custom attributes into the USERDATA slots, hands
// out random numbers and unique locals, and collects errors. One builder compiles one emitter.
class VFXCodeBuilder {
	friend class VFXCompiler;

public:
	static constexpr int USERDATA_SLOTS = 6;
	static constexpr int SLOT_FLOATS = 4;
	// The float custom attribute in which an emitter with an on-collision event remembers whether
	// the particle was in contact last frame. Reserved: no block may declare it.
	static constexpr const char *WAS_COLLIDING = "was_colliding";

private:
	struct Attribute {
		StringName name;
		Variant::Type type = Variant::FLOAT;
		String storage;
	};

	struct Function {
		String name;
		String source;
	};

	// Lines of user-written code inside a block's code, counted from the start of that code.
	struct UserCode {
		int line = 0; // 0-based
		int line_count = 0;
		String block_name;
		const VFXBlock *block = nullptr;
		VFXBlock::Stage stage = VFXBlock::STAGE_INIT;
	};

	struct TextureUniform {
		Ref<Texture2D> texture;
		String name;
		String hint;
	};

	const VFXSystem *system = nullptr;
	const VFXEmitter *emitter = nullptr;
	const VFXBlock *block = nullptr;
	VFXBlock::Stage stage = VFXBlock::STAGE_INIT;

	LocalVector<Attribute> attributes; // Custom attributes, in declaration order.
	int slot_used[USERDATA_SLOTS] = {};
	bool attributes_overflow = false;

	LocalVector<bool> parameter_used; // By system parameter index.
	LocalVector<TextureUniform> texture_uniforms; // In order of first use.
	int local_count = 0;
	bool random_used[2] = {};

	LocalVector<Function> functions; // Global helper functions, in order of first use.
	String code; // Code written since the last _take_code().
	LocalVector<UserCode> user_code_ranges; // Of the code written since the last _take_code().
	PackedStringArray errors;
	// What each of `errors` is about: the block (null for the emitter) and the stage it was
	// generated for.
	struct ErrorSource {
		const VFXBlock *block = nullptr;
		VFXBlock::Stage stage = VFXBlock::STAGE_INIT;
	};
	LocalVector<ErrorSource> error_sources;

	void _add_error(const String &p_message, const VFXBlock *p_block = nullptr);
	bool _find_property(const VFXBlock *p_block, const StringName &p_property, PropertyInfo &r_info) const;
	// The system parameter the property is bound to, or -1 (also when the parameter is missing,
	// which validation reports).
	int _bound_parameter(const VFXBlock *p_block, const StringName &p_property) const;
	String _parameter_uniform(int p_index);
	// Marks used every parameter whose uniform `p_<name>` is a whole identifier of the code.
	void _use_parameters_named_in(const String &p_code);

	// Used by VFXCompiler to drive the generation.
	void _set_stage(VFXBlock::Stage p_stage) { stage = p_stage; }
	void _set_block(const VFXBlock *p_block) { block = p_block; }
	String _take_code();
	LocalVector<UserCode> _take_user_code_ranges();
	String _functions() const;
	String _uniforms() const;
	bool _uses_random(VFXBlock::Stage p_stage) const;
	LocalVector<int> _used_slots() const;

public:
	// Either may be null (an empty parameter list / no emitter); `size` is declared right away.
	VFXCodeBuilder(const VFXSystem *p_system, const VFXEmitter *p_emitter);

	// GLSL expression for a block property: a literal for a constant, "p_<parameter>" when bound.
	// Whole floats keep a decimal point ("2.0"), negative numbers are parenthesized and colours
	// are converted to linear, like the `source_color` uniform of a bound colour.
	String value(const VFXBlock *p_block, const StringName &p_property);
	// Declares a sampler2D uniform holding p_texture (or the bound parameter) and returns its name.
	String texture(const VFXBlock *p_block, const StringName &p_property, const Ref<Texture2D> &p_texture);
	// FLOAT, VECTOR2, VECTOR3, VECTOR4; idempotent. Custom attributes are packed first-fit into
	// USERDATA1..6 in declaration order, a value never straddling two slots.
	void declare_attribute(const StringName &p_name, Variant::Type p_type);
	// Whether the name is a fixed attribute or has been declared.
	bool has_attribute(const StringName &p_name) const;
	// Lvalue expression of a fixed or declared attribute.
	String attribute(const StringName &p_name) const;
	// New float expression in [0, 1); each evaluation advances the per-particle seed.
	String random();
	// Declares a unique local of the GLSL type in the current code and returns its name.
	String local(const String &p_glsl_type, const String &p_hint);
	// Appends to the current stage body. Multi-line code is indented line by line.
	void line(const String &p_code);
	// Like line(), for code the user wrote (Custom Code). The compiler remembers where it sits so
	// a shader error inside it can be reported against the block, with a line of the block's code.
	// Every system parameter whose uniform `p_<name>` appears in it as a whole identifier is
	// declared, like a bound one, so the code can read parameters.
	void user_code(const String &p_code);
	// Adds a global function to the shader, once per name (the first source wins). Helpers that
	// several blocks share, such as a noise function, go here.
	void add_function(const String &p_name, const String &p_source);
	// Prefixed with the current block's get_block_name().
	void error(const String &p_message);
	VFXBlock::Stage get_stage() const { return stage; }
	const VFXEmitter *get_emitter() const { return emitter; }
	const PackedStringArray &get_errors() const { return errors; }
};

// An error of an emitter with what it is about, so an editor can show it where it belongs: on
// the blocks that cause it (by stage and index, and by identity), on the output, or on the
// emitter as a whole.
struct VFXCompileError {
	enum Source {
		// The emitter as a whole: its event links and spawn mode, the room for custom attributes,
		// the generated shader as a whole.
		SOURCE_EMITTER,
		// The blocks listed in `blocks`.
		SOURCE_BLOCKS,
		// The output, or the lack of one.
		SOURCE_OUTPUT,
	};
	struct Block {
		VFXBlock::Stage stage = VFXBlock::STAGE_INIT;
		int index = -1; // In the emitter's block list of the stage.
		ObjectID block;
	};

	String message;
	Source source = SOURCE_EMITTER;
	// For SOURCE_BLOCKS: every block the message is about (a missing parameter can be bound by
	// several), in stage order and then list order.
	LocalVector<Block> blocks;
};

struct VFXCompileResult {
	String code;
	PackedStringArray errors; // Validation messages first, then the generation errors.
	// The same errors (one per message, in the same order) with their sources.
	LocalVector<VFXCompileError> error_entries;
	LocalVector<StringName> used_parameters; // In system parameter order.
	HashMap<StringName, Ref<Texture2D>> textures; // Uniform name -> constant texture.
};

// Turns one emitter of a system into particle-shader source. A pure function of the emitter and
// the system's parameter list and emitter indices: the same input gives byte-identical source.
class VFXCompiler {
	// The enabled blocks of one stage, each in its own scope headed by its name.
	// `r_user_code` receives the user-written ranges of the whole returned text (line 0-based).
	static String _generate_blocks(VFXCodeBuilder &p_builder, const VFXEmitter *p_emitter, VFXBlock::Stage p_stage, LocalVector<VFXCodeBuilder::UserCode> &r_user_code);

public:
	static VFXCompileResult compile(const Ref<VFXSystem> &p_system, int p_emitter);
	static VFXCompileResult compile_emitter(const VFXSystem *p_system, int p_emitter);
	// Parses particle-shader source with the engine's shader language. On failure, r_error and
	// r_line (1-based) describe the first error.
	static Error validate_source(const String &p_code, String *r_error, int *r_line);
};

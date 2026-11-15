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
#include "vfx_operator.h"

#include "core/object/object_id.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/variant/variant.h"
#include "scene/resources/texture.h"

class VFXEmitter;
class VFXSystem;

// An operator constant that a shader reads, as the uniform `o<id>_<port>`.
struct VFXUsedConstant {
	String uniform;
	int operator_id = -1;
	StringName port;
	VFXOperator::PortType type = VFXOperator::PORT_FLOAT; // As compiled.
	// The constant at compile time. VFXSystem keeps the one of its cached result up to date with
	// later edits while the operator is in the emitter.
	Vector4 value;
};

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
	// What each of `errors` is about: the operators (ids in the emitter) when there are any, else
	// the block (null for the emitter) and the stage it was generated for.
	struct ErrorSource {
		const VFXBlock *block = nullptr;
		VFXBlock::Stage stage = VFXBlock::STAGE_INIT;
		LocalVector<int> operators;
		// A cycle of `operators`, which can be entered at any of them.
		bool cycle = false;
	};
	LocalVector<ErrorSource> error_sources;

	// The operator-constant uniforms, in order of first use.
	LocalVector<VFXUsedConstant> constants;

	// The operator graph behind a linked property is walked by value(), one call at a time.
	// What reads a link: a block property or an operator input.
	struct LinkReader {
		String name; // "<Block>: <property>" or "<Op>: Input <port>", how errors start.
		const VFXBlock *block = nullptr; // The block of a property.
		int operator_id = -1; // The operator of an input.
	};
	// An operator generated during the current value() call, so it is generated only once however
	// many of its consumers read it.
	struct Expansion {
		int operator_id = -1;
		bool failed = false; // It could not be generated: its outputs read as zeros.
		LocalVector<String> outputs; // One expression per output port, in port order.
	};
	LocalVector<Expansion> expansions;
	LocalVector<int> expanding; // The operators whose inputs are being expanded, outermost first.
	// The property the current walk is for.
	const VFXBlock *link_block = nullptr;
	StringName link_property;
	// The operator being generated, if any.
	const VFXOperator *generating = nullptr;
	int generating_id = -1;

	// Each error is added once: the same message about the same sources is not repeated.
	void _add_error(const String &p_message, const VFXBlock *p_block = nullptr, const LocalVector<int> &p_operators = LocalVector<int>());
	void _reader_error(const LinkReader &p_reader, const String &p_message);
	bool _find_property(const VFXBlock *p_block, const StringName &p_property, PropertyInfo &r_info) const;
	// The system parameter the property is bound to, or -1 (also when the parameter is missing,
	// which validation reports).
	int _bound_parameter(const VFXBlock *p_block, const StringName &p_property) const;
	String _parameter_uniform(int p_index);
	// The expression of output `p_output` of operator `p_operator`, expanded and converted to
	// `p_type`; a zero of `p_type` after an error.
	String _link_value(const LinkReader &p_reader, int p_operator, const StringName &p_output, VFXOperator::PortType p_type);
	// Generates the operator (its inputs first) unless this value() call already has. Returns its
	// index in `expansions`, or -1 when it is part of a cycle.
	int _expand_operator(int p_operator);
	String _constant_uniform(int p_operator, const VFXOperator::Port &p_port, const Vector4 &p_value);
	// Converts an expression between port types: the same type, a Float to any other, a Vector4 to
	// a Color and back. Returns false for any other pair.
	static bool _convert(const String &p_value, VFXOperator::PortType p_from, VFXOperator::PortType p_to, String &r_value);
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
	// A property linked to an operator output (a link wins over a binding) is the operator graph
	// behind it, generated into the current code, depth first in port order: each operator once
	// per call, each of its outputs that is not already a plain identifier kept in a local, an
	// unlinked input the uniform `o<id>_<port>`. The graph's errors are reported on
	// the block or on the operators they are about.
	String value(const VFXBlock *p_block, const StringName &p_property);
	// Declares a sampler2D uniform holding p_texture (or the bound parameter) and returns its name.
	// A link on the property is an error: operators sample textures themselves.
	String texture(const VFXBlock *p_block, const StringName &p_property, const Ref<Texture2D> &p_texture);
	// Declares a sampler2D uniform holding p_texture, once per texture, and returns its name
	// ("t_<n>"). A lookup table (a baked curve or gradient) does not repeat.
	String texture_uniform(const Ref<Texture2D> &p_texture, bool p_lookup_table);
	// The uniform "p_<name>" of a system parameter, marking it used. A missing parameter is an
	// error (on the operator being generated) and gives "".
	String parameter_uniform(const StringName &p_name);
	// FLOAT, VECTOR2, VECTOR3, VECTOR4; idempotent. Custom attributes are packed first-fit into
	// USERDATA1..6 in declaration order, a value never straddling two slots.
	void declare_attribute(const StringName &p_name, Variant::Type p_type);
	// Whether the name is a fixed attribute or has been declared.
	bool has_attribute(const StringName &p_name) const;
	// Lvalue expression of a fixed or declared attribute.
	String attribute(const StringName &p_name) const;
	// New float expression in [0, 1); each evaluation advances the per-particle seed.
	String random();
	// A float (one component) or a vector of 2 to 4 floats in [0, 1) that belongs to the particle
	// and the operator being generated: the same in Initialize and Update, and wherever the
	// operator is read, and independent of random(). Each component has its own salt, a hash of
	// the operator's id and the component's index.
	String particle_random(int p_components);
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
	// Prefixed with the get_operator_name() of the operator being generated and about it, else
	// prefixed with the current block's get_block_name().
	void error(const String &p_message);
	VFXBlock::Stage get_stage() const { return stage; }
	const VFXSystem *get_system() const { return system; }
	const VFXEmitter *get_emitter() const { return emitter; }
	// The id of the operator being generated, else -1.
	int get_operator_id() const { return generating_id; }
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
		// The operators listed in `operators`.
		SOURCE_OPERATORS,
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
	// For SOURCE_OPERATORS: the ids (in the emitter) of every operator the message is about, in
	// the order the compiler reached them.
	LocalVector<int> operators;
};

struct VFXCompileResult {
	String code;
	PackedStringArray errors; // Validation messages first, then the generation errors.
	// The same errors (one per message, in the same order) with their sources.
	LocalVector<VFXCompileError> error_entries;
	LocalVector<StringName> used_parameters; // In system parameter order.
	HashMap<StringName, Ref<Texture2D>> textures; // Uniform name -> constant texture.
	LocalVector<VFXUsedConstant> constants; // The operator-constant uniforms, in declaration order.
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

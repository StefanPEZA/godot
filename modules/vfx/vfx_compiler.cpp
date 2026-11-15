/**************************************************************************/
/*  vfx_compiler.cpp                                                      */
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

#include "vfx_compiler.h"

#include "vfx_block_utils.h"
#include "vfx_emitter.h"
#include "vfx_system.h"

#include "core/templates/hashfuncs.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/shader_language.h"
#include "servers/rendering/shader_types.h"

namespace {

const char *const SWIZZLE = "xyzw";

// Shared by start() and process(): a 32-bit integer hash and a [0, 1) random number that
// advances the seed it is given.
const char *const RANDOM_FUNCTIONS =
		"uint vfx_hash(uint p_x) {\n"
		"\tuint x = ((p_x >> uint(16)) ^ p_x) * uint(73244475);\n"
		"\tx = ((x >> uint(16)) ^ x) * uint(73244475);\n"
		"\treturn (x >> uint(16)) ^ x;\n"
		"}\n"
		"\n"
		"float vfx_random(inout uint r_seed) {\n"
		"\tr_seed = vfx_hash(r_seed);\n"
		"\treturn float(r_seed % uint(16777216)) / 16777216.0;\n"
		"}\n";

// A [0, 1) number of a particle that does not depend on the seed the blocks advance: the particle's
// number and the system's seed, mixed with a salt per operator and component.
const char *const PARTICLE_RANDOM_FUNCTION =
		"float vfx_particle_random(uint p_number, uint p_seed, uint p_salt) {\n"
		"\treturn float(vfx_hash(vfx_hash(p_number + p_seed) ^ p_salt) % uint(16777216)) / 16777216.0;\n"
		"}\n";

const char *const EVENT_CALL = "emit_subparticle(TRANSFORM, VELOCITY, COLOR, CUSTOM, FLAG_EMIT_POSITION | FLAG_EMIT_VELOCITY | FLAG_EMIT_COLOR);";
// Up to this many event particles are separate calls; more are a loop, so the size of the shader
// does not grow with the count.
constexpr int MAX_UNROLLED_EVENTS = 4;

// The event calls of an emitter, each line indented by `p_indent`.
String event_calls(int p_count, const String &p_indent) {
	if (p_count > MAX_UNROLLED_EVENTS) {
		return p_indent + "for (int vfx_event = 0; vfx_event < " + itos(p_count) + "; vfx_event++) {\n" + p_indent + "\t" + EVENT_CALL + "\n" + p_indent + "}\n";
	}
	String ret;
	for (int i = 0; i < p_count; i++) {
		ret += p_indent + EVENT_CALL + "\n";
	}
	return ret;
}

using VFXBlockUtils::float_literal;

// Negative scalars are parenthesized so they can follow any operator.
String scalar_literal(const String &p_literal) {
	return p_literal.begins_with("-") ? "(" + p_literal + ")" : p_literal;
}

String vector_literal(const char *p_type, const real_t *p_components, int p_count) {
	String ret = String(p_type) + "(";
	for (int i = 0; i < p_count; i++) {
		if (i > 0) {
			ret += ", ";
		}
		ret += float_literal(p_components[i]);
	}
	return ret + ")";
}

// The Variant type of a property that a parameter of this type can be bound to, or NIL.
Variant::Type parameter_value_type(VFXSystem::ParameterType p_type) {
	switch (p_type) {
		case VFXSystem::PARAM_FLOAT:
			return Variant::FLOAT;
		case VFXSystem::PARAM_INT:
			return Variant::INT;
		case VFXSystem::PARAM_BOOL:
			return Variant::BOOL;
		case VFXSystem::PARAM_VECTOR2:
			return Variant::VECTOR2;
		case VFXSystem::PARAM_VECTOR3:
			return Variant::VECTOR3;
		case VFXSystem::PARAM_COLOR:
			return Variant::COLOR;
		default:
			return Variant::NIL;
	}
}

// Curves and gradients are baked into lookup textures that must not wrap around.
String sampler_hint(VFXSystem::ParameterType p_type) {
	return (p_type == VFXSystem::PARAM_CURVE || p_type == VFXSystem::PARAM_GRADIENT) ? " : repeat_disable" : "";
}

// The fixed attributes and where they live. Returns false for any other name.
bool fixed_attribute(const StringName &p_name, Variant::Type &r_type, String &r_storage) {
	static const struct {
		const char *name;
		Variant::Type type;
		const char *storage;
	} fixed[] = {
		{ "position", Variant::VECTOR3, "TRANSFORM[3].xyz" },
		{ "velocity", Variant::VECTOR3, "VELOCITY" },
		{ "color", Variant::VECTOR4, "COLOR" },
		{ "angle", Variant::FLOAT, "CUSTOM.x" },
		{ "age", Variant::FLOAT, "CUSTOM.y" },
		{ "anim", Variant::FLOAT, "CUSTOM.z" },
		{ "lifetime", Variant::FLOAT, "CUSTOM.w" },
	};
	for (const auto &attribute : fixed) {
		if (p_name == StringName(attribute.name)) {
			r_type = attribute.type;
			r_storage = attribute.storage;
			return true;
		}
	}
	return false;
}

int attribute_floats(Variant::Type p_type) {
	switch (p_type) {
		case Variant::FLOAT:
			return 1;
		case Variant::VECTOR2:
			return 2;
		case Variant::VECTOR3:
			return 3;
		case Variant::VECTOR4:
			return 4;
		default:
			return 0;
	}
}

String zero_literal(Variant::Type p_type) {
	switch (p_type) {
		case Variant::VECTOR2:
			return "vec2(0.0)";
		case Variant::VECTOR3:
			return "vec3(0.0)";
		case Variant::VECTOR4:
			return "vec4(0.0)";
		default:
			return "0.0";
	}
}

ShaderLanguage::DataType global_uniform_type(const StringName &p_name) {
	// Generated code never declares global uniforms; this only keeps the parser safe.
	if (!RenderingServer::get_singleton()) {
		return ShaderLanguage::TYPE_VOID;
	}
	return ShaderLanguage::DataType(RenderingServer::global_shader_uniform_type_get_shader_datatype(RenderingServer::get_singleton()->global_shader_parameter_get_type(p_name)));
}

String zero_literal(VFXOperator::PortType p_type) {
	return p_type == VFXOperator::PORT_FLOAT ? String("0.0") : VFXOperator::get_glsl_type(p_type) + "(0.0)";
}

// The port type a property linked to an operator output reads, or false for a property that
// cannot be linked.
bool linked_port_type(const PropertyInfo &p_info, VFXOperator::PortType &r_type) {
	if (p_info.hint == PROPERTY_HINT_ENUM) {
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

String stage_name(VFXBlock::Stage p_stage) {
	return p_stage == VFXBlock::STAGE_INIT ? "Initialize" : "Update";
}

// The error with the operators it is about, if any; else with the block it is about, found in
// the emitter's list of the stage. Without either (or a block that is not in that list) it is
// about `p_other_source`.
VFXCompileError make_error(const VFXEmitter *p_emitter, const String &p_message, const VFXBlock *p_block, VFXBlock::Stage p_stage, const LocalVector<int> &p_operators, VFXCompileError::Source p_other_source) {
	VFXCompileError entry;
	entry.message = p_message;
	entry.source = p_other_source;
	if (!p_operators.is_empty()) {
		entry.source = VFXCompileError::SOURCE_OPERATORS;
		entry.operators = p_operators;
		return entry;
	}
	if (!p_block) {
		return entry;
	}
	const Vector<Ref<VFXBlock>> &blocks = p_emitter->get_blocks(p_stage);
	for (int i = 0; i < blocks.size(); i++) {
		if (blocks[i].ptr() == p_block) {
			VFXCompileError::Block block;
			block.stage = p_stage;
			block.index = i;
			block.block = p_block->get_instance_id();
			entry.source = VFXCompileError::SOURCE_BLOCKS;
			entry.blocks.push_back(block);
			break;
		}
	}
	return entry;
}

// Where a Custom Code block's text sits in the generated source (1-based lines).
struct UserCodeRange {
	int first_line = 0;
	int line_count = 0;
	String block_name;
	const VFXBlock *block = nullptr;
	VFXBlock::Stage stage = VFXBlock::STAGE_INIT;
};

// Called when the generated source does not compile. A Custom Code mistake does not always show
// up on the block's own lines (an extra `}` ends process() early and the error is found further
// down; an unclosed `{` or `/*` is found at the end), so the block is found by experiment:
// with every custom text blanked out the source must compile, and the first block that breaks
// it when put back alone is the culprit. Returns false when the error is not caused by custom
// code. The message names the block and counts lines within its text, clamped to its last
// non-blank line; `r_range` is the index of the block's range.
bool blame_user_code(const String &p_code, const LocalVector<UserCodeRange> &p_ranges, String &r_message, int &r_range) {
	if (p_ranges.is_empty()) {
		return false;
	}
	const Vector<String> lines = p_code.split("\n");
	// The source with every custom text blanked out except the one of block `p_keep`. Blank
	// lines keep the line numbers of the rest.
	auto build = [&](int p_keep) {
		String ret;
		for (int i = 0; i < lines.size(); i++) {
			bool blank = false;
			for (uint32_t r = 0; r < p_ranges.size(); r++) {
				const UserCodeRange &range = p_ranges[r];
				if (int(r) != p_keep && i + 1 >= range.first_line && i + 1 < range.first_line + range.line_count) {
					blank = true;
				}
			}
			ret += (i > 0 ? "\n" : "") + (blank ? String() : lines[i]);
		}
		return ret;
	};

	String error;
	int line = 0;
	if (VFXCompiler::validate_source(build(-1), &error, &line) != OK) {
		return false;
	}
	for (uint32_t r = 0; r < p_ranges.size(); r++) {
		const UserCodeRange &range = p_ranges[r];
		if (VFXCompiler::validate_source(build(r), &error, &line) == OK) {
			continue;
		}
		int last_line = 1;
		for (int i = 0; i < range.line_count; i++) {
			const int index = range.first_line - 1 + i;
			if (index < lines.size() && !lines[index].strip_edges().is_empty()) {
				last_line = i + 1;
			}
		}
		const int block_line = CLAMP(line - range.first_line + 1, 1, last_line);
		r_message = vformat("%s: %s (line %d of the block).", range.block_name, error, block_line);
		r_range = r;
		return true;
	}
	return false;
}

} // namespace

VFXCodeBuilder::VFXCodeBuilder(const VFXSystem *p_system, const VFXEmitter *p_emitter) :
		system(p_system), emitter(p_emitter) {
	if (system) {
		parameter_used.resize(system->get_parameter_count());
		for (bool &used : parameter_used) {
			used = false;
		}
	}
	declare_attribute("size", Variant::FLOAT);
}

void VFXCodeBuilder::_add_error(const String &p_message, const VFXBlock *p_block, const LocalVector<int> &p_operators) {
	for (uint32_t i = 0; i < error_sources.size(); i++) {
		const ErrorSource &source = error_sources[i];
		if (errors[i] != p_message || source.block != p_block || source.operators.size() != p_operators.size()) {
			continue;
		}
		// The stage only tells a block's errors apart.
		bool same = !p_block || source.stage == stage;
		for (uint32_t j = 0; same && j < p_operators.size(); j++) {
			same = source.operators[j] == p_operators[j];
		}
		if (same) {
			return;
		}
	}
	errors.push_back(p_message);
	ErrorSource source;
	source.block = p_block;
	source.stage = stage;
	source.operators = p_operators;
	error_sources.push_back(source);
}

void VFXCodeBuilder::_reader_error(const LinkReader &p_reader, const String &p_message) {
	if (p_reader.operator_id != -1) {
		_add_error(p_message, nullptr, LocalVector<int>({ p_reader.operator_id }));
	} else {
		_add_error(p_message, p_reader.block);
	}
}

void VFXCodeBuilder::error(const String &p_message) {
	if (generating) {
		_add_error(generating->get_operator_name() + ": " + p_message, nullptr, LocalVector<int>({ generating_id }));
		return;
	}
	_add_error(block ? block->get_block_name() + ": " + p_message : p_message, block);
}

bool VFXCodeBuilder::_find_property(const VFXBlock *p_block, const StringName &p_property, PropertyInfo &r_info) const {
	List<PropertyInfo> properties;
	p_block->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		if (property.name == p_property) {
			r_info = property;
			return true;
		}
	}
	return false;
}

int VFXCodeBuilder::_bound_parameter(const VFXBlock *p_block, const StringName &p_property) const {
	const StringName parameter = p_block->get_binding(p_property);
	if (parameter == StringName() || !system) {
		return -1;
	}
	return system->find_parameter(parameter);
}

String VFXCodeBuilder::_parameter_uniform(int p_index) {
	parameter_used[p_index] = true;
	return "p_" + String(system->get_parameter_name(p_index));
}

String VFXCodeBuilder::value(const VFXBlock *p_block, const StringName &p_property) {
	ERR_FAIL_NULL_V(p_block, "0.0");
	const String prefix = p_block->get_block_name() + ": ";
	PropertyInfo info;
	if (!_find_property(p_block, p_property, info)) {
		_add_error(prefix + vformat("Unknown property %s.", p_property), p_block);
		return "0.0";
	}

	int linked_operator = -1;
	StringName linked_output;
	if (p_block->get_link(p_property, linked_operator, linked_output)) {
		VFXOperator::PortType type = VFXOperator::PORT_FLOAT;
		if (linked_port_type(info, type)) {
			// One walk per call: what it generates sits in the scope the block is writing to.
			LinkReader reader;
			reader.name = prefix + String(p_property);
			reader.block = p_block;
			link_block = p_block;
			link_property = p_property;
			const String ret = _link_value(reader, linked_operator, linked_output, type);
			expansions.clear();
			link_block = nullptr;
			link_property = StringName();
			return ret;
		}
		// The property's own value keeps the code well-typed; the error stops the shader.
		_add_error(prefix + vformat("Property %s cannot be linked.", p_property), p_block);
	}

	const int parameter = _bound_parameter(p_block, p_property);
	if (parameter != -1) {
		if (parameter_value_type(system->get_parameter_type(parameter)) == info.type) {
			return _parameter_uniform(parameter);
		}
		_add_error(prefix + vformat("Parameter %s has the wrong type for %s.", system->get_parameter_name(parameter), p_property), p_block);
	}

	const Variant constant = p_block->get(p_property);
	switch (info.type) {
		case Variant::FLOAT:
			return scalar_literal(float_literal(constant));
		case Variant::INT:
			return scalar_literal(itos(constant));
		case Variant::BOOL:
			return bool(constant) ? "true" : "false";
		case Variant::VECTOR2: {
			const Vector2 v = constant;
			return vector_literal("vec2", &v.x, 2);
		}
		case Variant::VECTOR3: {
			const Vector3 v = constant;
			return vector_literal("vec3", &v.x, 3);
		}
		case Variant::VECTOR4: {
			const Vector4 v = constant;
			return vector_literal("vec4", &v.x, 4);
		}
		case Variant::COLOR: {
			const Color c = Color(constant).srgb_to_linear();
			const real_t components[4] = { c.r, c.g, c.b, c.a };
			return vector_literal("vec4", components, 4);
		}
		default:
			_add_error(prefix + vformat("Property %s cannot be used as a shader value.", p_property), p_block);
			return "0.0";
	}
}

String VFXCodeBuilder::texture(const VFXBlock *p_block, const StringName &p_property, const Ref<Texture2D> &p_texture) {
	ERR_FAIL_NULL_V(p_block, String());
	const String prefix = p_block->get_block_name() + ": ";
	PropertyInfo info;
	if (!_find_property(p_block, p_property, info)) {
		_add_error(prefix + vformat("Unknown property %s.", p_property), p_block);
	}
	VFXSystem::ParameterType expected = VFXSystem::PARAM_TEXTURE;
	if (info.hint_string == "Curve") {
		expected = VFXSystem::PARAM_CURVE;
	} else if (info.hint_string == "Gradient") {
		expected = VFXSystem::PARAM_GRADIENT;
	}
	// Operators sample textures, curves and gradients themselves.
	if (p_block->is_linked(p_property)) {
		_add_error(prefix + vformat("Property %s cannot be linked.", p_property), p_block);
	}

	const int parameter = _bound_parameter(p_block, p_property);
	if (parameter != -1) {
		if (system->get_parameter_type(parameter) == expected) {
			return _parameter_uniform(parameter);
		}
		_add_error(prefix + vformat("Parameter %s has the wrong type for %s.", system->get_parameter_name(parameter), p_property), p_block);
	}

	return texture_uniform(p_texture, expected != VFXSystem::PARAM_TEXTURE);
}

String VFXCodeBuilder::texture_uniform(const Ref<Texture2D> &p_texture, bool p_lookup_table) {
	// One uniform per texture, numbered in order of first use.
	for (const TextureUniform &uniform : texture_uniforms) {
		if (uniform.texture == p_texture) {
			return uniform.name;
		}
	}
	TextureUniform uniform;
	uniform.texture = p_texture;
	uniform.name = "t_" + itos(texture_uniforms.size());
	uniform.hint = p_lookup_table ? " : repeat_disable" : "";
	texture_uniforms.push_back(uniform);
	return uniform.name;
}

String VFXCodeBuilder::parameter_uniform(const StringName &p_name) {
	const int index = system ? system->find_parameter(p_name) : -1;
	if (index == -1) {
		error(vformat("Missing parameter %s.", p_name));
		return String();
	}
	return _parameter_uniform(index);
}

bool VFXCodeBuilder::_convert(const String &p_value, VFXOperator::PortType p_from, VFXOperator::PortType p_to, String &r_value) {
	const bool from_vec4 = p_from == VFXOperator::PORT_VECTOR4 || p_from == VFXOperator::PORT_COLOR;
	const bool to_vec4 = p_to == VFXOperator::PORT_VECTOR4 || p_to == VFXOperator::PORT_COLOR;
	if (p_from == p_to || (from_vec4 && to_vec4)) {
		r_value = p_value;
		return true;
	}
	if (p_from == VFXOperator::PORT_FLOAT) {
		r_value = VFXOperator::get_glsl_type(p_to) + "(" + p_value + ")";
		return true;
	}
	return false;
}

String VFXCodeBuilder::_constant_uniform(int p_operator, const VFXOperator::Port &p_port, const Vector4 &p_value) {
	const String name = "o" + itos(p_operator) + "_" + String(p_port.name);
	for (const VFXUsedConstant &constant : constants) {
		if (constant.uniform == name) {
			return name;
		}
	}
	VFXUsedConstant constant;
	constant.uniform = name;
	constant.operator_id = p_operator;
	constant.port = p_port.name;
	constant.type = p_port.type;
	constant.value = p_value;
	constants.push_back(constant);
	return name;
}

String VFXCodeBuilder::_link_value(const LinkReader &p_reader, int p_operator, const StringName &p_output, VFXOperator::PortType p_type) {
	const Ref<VFXOperator> source = emitter ? emitter->get_operator(p_operator) : Ref<VFXOperator>();
	if (source.is_null()) {
		_reader_error(p_reader, p_reader.name + " is linked to a missing operator.");
		return zero_literal(p_type);
	}
	LocalVector<VFXOperator::Port> outputs;
	source->get_output_ports(outputs);
	int index = -1;
	for (uint32_t i = 0; i < outputs.size(); i++) {
		if (outputs[i].name == p_output) {
			index = i;
			break;
		}
	}
	if (index == -1) {
		_reader_error(p_reader, vformat("%s is linked to %s.%s, which does not exist.", p_reader.name, source->get_operator_name(), p_output));
		return zero_literal(p_type);
	}
	// Checked before the source is expanded: nothing would read it.
	const VFXOperator::PortType output_type = outputs[index].type;
	String ret;
	if (!_convert(String(), output_type, p_type, ret)) {
		_reader_error(p_reader, vformat("%s expects a %s but %s.%s is a %s.", p_reader.name, VFXOperator::get_port_type_name(p_type), source->get_operator_name(), p_output, VFXOperator::get_port_type_name(output_type)));
		return zero_literal(p_type);
	}

	const int expansion = _expand_operator(p_operator);
	if (expansion == -1 || expansions[expansion].failed) {
		return zero_literal(p_type);
	}
	_convert(expansions[expansion].outputs[index], output_type, p_type, ret);
	return ret;
}

int VFXCodeBuilder::_expand_operator(int p_operator) {
	for (uint32_t i = 0; i < expansions.size(); i++) {
		if (expansions[i].operator_id == p_operator) {
			return i;
		}
	}
	// Reached again while its own inputs are being expanded: one error about every operator of the
	// cycle, in the order the walk entered them. A walk that enters the same cycle at another
	// operator finds it reported already.
	const int64_t entered = expanding.find(p_operator);
	if (entered != -1) {
		LocalVector<int> cycle;
		PackedStringArray names;
		for (uint32_t i = entered; i < expanding.size(); i++) {
			cycle.push_back(expanding[i]);
			names.push_back(emitter->get_operator(expanding[i])->get_operator_name());
		}
		for (const ErrorSource &source : error_sources) {
			if (!source.cycle || source.operators.size() != cycle.size()) {
				continue;
			}
			bool same = true;
			for (uint32_t i = 0; same && i < cycle.size(); i++) {
				same = source.operators.has(cycle[i]);
			}
			if (same) {
				return -1;
			}
		}
		const uint32_t reported = error_sources.size();
		_add_error(vformat("Operators form a cycle: %s.", String(", ").join(names)), nullptr, cycle);
		if (error_sources.size() > reported) {
			error_sources[reported].cycle = true;
		}
		return -1;
	}

	// The caller has found it.
	const Ref<VFXOperator> op = emitter->get_operator(p_operator);
	const LocalVector<int> about_it({ p_operator });
	Expansion expansion;
	expansion.operator_id = p_operator;
	LocalVector<VFXOperator::Port> output_ports;
	op->get_output_ports(output_ports);

	if (!(op->get_supported_stages() & stage)) {
		_add_error(vformat("%s: Not available in %s (read by %s.%s).", op->get_operator_name(), stage_name(stage), link_block ? link_block->get_block_name() : String(), link_property), nullptr, about_it);
		expansion.failed = true;
		expansions.push_back(expansion);
		return expansions.size() - 1;
	}

	// Depth first, in port order.
	expanding.push_back(p_operator);
	LocalVector<VFXOperator::Port> input_ports;
	op->get_input_ports(input_ports);
	LocalVector<String> inputs;
	for (const VFXOperator::Port &port : input_ports) {
		int source = -1;
		StringName output;
		if (port.linkable && op->get_input_link(port.name, source, output)) {
			LinkReader reader;
			reader.name = op->get_operator_name() + ": Input " + String(port.name);
			reader.operator_id = p_operator;
			inputs.push_back(_link_value(reader, source, output, port.type));
		} else if (port.required) {
			_add_error(vformat("%s: Input %s must be connected.", op->get_operator_name(), port.name), nullptr, about_it);
			inputs.push_back(zero_literal(port.type));
		} else {
			inputs.push_back(_constant_uniform(p_operator, port, op->get_input_constant(port.name)));
		}
	}
	expanding.resize(expanding.size() - 1);

	generating = op.ptr();
	generating_id = p_operator;
	op->generate(*this, inputs, expansion.outputs);
	generating = nullptr;
	generating_id = -1;
	if (expansion.outputs.size() != output_ports.size()) {
		ERR_PRINT(vformat("%s generated %d outputs for its %d output ports.", op->get_operator_name(), expansion.outputs.size(), output_ports.size()));
		const uint32_t generated = expansion.outputs.size();
		expansion.outputs.resize(output_ports.size());
		for (uint32_t i = generated; i < output_ports.size(); i++) {
			expansion.outputs[i] = zero_literal(output_ports[i].type);
		}
	}
	// Each output is evaluated once, however many consumers read it: one consumer pasting the
	// expression of another would double the code at every level of a shared chain.
	for (uint32_t i = 0; i < output_ports.size(); i++) {
		if (expansion.outputs[i].is_valid_ascii_identifier()) {
			continue;
		}
		const String name = local(VFXOperator::get_glsl_type(output_ports[i].type), "o" + itos(p_operator) + "_" + String(output_ports[i].name));
		line(name + " = " + expansion.outputs[i] + ";");
		expansion.outputs[i] = name;
	}
	expansions.push_back(expansion);
	return expansions.size() - 1;
}

void VFXCodeBuilder::declare_attribute(const StringName &p_name, Variant::Type p_type) {
	if (p_name == StringName()) {
		error("An attribute needs a name.");
		return;
	}
	Variant::Type fixed_type;
	String storage;
	if (fixed_attribute(p_name, fixed_type, storage)) {
		const bool compatible = p_type == fixed_type || (fixed_type == Variant::VECTOR4 && p_type == Variant::COLOR);
		if (!compatible) {
			error(vformat("Attribute %s is a %s, not a %s.", p_name, Variant::get_type_name(fixed_type), Variant::get_type_name(p_type)));
		}
		return;
	}

	const int floats = attribute_floats(p_type);
	if (floats == 0) {
		error(vformat("Attribute %s must be a float or a vector of 2 to 4 floats.", p_name));
		return;
	}
	for (const Attribute &attribute : attributes) {
		if (attribute.name == p_name) {
			if (attribute.type != p_type) {
				error(vformat("Attribute %s is already declared as a %s.", p_name, Variant::get_type_name(attribute.type)));
			}
			return;
		}
	}

	Attribute attribute;
	attribute.name = p_name;
	attribute.type = p_type;
	for (int slot = 0; slot < USERDATA_SLOTS; slot++) {
		const int offset = slot_used[slot];
		if (offset + floats > SLOT_FLOATS) {
			continue;
		}
		attribute.storage = "USERDATA" + itos(slot + 1);
		if (floats < SLOT_FLOATS) {
			attribute.storage += "." + String(SWIZZLE).substr(offset, floats);
		}
		slot_used[slot] += floats;
		break;
	}
	if (attribute.storage.is_empty()) {
		// Keep the code well-typed; the error stops the shader from being used.
		attribute.storage = zero_literal(p_type);
		if (!attributes_overflow) {
			attributes_overflow = true;
			_add_error("Custom attributes exceed 24 floats.");
		}
	}
	attributes.push_back(attribute);
}

bool VFXCodeBuilder::has_attribute(const StringName &p_name) const {
	Variant::Type fixed_type;
	String storage;
	if (fixed_attribute(p_name, fixed_type, storage)) {
		return true;
	}
	for (const Attribute &attribute : attributes) {
		if (attribute.name == p_name) {
			return true;
		}
	}
	return false;
}

String VFXCodeBuilder::attribute(const StringName &p_name) const {
	Variant::Type fixed_type;
	String storage;
	if (fixed_attribute(p_name, fixed_type, storage)) {
		return storage;
	}
	for (const Attribute &attribute : attributes) {
		if (attribute.name == p_name) {
			return attribute.storage;
		}
	}
	ERR_FAIL_V_MSG(String(), vformat("The attribute \"%s\" is not declared.", p_name));
}

String VFXCodeBuilder::random() {
	random_used[stage == VFXBlock::STAGE_INIT ? 0 : 1] = true;
	return "vfx_random(vfx_seed)";
}

String VFXCodeBuilder::particle_random(int p_components) {
	ERR_FAIL_COND_V(p_components < 1 || p_components > 4, "0.0");
	add_function("vfx_particle_random", PARTICLE_RANDOM_FUNCTION);
	const uint32_t operator_hash = hash_murmur3_one_32(uint32_t(generating_id));
	String ret;
	for (int i = 0; i < p_components; i++) {
		const uint32_t salt = hash_murmur3_one_32(uint32_t(i), operator_hash) & 0x7fffffff;
		ret += String(i > 0 ? ", " : "") + "vfx_particle_random(NUMBER, RANDOM_SEED, uint(" + itos(salt) + "))";
	}
	return p_components == 1 ? ret : "vec" + itos(p_components) + "(" + ret + ")";
}

String VFXCodeBuilder::local(const String &p_glsl_type, const String &p_hint) {
	const String hint = p_hint.is_valid_ascii_identifier() ? p_hint : String("local");
	const String name = "vfx_" + hint + "_" + itos(local_count++);
	line(p_glsl_type + " " + name + ";");
	return name;
}

void VFXCodeBuilder::line(const String &p_code) {
	// Block code sits in its own scope inside start() or process().
	for (const String &code_line : p_code.split("\n")) {
		const String text = code_line.trim_suffix("\r");
		code += text.strip_edges().is_empty() ? String("\n") : "\t\t" + text + "\n";
	}
}

void VFXCodeBuilder::_use_parameters_named_in(const String &p_code) {
	if (!system) {
		return;
	}
	const int length = p_code.length();
	int i = 0;
	while (i < length) {
		if (!is_ascii_identifier_char(p_code[i])) {
			i++;
			continue;
		}
		// A whole word: an identifier, or a number (which starts with a digit).
		const int start = i;
		while (i < length && is_ascii_identifier_char(p_code[i])) {
			i++;
		}
		if (i - start > 2 && p_code[start] == 'p' && p_code[start + 1] == '_') {
			const int index = system->find_parameter(StringName(p_code.substr(start + 2, i - start - 2)));
			if (index != -1) {
				parameter_used[index] = true;
			}
		}
	}
}

void VFXCodeBuilder::user_code(const String &p_code) {
	if (p_code.strip_edges().is_empty()) {
		return;
	}
	_use_parameters_named_in(p_code);
	UserCode range;
	range.line = code.count("\n");
	// line() writes one line of output per line of the input.
	range.line_count = p_code.split("\n").size();
	range.block_name = block ? block->get_block_name() : String();
	range.block = block;
	range.stage = stage;
	user_code_ranges.push_back(range);
	line(p_code);
}

void VFXCodeBuilder::add_function(const String &p_name, const String &p_source) {
	for (const Function &function : functions) {
		if (function.name == p_name) {
			return;
		}
	}
	Function function;
	function.name = p_name;
	function.source = p_source;
	functions.push_back(function);
}

String VFXCodeBuilder::_take_code() {
	const String ret = code;
	code = String();
	return ret;
}

LocalVector<VFXCodeBuilder::UserCode> VFXCodeBuilder::_take_user_code_ranges() {
	LocalVector<UserCode> ret;
	for (const UserCode &range : user_code_ranges) {
		ret.push_back(range);
	}
	user_code_ranges.clear();
	return ret;
}

String VFXCodeBuilder::_functions() const {
	String ret;
	for (const Function &function : functions) {
		ret += "\n" + function.source;
	}
	return ret;
}

String VFXCodeBuilder::_uniforms() const {
	String ret;
	for (uint32_t i = 0; i < parameter_used.size(); i++) {
		if (!parameter_used[i]) {
			continue;
		}
		const VFXSystem::ParameterType type = system->get_parameter_type(i);
		const String name = "p_" + String(system->get_parameter_name(i));
		switch (type) {
			case VFXSystem::PARAM_FLOAT:
				ret += "uniform float " + name + ";\n";
				break;
			case VFXSystem::PARAM_INT:
				ret += "uniform int " + name + ";\n";
				break;
			case VFXSystem::PARAM_BOOL:
				ret += "uniform bool " + name + ";\n";
				break;
			case VFXSystem::PARAM_VECTOR2:
				ret += "uniform vec2 " + name + ";\n";
				break;
			case VFXSystem::PARAM_VECTOR3:
				ret += "uniform vec3 " + name + ";\n";
				break;
			case VFXSystem::PARAM_COLOR:
				ret += "uniform vec4 " + name + " : source_color;\n";
				break;
			case VFXSystem::PARAM_TEXTURE:
			case VFXSystem::PARAM_CURVE:
			case VFXSystem::PARAM_GRADIENT:
				ret += "uniform sampler2D " + name + sampler_hint(type) + ";\n";
				break;
		}
	}
	for (const TextureUniform &uniform : texture_uniforms) {
		ret += "uniform sampler2D " + uniform.name + uniform.hint + ";\n";
	}
	for (const VFXUsedConstant &constant : constants) {
		ret += "uniform " + VFXOperator::get_glsl_type(constant.type) + " " + constant.uniform + (constant.type == VFXOperator::PORT_COLOR ? " : source_color" : "") + ";\n";
	}
	return ret;
}

bool VFXCodeBuilder::_uses_random(VFXBlock::Stage p_stage) const {
	return random_used[p_stage == VFXBlock::STAGE_INIT ? 0 : 1];
}

LocalVector<int> VFXCodeBuilder::_used_slots() const {
	LocalVector<int> slots;
	for (int slot = 0; slot < USERDATA_SLOTS; slot++) {
		if (slot_used[slot] > 0) {
			slots.push_back(slot);
		}
	}
	return slots;
}

String VFXCompiler::_generate_blocks(VFXCodeBuilder &p_builder, const VFXEmitter *p_emitter, VFXBlock::Stage p_stage, LocalVector<VFXCodeBuilder::UserCode> &r_user_code) {
	p_builder._set_stage(p_stage);
	String ret;
	for (const Ref<VFXBlock> &block : p_emitter->get_blocks(p_stage)) {
		if (!block->is_enabled() || !(block->get_supported_stages() & p_stage)) {
			continue;
		}
		p_builder._set_block(block.ptr());
		block->generate(p_builder, p_stage);
		p_builder._set_block(nullptr);
		const String body = p_builder._take_code();
		const LocalVector<VFXCodeBuilder::UserCode> user_code = p_builder._take_user_code_ranges();
		if (!body.is_empty()) {
			// The name comment and the opening brace come first.
			const int body_line = ret.count("\n") + 2;
			for (VFXCodeBuilder::UserCode range : user_code) {
				range.line += body_line;
				r_user_code.push_back(range);
			}
			ret += "\t// " + block->get_block_name().replace("\n", " ") + "\n\t{\n" + body + "\t}\n";
		}
	}
	return ret;
}

VFXCompileResult VFXCompiler::compile(const Ref<VFXSystem> &p_system, int p_emitter) {
	return compile_emitter(p_system.ptr(), p_emitter);
}

VFXCompileResult VFXCompiler::compile_emitter(const VFXSystem *p_system, int p_emitter) {
	VFXCompileResult result;
	ERR_FAIL_NULL_V(p_system, result);
	ERR_FAIL_INDEX_V(p_emitter, p_system->get_emitter_count(), result);
	const Ref<VFXEmitter> emitter = p_system->get_emitter(p_emitter);
	result.error_entries = p_system->validate_emitter_entries(p_emitter);
	for (const VFXCompileError &entry : result.error_entries) {
		result.errors.push_back(entry.message);
	}

	VFXCodeBuilder builder(p_system, emitter.ptr());
	LocalVector<VFXCodeBuilder::UserCode> init_user_code;
	LocalVector<VFXCodeBuilder::UserCode> update_user_code;
	const String init_code = _generate_blocks(builder, emitter.ptr(), VFXBlock::STAGE_INIT, init_user_code);
	// The output's epilogue runs in process(), after the update blocks.
	const String update_code = _generate_blocks(builder, emitter.ptr(), VFXBlock::STAGE_UPDATE, update_user_code);
	String output_code;
	const Ref<VFXOutput> output = emitter->get_output();
	// The errors the output reports are about the output.
	const int output_errors_from = builder.errors.size();
	if (output.is_valid()) {
		output->generate(builder);
		const String body = builder._take_code();
		if (!body.is_empty()) {
			output_code = "\t// Output\n\t{\n" + body + "\t}\n";
		}
	}

	const int output_errors_to = builder.errors.size();

	const String age = builder.attribute("age");
	const String lifetime = builder.attribute("lifetime");
	const String size = builder.attribute("size");

	// Events: the target must be another emitter of the system (validation reports the rest).
	const int target = emitter->get_event_target();
	const bool has_event = target >= 0 && target < p_system->get_emitter_count() && target != p_emitter;
	const VFXEmitter::EventTrigger trigger = emitter->get_event_trigger();
	// An on-collision event fires when a contact begins: the particle remembers whether it was in
	// contact last frame. Declared after everything else, so the blocks' attributes keep their
	// places; it counts toward the 24 floats like any custom attribute.
	String was_colliding;
	if (has_event && trigger == VFXEmitter::EVENT_ON_COLLISION) {
		builder.declare_attribute(VFXCodeBuilder::WAS_COLLIDING, Variant::FLOAT);
		was_colliding = builder.attribute(VFXCodeBuilder::WAS_COLLIDING);
	}

	String code = "shader_type particles;\n\n";
	const String uniforms = builder._uniforms();
	if (!uniforms.is_empty()) {
		code += uniforms + "\n";
	}
	code += RANDOM_FUNCTIONS;
	code += builder._functions();

	// start(): reset everything a recycled particle may still hold, unless an event passed it on.
	code += "\nvoid start() {\n";
	code += "\tuint vfx_seed = vfx_hash(NUMBER * uint(2) + RANDOM_SEED);\n";
	code += "\tif (vfx_random(vfx_seed) >= AMOUNT_RATIO) {\n";
	code += "\t\tACTIVE = false;\n";
	code += "\t}\n";
	code += "\t// angle, age, anim, lifetime\n";
	code += "\tCUSTOM = vec4(0.0, 0.0, 0.0, " + float_literal(emitter->get_lifetime()) + ");\n";
	for (const int slot : builder._used_slots()) {
		code += "\tUSERDATA" + itos(slot + 1) + " = vec4(0.0);\n";
	}
	code += "\t" + size + " = 1.0;\n";
	code += "\tif (RESTART_COLOR) {\n";
	code += "\t\tCOLOR = vec4(1.0);\n";
	code += "\t}\n";
	code += "\tif (RESTART_VELOCITY) {\n";
	code += "\t\tVELOCITY = vec3(0.0);\n";
	code += "\t}\n";
	code += "\tif (RESTART_ROT_SCALE) {\n";
	code += "\t\tTRANSFORM[0] = vec4(EMISSION_TRANSFORM[0].xyz, 0.0);\n";
	code += "\t\tTRANSFORM[1] = vec4(EMISSION_TRANSFORM[1].xyz, 0.0);\n";
	code += "\t\tTRANSFORM[2] = vec4(EMISSION_TRANSFORM[2].xyz, 0.0);\n";
	code += "\t}\n";
	code += "\tif (RESTART_POSITION) {\n";
	code += "\t\tTRANSFORM[3] = vec4(EMISSION_TRANSFORM[3].xyz, 1.0);\n";
	code += "\t}\n";
	// Where the user-written code sits in the final source, to map a shader error to its block.
	LocalVector<UserCodeRange> user_code_ranges;
	for (const VFXCodeBuilder::UserCode &range : init_user_code) {
		user_code_ranges.push_back({ code.count("\n") + range.line + 1, range.line_count, range.block_name, range.block, range.stage });
	}
	code += init_code;
	// The over-life blocks multiply what the Initialize blocks made of the colour and the size.
	if (builder.has_attribute("base_color")) {
		code += "\t" + builder.attribute("base_color") + " = COLOR;\n";
	}
	if (builder.has_attribute("base_size")) {
		code += "\t" + builder.attribute("base_size") + " = " + size + ";\n";
	}
	code += "}\n";

	// process(): the update blocks, then ageing, death, scale, events and the output.
	code += "\nvoid process() {\n";
	if (builder._uses_random(VFXBlock::STAGE_UPDATE)) {
		code += "\tuint vfx_seed = vfx_hash(NUMBER * uint(2) + uint(1) + RANDOM_SEED);\n";
	}
	// The attractor nodes of the scene push every particle, whatever the update blocks do.
	code += "\tVELOCITY += ATTRACTOR_FORCE * DELTA;\n";
	for (const VFXCodeBuilder::UserCode &range : update_user_code) {
		user_code_ranges.push_back({ code.count("\n") + range.line + 1, range.line_count, range.block_name, range.block, range.stage });
	}
	code += update_code;
	code += "\t" + age + " += DELTA / max(" + lifetime + ", 0.001);\n";
	code += "\t" + age + " = mix(" + age + ", 1.0, INTERPOLATE_TO_END);\n";
	// The engine restarts a Rate particle on the frame its life would run out, before process()
	// sees age >= 1: die (and fire on-death events) on the last frame that does not reach the end
	// of the lifetime by more than this frame's delta. ACTIVE = false in the same branch keeps it
	// from firing twice. A particle that a block killed this frame (Attract, Collide, Custom Code)
	// did not die of age: it fires no on-death event.
	code += "\tif (ACTIVE && (" + age + " >= 1.0 || (1.0 - " + age + ") * " + lifetime + " <= DELTA)) {\n";
	if (has_event && trigger == VFXEmitter::EVENT_ON_DEATH) {
		code += event_calls(emitter->get_event_count(), "\t\t");
	}
	code += "\t\tACTIVE = false;\n";
	code += "\t}\n";
	// The basis comes from the emission transform, which is all zero while the node's scale is 0:
	// a zero axis falls back to the identity axis instead of normalize() making it NaN.
	code += "\t{\n";
	code += "\t\tfloat vfx_scale = max(" + size + ", 0.001);\n";
	code += "\t\tfloat vfx_x = length(TRANSFORM[0].xyz);\n";
	code += "\t\tfloat vfx_y = length(TRANSFORM[1].xyz);\n";
	code += "\t\tfloat vfx_z = length(TRANSFORM[2].xyz);\n";
	code += "\t\tTRANSFORM[0].xyz = (vfx_x > 0.000001 ? TRANSFORM[0].xyz / vfx_x : vec3(1.0, 0.0, 0.0)) * vfx_scale;\n";
	code += "\t\tTRANSFORM[1].xyz = (vfx_y > 0.000001 ? TRANSFORM[1].xyz / vfx_y : vec3(0.0, 1.0, 0.0)) * vfx_scale;\n";
	code += "\t\tTRANSFORM[2].xyz = (vfx_z > 0.000001 ? TRANSFORM[2].xyz / vfx_z : vec3(0.0, 0.0, 1.0)) * vfx_scale;\n";
	code += "\t}\n";
	if (has_event && trigger == VFXEmitter::EVENT_ON_COLLISION) {
		// Not again on the next frames of the same contact (a particle resting on a collider
		// collides every frame); again after it has left the collider and hits it once more.
		code += "\tif (COLLIDED && " + was_colliding + " < 0.5) {\n" + event_calls(emitter->get_event_count(), "\t\t") + "\t}\n";
		code += "\t" + was_colliding + " = COLLIDED ? 1.0 : 0.0;\n";
	}
	if (has_event && trigger == VFXEmitter::EVENT_INTERVAL) {
		// Fires once per interval boundary crossed during this frame, by a particle that is still
		// alive: not on the frame it died (or a block killed it). The time before this frame is
		// never below 0, so the first frame does not cross a boundary at 0.
		const String interval = float_literal(emitter->get_event_interval());
		code += "\tif (ACTIVE) {\n";
		code += "\t\tfloat vfx_time = " + age + " * " + lifetime + ";\n";
		code += "\t\tif (floor(vfx_time / " + interval + ") > floor(max(vfx_time - DELTA, 0.0) / " + interval + ")) {\n";
		code += event_calls(emitter->get_event_count(), "\t\t\t");
		code += "\t\t}\n";
		code += "\t}\n";
	}
	code += output_code;
	code += "}\n";

	result.code = code;
	result.errors.append_array(builder.get_errors());
	for (uint32_t i = 0; i < builder.error_sources.size(); i++) {
		const bool from_output = int(i) >= output_errors_from && int(i) < output_errors_to;
		const VFXCodeBuilder::ErrorSource &source = builder.error_sources[i];
		result.error_entries.push_back(make_error(emitter.ptr(), builder.errors[i], source.block, source.stage, source.operators, from_output ? VFXCompileError::SOURCE_OUTPUT : VFXCompileError::SOURCE_EMITTER));
	}
	for (uint32_t i = 0; i < builder.parameter_used.size(); i++) {
		if (builder.parameter_used[i]) {
			result.used_parameters.push_back(p_system->get_parameter_name(i));
		}
	}
	for (const VFXCodeBuilder::TextureUniform &uniform : builder.texture_uniforms) {
		if (uniform.texture.is_valid()) {
			result.textures[uniform.name] = uniform.texture;
		}
	}
	result.constants = builder.constants;

	// Last line of defence: never hand out source the shader language rejects.
	if (result.errors.is_empty() && ShaderTypes::get_singleton()) {
		String shader_error;
		int shader_line = 0;
		if (validate_source(result.code, &shader_error, &shader_line) != OK) {
			String user_error;
			int range = -1;
			if (blame_user_code(result.code, user_code_ranges, user_error, range)) {
				result.errors.push_back(user_error);
				result.error_entries.push_back(make_error(emitter.ptr(), user_error, user_code_ranges[range].block, user_code_ranges[range].stage, LocalVector<int>(), VFXCompileError::SOURCE_EMITTER));
			} else {
				const String message = vformat("Generated shader is invalid: %s (line %d).", shader_error, shader_line);
				result.errors.push_back(message);
				result.error_entries.push_back(make_error(emitter.ptr(), message, nullptr, VFXBlock::STAGE_INIT, LocalVector<int>(), VFXCompileError::SOURCE_EMITTER));
			}
		}
	}
	return result;
}

Error VFXCompiler::validate_source(const String &p_code, String *r_error, int *r_line) {
	const ShaderTypes *types = ShaderTypes::get_singleton();
	if (!types) {
		if (r_error) {
			*r_error = "The shader language is not available.";
		}
		if (r_line) {
			*r_line = 0;
		}
		return ERR_UNAVAILABLE;
	}

	ShaderLanguage::ShaderCompileInfo info;
	info.functions = types->get_functions(RSE::SHADER_PARTICLES);
	info.render_modes = types->get_modes(RSE::SHADER_PARTICLES);
	info.stencil_modes = types->get_stencil_modes(RSE::SHADER_PARTICLES);
	info.shader_types = types->get_types();
	info.global_shader_uniform_type_func = global_uniform_type;

	ShaderLanguage language;
	const Error err = language.compile(p_code, info);
	if (err != OK) {
		if (r_error) {
			*r_error = language.get_error_text();
		}
		if (r_line) {
			*r_line = language.get_error_line();
		}
	}
	return err;
}

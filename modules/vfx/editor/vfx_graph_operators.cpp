/**************************************************************************/
/*  vfx_graph_operators.cpp                                               */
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

#include "vfx_graph_operators.h"

#include "vfx_graph.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/graph_node.h"
#include "scene/gui/label.h"
#include "scene/gui/popup_menu.h"
#include "scene/scene_string_names.h"

namespace {

const char *POSITION_META = "_vfx_graph_position";

// The submenu of each operator class of the module; any other class goes under Math.
const char *const INPUT_CLASSES[] = { "VFXOperatorConstant", "VFXOperatorParameter", "VFXOperatorAttribute", "VFXOperatorCollision", "VFXOperatorTime", "VFXOperatorRandom" };
const char *const VECTOR_CLASSES[] = { "VFXOperatorVector", "VFXOperatorCompose", "VFXOperatorSplit" };
const char *const SAMPLING_CLASSES[] = { "VFXOperatorSampleCurve", "VFXOperatorSampleGradient", "VFXOperatorNoise" };

// Unscaled sizes of the layout.
constexpr float OPERATOR_MIN_WIDTH = 140.0;
// Between the column's Output node and the first default operator node, and between two default
// operator nodes stacked under it.
constexpr float OPERATOR_STACK_GAP = 36.0;
// Of the input sub-rows under a block row.
constexpr float INPUT_INDENT = 24.0;

// The saved node position, or null. (Object::get_meta() with a null default reports a missing key
// as an error: an operator made by a script has none.)
Variant get_position_meta(const Ref<VFXOperator> &p_operator) {
	return p_operator->has_meta(POSITION_META) ? p_operator->get_meta(POSITION_META) : Variant();
}

} // namespace

// Static helpers.

Color VFXGraphOperators::get_port_color(VFXOperator::PortType p_type) {
	switch (p_type) {
		case VFXOperator::PORT_FLOAT:
			return Color(0.6, 0.71, 0.86);
		case VFXOperator::PORT_VECTOR2:
			return Color(0.47, 0.83, 0.55);
		case VFXOperator::PORT_VECTOR3:
			return Color(0.8, 0.55, 0.95);
		case VFXOperator::PORT_VECTOR4:
			return Color(0.95, 0.82, 0.42);
		case VFXOperator::PORT_COLOR:
			return Color(0.95, 0.5, 0.5);
	}
	return Color(1, 1, 1);
}

String VFXGraphOperators::format_constant(const Vector4 &p_value, VFXOperator::PortType p_type) {
	switch (p_type) {
		case VFXOperator::PORT_FLOAT:
			return VFXGraph::format_number(p_value.x);
		case VFXOperator::PORT_VECTOR2:
			return vformat("(%s, %s)", VFXGraph::format_number(p_value.x), VFXGraph::format_number(p_value.y));
		case VFXOperator::PORT_VECTOR3:
			return vformat("(%s, %s, %s)", VFXGraph::format_number(p_value.x), VFXGraph::format_number(p_value.y), VFXGraph::format_number(p_value.z));
		case VFXOperator::PORT_VECTOR4:
		case VFXOperator::PORT_COLOR:
			return vformat("(%s, %s, %s, %s)", VFXGraph::format_number(p_value.x), VFXGraph::format_number(p_value.y), VFXGraph::format_number(p_value.z), VFXGraph::format_number(p_value.w));
	}
	return String();
}

bool VFXGraphOperators::get_linked_port_type(const PropertyInfo &p_property, VFXOperator::PortType &r_type) {
	// As the compiler reads a link (VFXCodeBuilder::value()).
	if (p_property.hint == PROPERTY_HINT_ENUM) {
		return false;
	}
	switch (p_property.type) {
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

void VFXGraphOperators::get_block_input_rows(const VFXBlock *p_block, bool p_expanded, LocalVector<BlockInputRow> &r_rows) {
	List<PropertyInfo> properties;
	p_block->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		VFXOperator::PortType type = VFXOperator::PORT_FLOAT;
		if (property.name.begins_with("metadata/") || !get_linked_port_type(property, type)) {
			continue;
		}
		const bool linked = p_block->is_linked(property.name);
		if (!linked && !(p_expanded && (property.usage & PROPERTY_USAGE_EDITOR))) {
			continue;
		}
		BlockInputRow row;
		row.property = property.name;
		row.type = type;
		row.linked = linked;
		r_rows.push_back(row);
	}
}

String VFXGraphOperators::_get_input_text(const Ref<VFXOperator> &p_operator, const VFXOperator::Port &p_port) {
	int source = -1;
	StringName output;
	if (p_port.linkable && p_operator->get_input_link(p_port.name, source, output)) {
		return p_port.name;
	}
	if (p_port.required) {
		return vformat(TTR("%s (required)"), p_port.name);
	}
	return vformat("%s = %s", p_port.name, format_constant(p_operator->get_input_constant(p_port.name), p_port.type));
}

// Building.

void VFXGraphOperators::setup(VFXGraph *p_graph) {
	graph = p_graph;

	// "Add Operator", with a submenu per group; filled when it first opens.
	menu = memnew(PopupMenu);
	menu->set_name("AddOperatorMenu");
	menu->add_separator(TTR("Add Operator"));
	const String group_names[MENU_MAX] = { TTR("Inputs"), TTR("Math"), TTR("Vector"), TTR("Sampling") };
	for (int i = 0; i < MENU_MAX; i++) {
		submenus[i] = memnew(PopupMenu);
		submenus[i]->connect(SceneStringName(id_pressed), callable_mp(this, &VFXGraphOperators::_menu_id_pressed));
		menu->add_submenu_node_item(group_names[i], submenus[i]);
	}
	graph->add_child(menu);
}

void VFXGraphOperators::add_block_input_rows(GraphNode *p_node, int p_column, VFXBlock::Stage p_stage, int p_block_index, bool p_expanded) {
	const Ref<VFXEmitter> emitter = graph->_get_emitter(p_column);
	ERR_FAIL_COND(emitter.is_null());
	const Vector<Ref<VFXBlock>> &blocks = emitter->get_blocks(p_stage);
	ERR_FAIL_INDEX(p_block_index, blocks.size());
	const Ref<VFXBlock> &block = blocks[p_block_index];

	LocalVector<BlockInputRow> rows;
	get_block_input_rows(block.ptr(), p_expanded, rows);
	for (const BlockInputRow &input : rows) {
		HBoxContainer *row = memnew(HBoxContainer);
		// A block row dragged over it shows no drop line.
		row->set_drag_forwarding(Callable(), callable_mp(graph, &VFXGraph::_outside_rows_can_drop_data), Callable());
		Control *indent = memnew(Control);
		indent->set_custom_minimum_size(Size2(INPUT_INDENT * EDSCALE, 0));
		indent->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		row->add_child(indent);
		Label *label = memnew(Label);
		label->set_text(input.linked ? String(input.property) + String::utf8(" ←") : String(input.property));
		label->set_tooltip_text(vformat(TTR("Input %s (%s)"), input.property, VFXOperator::get_port_type_name(input.type)));
		label->set_mouse_filter(Control::MOUSE_FILTER_PASS);
		label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		row->add_child(label);
		if (!block->is_enabled()) {
			row->set_modulate(Color(1, 1, 1, 0.5));
		}
		p_node->add_child(row);

		// The slot is the row's index among the node's children, not counting its internal ones
		// (the title bar), as GraphNode counts them; the port, its index among the left ports.
		const int slot = row->get_index(false);
		int port = 0;
		for (int i = 0; i < slot; i++) {
			port += p_node->is_slot_enabled_left(i) ? 1 : 0;
		}
		p_node->set_slot(slot, true, VFXGraph::PORT_TYPE_VALUE + input.type, get_port_color(input.type), false, 0, Color());

		BlockInput entry;
		entry.column = p_column;
		entry.stage = p_stage;
		entry.block = p_block_index;
		entry.property = input.property;
		entry.type = input.type;
		entry.node = p_node;
		entry.port = port;
		block_inputs.push_back(entry);
	}
}

void VFXGraphOperators::build_nodes() {
	const Ref<VFXSystem> &system = graph->system;
	if (system.is_null()) {
		selection.clear();
		return;
	}
	for (uint32_t c = 0; c < graph->columns.size(); c++) {
		const Ref<VFXEmitter> emitter = graph->_get_emitter(c);
		if (emitter.is_null()) {
			continue;
		}
		for (const int id : emitter->get_operator_ids()) {
			_build_node(c, id);
		}
		_add_errors(c);
	}
	_add_connections();

	for (const SelectedOperator &selected : selection) {
		for (const OperatorNode &entry : nodes) {
			if (entry.emitter == selected.emitter && entry.id == selected.id) {
				entry.node->set_selected(true);
			}
		}
	}
	selection.clear();
}

void VFXGraphOperators::_build_node(int p_column, int p_operator) {
	const Ref<VFXSystem> &system = graph->system;
	const Ref<VFXEmitter> emitter = system->get_emitter(p_column);
	const Ref<VFXOperator> op = emitter->get_operator(p_operator);
	ERR_FAIL_COND(op.is_null());

	GraphNode *node = memnew(GraphNode);
	node->set_name(vformat("o%d_%d", p_column, p_operator));
	String title = op->get_operator_name();
	if (system->get_emitter_count() > 1) {
		title += String::utf8(" · ") + VFXGraph::get_emitter_display_name(emitter, p_column);
	}
	node->set_title(title);
	node->set_custom_minimum_size(Size2(OPERATOR_MIN_WIDTH * EDSCALE, 0));
	// Default positions stack the nodes by their sizes.
	node->connect(SceneStringName(resized), callable_mp(graph, &VFXGraph::_queue_layout));
	// A drag is saved when it ends (VFXGraph::_commit_positions()).
	node->connect(SNAME("position_offset_changed"), callable_mp(this, &VFXGraphOperators::_node_moved).bind(p_column, p_operator));
	node->set_drag_forwarding(Callable(), callable_mp(graph, &VFXGraph::_outside_rows_can_drop_data), Callable());
	graph->add_child(node);

	OperatorNode entry;
	entry.emitter = emitter->get_instance_id();
	entry.column = p_column;
	entry.id = p_operator;
	entry.node = node;
	const Variant position = get_position_meta(op);
	if (position.get_type() == Variant::VECTOR2) {
		entry.saved_position = true;
		node->set_position_offset(Vector2(position) * EDSCALE);
	}

	// Input i on the left of row i, output i on its right. An input that cannot be linked (the
	// Constant operator's value) shows its constant without a port.
	LocalVector<VFXOperator::Port> inputs;
	LocalVector<VFXOperator::Port> outputs;
	op->get_input_ports(inputs);
	op->get_output_ports(outputs);
	const uint32_t row_count = MAX(inputs.size(), outputs.size());
	for (uint32_t i = 0; i < row_count; i++) {
		HBoxContainer *row = memnew(HBoxContainer);
		bool left = false;
		bool right = false;
		VFXOperator::PortType left_type = VFXOperator::PORT_FLOAT;
		VFXOperator::PortType right_type = VFXOperator::PORT_FLOAT;

		Label *input_label = memnew(Label);
		input_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		input_label->set_mouse_filter(Control::MOUSE_FILTER_PASS);
		row->add_child(input_label);
		if (i < inputs.size()) {
			const VFXOperator::Port &port = inputs[i];
			input_label->set_text(_get_input_text(op, port));
			input_label->set_tooltip_text(vformat(TTR("Input %s (%s)"), port.name, VFXOperator::get_port_type_name(port.type)));
			left = port.linkable;
			left_type = port.type;
			InputLabel input;
			input.port = port.name;
			input.label = input_label;
			entry.inputs.push_back(input);
		}

		if (i < outputs.size()) {
			const VFXOperator::Port &port = outputs[i];
			Label *output_label = memnew(Label);
			output_label->set_text(port.name);
			output_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
			output_label->set_tooltip_text(vformat(TTR("Output %s (%s)"), port.name, VFXOperator::get_port_type_name(port.type)));
			output_label->set_mouse_filter(Control::MOUSE_FILTER_PASS);
			row->add_child(output_label);
			right = true;
			right_type = port.type;
		}

		node->add_child(row);
		node->set_slot(row->get_index(false), left, VFXGraph::PORT_TYPE_VALUE + left_type, get_port_color(left_type), right, VFXGraph::PORT_TYPE_VALUE + right_type, get_port_color(right_type));
	}

	if (!emitter->is_enabled()) {
		node->set_modulate(Color(1, 1, 1, 0.6));
	}
	nodes.push_back(entry);
}

void VFXGraphOperators::_add_errors(int p_column) {
	// Each error about operators is shown on the node of every operator it names.
	for (const VFXCompileError &error : graph->system->get_emitter_error_entries(p_column)) {
		if (error.source != VFXCompileError::SOURCE_OPERATORS) {
			continue;
		}
		for (const int id : error.operators) {
			for (OperatorNode &entry : nodes) {
				if (entry.column == p_column && entry.id == id && !entry.errors.has(error.message)) {
					entry.errors.push_back(error.message);
				}
			}
		}
	}
	const Color error_color = graph->get_theme_color(SNAME("error_color"), EditorStringName(Editor));
	for (OperatorNode &entry : nodes) {
		if (entry.column != p_column || entry.errors.is_empty()) {
			continue;
		}
		const String text = String("\n").join(entry.errors);
		// The title turns red, as a column's does.
		Label *title = Object::cast_to<Label>(entry.node->get_titlebar_hbox()->get_child(0, false));
		if (title) {
			title->add_theme_color_override(SceneStringName(font_color), error_color);
		}
		Label *label = memnew(Label);
		label->set_text(text);
		label->add_theme_color_override(SceneStringName(font_color), error_color);
		label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		// Wraps at the node's width instead of widening it.
		label->set_custom_minimum_size(Size2(OPERATOR_MIN_WIDTH * EDSCALE, 0));
		label->set_mouse_filter(Control::MOUSE_FILTER_PASS);
		entry.node->add_child(label);
		entry.node->set_tooltip_text(text);
		entry.error_label = label;
	}
}

void VFXGraphOperators::_add_connections() {
	// Every stored link whose two ends are shown. A link to an operator or a port that does not
	// exist is not drawn: the compiler reports it on the consumer.
	const auto find_output = [this](int p_column, int p_operator, const StringName &p_output, StringName &r_node, int &r_port) {
		const OperatorNode *source = _find_entry(p_column, p_operator);
		if (!source) {
			return false;
		}
		const Ref<VFXOperator> op = graph->_get_emitter(p_column)->get_operator(p_operator);
		LocalVector<VFXOperator::Port> outputs;
		op->get_output_ports(outputs);
		for (uint32_t i = 0; i < outputs.size(); i++) {
			if (outputs[i].name == p_output) {
				r_node = source->node->get_name();
				r_port = i; // Every output has a port.
				return true;
			}
		}
		return false;
	};

	for (const OperatorNode &entry : nodes) {
		const Ref<VFXOperator> op = graph->_get_emitter(entry.column)->get_operator(entry.id);
		LocalVector<VFXOperator::Port> inputs;
		op->get_input_ports(inputs);
		int port = 0; // The left port index: one per linkable input.
		for (const VFXOperator::Port &input : inputs) {
			if (!input.linkable) {
				continue;
			}
			int source = -1;
			StringName output;
			StringName from;
			int from_port = -1;
			if (op->get_input_link(input.name, source, output) && find_output(entry.column, source, output, from, from_port)) {
				graph->connect_node(from, from_port, entry.node->get_name(), port);
			}
			port++;
		}
	}

	for (const BlockInput &input : block_inputs) {
		const Ref<VFXBlock> block = graph->_get_emitter(input.column)->get_blocks(input.stage)[input.block];
		int source = -1;
		StringName output;
		StringName from;
		int from_port = -1;
		if (block->get_link(input.property, source, output) && find_output(input.column, source, output, from, from_port)) {
			graph->connect_node(from, from_port, input.node->get_name(), input.port);
		}
	}
}

void VFXGraphOperators::clear() {
	selection.clear();
	for (OperatorNode &entry : nodes) {
		if (entry.node->is_selected()) {
			SelectedOperator selected;
			selected.emitter = entry.emitter;
			selected.id = entry.id;
			selection.push_back(selected);
		}
		// As VFXGraph::_rebuild() does with the context nodes: freed at the end of the frame,
		// hidden and renamed until then.
		entry.node->set_name(vformat("_removed_%d", uint64_t(entry.node->get_instance_id())));
		entry.node->hide();
		entry.node->queue_free();
	}
	nodes.clear();
	// The sub-rows are children of the context nodes, which go with them.
	block_inputs.clear();
}

void VFXGraphOperators::layout() {
	// Under the column's Output node, left-aligned with the column, stacked in id order: within
	// the column's own x-range, so they never cover a neighbouring column.
	for (uint32_t c = 0; c < graph->columns.size(); c++) {
		const VFXGraph::Column &column = graph->columns[c];
		const GraphNode *output = column.nodes[VFXGraph::CONTEXT_OUTPUT];
		if (!output) {
			continue;
		}
		const Vector2 output_position = column.origin * EDSCALE + column.offsets[VFXGraph::CONTEXT_OUTPUT];
		float y = output_position.y + output->get_size().y + OPERATOR_STACK_GAP * EDSCALE;
		for (const OperatorNode &entry : nodes) {
			if (entry.column != int(c) || entry.saved_position) {
				continue;
			}
			entry.node->set_position_offset(Vector2(output_position.x, y));
			y += entry.node->get_combined_minimum_size().y + OPERATOR_STACK_GAP * EDSCALE;
		}
	}
}

void VFXGraphOperators::append_signature(String &r_signature) const {
	const Ref<VFXSystem> &system = graph->system;
	if (system.is_null()) {
		return;
	}
	for (int i = 0; i < system->get_emitter_count(); i++) {
		const Ref<VFXEmitter> emitter = system->get_emitter(i);
		r_signature += vformat("\no%d", i);
		for (const int id : emitter->get_operator_ids()) {
			const Ref<VFXOperator> op = emitter->get_operator(id);
			r_signature += vformat("|%d:%s:%s:%s", id, op->get_class_name(), op->get_operator_name(), get_position_meta(op).stringify());
			LocalVector<VFXOperator::Port> ports;
			op->get_input_ports(ports);
			for (const VFXOperator::Port &port : ports) {
				r_signature += vformat("<%s,%d,%d,%d", port.name, int(port.type), int(port.required), int(port.linkable));
				int source = -1;
				StringName output;
				if (op->get_input_link(port.name, source, output)) {
					r_signature += vformat("=%d.%s", source, output);
				}
			}
			ports.clear();
			op->get_output_ports(ports);
			for (const VFXOperator::Port &port : ports) {
				r_signature += vformat(">%s,%d", port.name, int(port.type));
			}
		}
		// The input sub-rows of the blocks, and their links.
		for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
			for (const Ref<VFXBlock> &block : emitter->get_blocks(stage)) {
				const bool expanded = graph->expanded_blocks.has(block->get_instance_id());
				if (!expanded && block->get_links().is_empty()) {
					continue; // No sub-row.
				}
				LocalVector<BlockInputRow> rows;
				get_block_input_rows(block.ptr(), expanded, rows);
				r_signature += vformat("|b%d{", uint64_t(block->get_instance_id()));
				for (const BlockInputRow &row : rows) {
					r_signature += vformat("%s:%d", row.property, int(row.type));
					int source = -1;
					StringName output;
					if (block->get_link(row.property, source, output)) {
						r_signature += vformat("=%d.%s", source, output);
					}
					r_signature += ",";
				}
				r_signature += "}";
			}
		}
	}
}

// Introspection.

const VFXGraphOperators::OperatorNode *VFXGraphOperators::_find_entry(int p_column, int p_operator) const {
	for (const OperatorNode &entry : nodes) {
		if (entry.column == p_column && entry.id == p_operator) {
			return &entry;
		}
	}
	return nullptr;
}

bool VFXGraphOperators::find_operator_node(const StringName &p_node, int &r_column, int &r_operator) const {
	for (const OperatorNode &entry : nodes) {
		if (entry.node->get_name() == p_node) {
			r_column = entry.column;
			r_operator = entry.id;
			return true;
		}
	}
	return false;
}

GraphNode *VFXGraphOperators::get_operator_node(int p_column, int p_operator) const {
	const OperatorNode *entry = _find_entry(p_column, p_operator);
	return entry ? entry->node : nullptr;
}

String VFXGraphOperators::get_operator_error_text(int p_column, int p_operator) const {
	const OperatorNode *entry = _find_entry(p_column, p_operator);
	return entry && entry->error_label ? entry->error_label->get_text() : String();
}

int VFXGraphOperators::get_selected_column() const {
	for (const OperatorNode &entry : nodes) {
		if (entry.node->is_selected()) {
			return entry.column;
		}
	}
	return -1;
}

Vector2 VFXGraphOperators::get_top_left(const Vector2 &p_top_left) const {
	Vector2 ret = p_top_left;
	for (const OperatorNode &entry : nodes) {
		ret = ret.min(entry.node->get_position_offset() / EDSCALE);
	}
	return ret;
}

void VFXGraphOperators::update_constant_labels(const Ref<VFXEmitter> &p_emitter, int p_operator) {
	if (p_emitter.is_null()) {
		return;
	}
	const Ref<VFXOperator> op = p_emitter->get_operator(p_operator);
	if (op.is_null()) {
		return;
	}
	for (const OperatorNode &entry : nodes) {
		if (entry.emitter != p_emitter->get_instance_id() || entry.id != p_operator) {
			continue;
		}
		for (const InputLabel &input : entry.inputs) {
			VFXOperator::Port port;
			if (op->find_input_port(input.port, port)) {
				input.label->set_text(_get_input_text(op, port));
			}
		}
	}
}

// Types and classes.

bool VFXGraphOperators::get_property_port_type(const VFXBlock *p_block, const StringName &p_property, VFXOperator::PortType &r_type) {
	List<PropertyInfo> properties;
	p_block->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		if (property.name == p_property) {
			return get_linked_port_type(property, r_type);
		}
	}
	return false;
}

Ref<VFXOperator> VFXGraphOperators::instantiate_operator(const StringName &p_class, int p_operation) {
	if (!ClassDB::class_exists(p_class) || !ClassDB::is_parent_class(p_class, SNAME("VFXOperator")) || !ClassDB::can_instantiate(p_class)) {
		return Ref<VFXOperator>();
	}
	Object *object = ClassDB::instantiate(p_class);
	Ref<VFXOperator> op = Object::cast_to<VFXOperator>(object);
	if (op.is_null()) {
		if (object) {
			memdelete(object);
		}
		return Ref<VFXOperator>();
	}
	if (p_operation >= 0) {
		op->set(SNAME("operation"), p_operation);
	}
	return op;
}

PackedStringArray VFXGraphOperators::get_operator_classes() {
	struct Entry {
		StringName class_name;
		String text;
	};
	struct EntrySort {
		bool operator()(const Entry &p_a, const Entry &p_b) const {
			const int order = p_a.text.naturalnocasecmp_to(p_b.text);
			return order != 0 ? order < 0 : String(p_a.class_name) < String(p_b.class_name);
		}
	};
	LocalVector<StringName> classes;
	ClassDB::get_inheriters_from_class(SNAME("VFXOperator"), classes);
	LocalVector<Entry> entries;
	for (const StringName &class_name : classes) {
		if (!ClassDB::is_class_exposed(class_name)) {
			continue;
		}
		const Ref<VFXOperator> op = instantiate_operator(class_name);
		if (op.is_valid()) {
			entries.push_back({ class_name, op->get_operator_name() });
		}
	}
	entries.sort_custom<EntrySort>();
	PackedStringArray ret;
	for (const Entry &entry : entries) {
		ret.push_back(entry.class_name);
	}
	return ret;
}

// Resolving.

int VFXGraphOperators::_find_column(ObjectID p_emitter) const {
	const Ref<VFXSystem> &system = graph->system;
	for (int i = 0; system.is_valid() && i < system->get_emitter_count(); i++) {
		if (system->get_emitter(i)->get_instance_id() == p_emitter) {
			return i;
		}
	}
	return -1;
}

bool VFXGraphOperators::_get_output(const StringName &p_node, int p_port, int &r_column, int &r_operator, VFXOperator::Port &r_output) const {
	for (const OperatorNode &entry : nodes) {
		if (entry.node->get_name() != p_node) {
			continue;
		}
		// By the emitter's identity: the nodes can be a frame behind the system.
		const int column = _find_column(entry.emitter);
		const Ref<VFXOperator> op = column >= 0 ? graph->system->get_emitter(column)->get_operator(entry.id) : Ref<VFXOperator>();
		if (op.is_null()) {
			return false;
		}
		LocalVector<VFXOperator::Port> outputs;
		op->get_output_ports(outputs);
		if (p_port < 0 || p_port >= int(outputs.size())) {
			return false;
		}
		r_column = column;
		r_operator = entry.id;
		r_output = outputs[p_port];
		return true;
	}
	return false;
}

bool VFXGraphOperators::_get_input(const StringName &p_node, int p_port, int &r_column, InputRef &r_input) const {
	for (const OperatorNode &entry : nodes) {
		if (entry.node->get_name() != p_node) {
			continue;
		}
		const int column = _find_column(entry.emitter);
		const Ref<VFXOperator> op = column >= 0 ? graph->system->get_emitter(column)->get_operator(entry.id) : Ref<VFXOperator>();
		if (op.is_null()) {
			return false;
		}
		// One left port per linkable input.
		LocalVector<VFXOperator::Port> inputs;
		op->get_input_ports(inputs);
		int port = 0;
		for (const VFXOperator::Port &input : inputs) {
			if (!input.linkable) {
				continue;
			}
			if (port == p_port) {
				r_column = column;
				r_input = InputRef();
				r_input.emitter = entry.emitter;
				r_input.op = entry.id;
				r_input.port = input.name;
				return true;
			}
			port++;
		}
		return false;
	}
	for (const BlockInput &input : block_inputs) {
		if (input.port != p_port || input.node->get_name() != p_node) {
			continue;
		}
		const Ref<VFXEmitter> emitter = graph->_get_emitter(input.column);
		if (emitter.is_null() || input.column >= int(graph->columns.size()) || graph->columns[input.column].emitter != emitter->get_instance_id()) {
			return false;
		}
		const Vector<Ref<VFXBlock>> &blocks = emitter->get_blocks(input.stage);
		if (input.block >= blocks.size()) {
			return false;
		}
		r_column = input.column;
		r_input = InputRef();
		r_input.emitter = emitter->get_instance_id();
		r_input.block = blocks[input.block]->get_instance_id();
		r_input.port = input.property;
		return true;
	}
	return false;
}

bool VFXGraphOperators::_get_input_owner(const InputRef &p_input, Ref<VFXOperator> &r_operator, Ref<VFXBlock> &r_block) const {
	const int column = _find_column(p_input.emitter);
	if (column < 0) {
		return false;
	}
	const Ref<VFXEmitter> emitter = graph->system->get_emitter(column);
	if (p_input.block.is_null()) {
		r_operator = emitter->get_operator(p_input.op);
		return r_operator.is_valid();
	}
	for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
		for (const Ref<VFXBlock> &block : emitter->get_blocks(stage)) {
			if (block->get_instance_id() == p_input.block) {
				r_block = block;
				return true;
			}
		}
	}
	return false;
}

bool VFXGraphOperators::_get_input_type(const InputRef &p_input, VFXOperator::PortType &r_type) const {
	Ref<VFXOperator> op;
	Ref<VFXBlock> block;
	if (!_get_input_owner(p_input, op, block)) {
		return false;
	}
	if (block.is_valid()) {
		return get_property_port_type(block.ptr(), p_input.port, r_type);
	}
	VFXOperator::Port port;
	if (!op->find_input_port(p_input.port, port) || !port.linkable) {
		return false;
	}
	r_type = port.type;
	return true;
}

bool VFXGraphOperators::_get_input_link(const InputRef &p_input, int &r_operator, StringName &r_output) const {
	Ref<VFXOperator> op;
	Ref<VFXBlock> block;
	if (!_get_input_owner(p_input, op, block)) {
		return false;
	}
	return block.is_valid() ? block->get_link(p_input.port, r_operator, r_output) : op->get_input_link(p_input.port, r_operator, r_output);
}

bool VFXGraphOperators::_depends_on(const Ref<VFXEmitter> &p_emitter, int p_from, int p_on) {
	// Up the links of the inputs, from `p_from`; each operator once (a loaded file may hold a
	// cycle already).
	LocalVector<int> stack;
	HashSet<int> visited;
	stack.push_back(p_from);
	while (!stack.is_empty()) {
		const int id = stack[stack.size() - 1];
		stack.remove_at(stack.size() - 1);
		if (id == p_on) {
			return true;
		}
		if (visited.has(id)) {
			continue;
		}
		visited.insert(id);
		const Ref<VFXOperator> op = p_emitter->get_operator(id);
		if (op.is_null()) {
			continue;
		}
		const Dictionary links = op->get_links();
		for (const KeyValue<Variant, Variant> &link : links) {
			const Array source = link.value;
			if (source.size() == 2) {
				stack.push_back(source[0]);
			}
		}
	}
	return false;
}

bool VFXGraphOperators::_can_link(int p_column, int p_from, const StringName &p_from_port, const InputRef &p_input) const {
	const Ref<VFXEmitter> emitter = graph->_get_emitter(p_column);
	if (emitter.is_null() || p_input.emitter != emitter->get_instance_id()) {
		return false; // Across emitters.
	}
	const Ref<VFXOperator> source = emitter->get_operator(p_from);
	VFXOperator::Port output;
	if (source.is_null() || !source->find_output_port(p_from_port, output)) {
		return false;
	}
	VFXOperator::PortType type = VFXOperator::PORT_FLOAT;
	if (!_get_input_type(p_input, type) || !VFXOperator::can_convert(output.type, type)) {
		return false;
	}
	// The source must not read the operator it would feed (a block feeds nothing).
	return p_input.block.is_valid() || !_depends_on(emitter, p_from, p_input.op);
}

Vector2 VFXGraphOperators::_to_graph_position(const Vector2 &p_local) const {
	return (p_local + graph->get_scroll_offset()) / graph->get_zoom() / EDSCALE;
}

bool VFXGraphOperators::can_connect(int p_column, int p_from, const StringName &p_from_port, int p_to, const StringName &p_to_port) const {
	const Ref<VFXEmitter> emitter = graph->_get_emitter(p_column);
	if (emitter.is_null() || !emitter->has_operator(p_to)) {
		return false;
	}
	InputRef input;
	input.emitter = emitter->get_instance_id();
	input.op = p_to;
	input.port = p_to_port;
	return _can_link(p_column, p_from, p_from_port, input);
}

// Edits.

void VFXGraphOperators::_add_link(EditorUndoRedoManager *p_undo_redo, const InputRef &p_input, int p_from, const StringName &p_from_port) {
	Ref<VFXOperator> op;
	Ref<VFXBlock> block;
	ERR_FAIL_COND(!_get_input_owner(p_input, op, block));
	// The whole set is put back: the links (and bindings) keep their order.
	if (block.is_valid()) {
		p_undo_redo->add_do_method(block.ptr(), "link_property", p_input.port, p_from, p_from_port);
		p_undo_redo->add_undo_method(block.ptr(), "set_links", block->get_links());
		// A property is never both linked and bound.
		if (block->get_binding(p_input.port) != StringName()) {
			p_undo_redo->add_do_method(block.ptr(), "unbind_property", p_input.port);
			p_undo_redo->add_undo_method(block.ptr(), "set_bindings", block->get_bindings());
		}
	} else {
		p_undo_redo->add_do_method(op.ptr(), "set_input_link", p_input.port, p_from, p_from_port);
		p_undo_redo->add_undo_method(op.ptr(), "set_links", op->get_links());
	}
}

void VFXGraphOperators::_add_unlink(EditorUndoRedoManager *p_undo_redo, const InputRef &p_input) {
	Ref<VFXOperator> op;
	Ref<VFXBlock> block;
	ERR_FAIL_COND(!_get_input_owner(p_input, op, block));
	if (block.is_valid()) {
		p_undo_redo->add_do_method(block.ptr(), "unlink_property", p_input.port);
		p_undo_redo->add_undo_method(block.ptr(), "set_links", block->get_links());
	} else {
		p_undo_redo->add_do_method(op.ptr(), "clear_input_link", p_input.port);
		p_undo_redo->add_undo_method(op.ptr(), "set_links", op->get_links());
	}
}

void VFXGraphOperators::_link(const InputRef &p_input, int p_from, const StringName &p_from_port, const String &p_action) {
	Ref<VFXOperator> op;
	Ref<VFXBlock> block;
	ERR_FAIL_COND(!_get_input_owner(p_input, op, block));
	int old_from = -1;
	StringName old_port;
	if (_get_input_link(p_input, old_from, old_port) && old_from == p_from && old_port == p_from_port && (block.is_null() || block->get_binding(p_input.port) == StringName())) {
		return;
	}
	EditorUndoRedoManager *undo_redo = vfx_begin_action(p_action, graph->system.ptr());
	_add_link(undo_redo, p_input, p_from, p_from_port);
	undo_redo->commit_action();
}

void VFXGraphOperators::_unlink(const InputRef &p_input, const String &p_action) {
	int from = -1;
	StringName port;
	if (!_get_input_link(p_input, from, port)) {
		return;
	}
	EditorUndoRedoManager *undo_redo = vfx_begin_action(p_action, graph->system.ptr());
	_add_unlink(undo_redo, p_input);
	undo_redo->commit_action();
}

int VFXGraphOperators::_add_operator(int p_column, const Ref<VFXOperator> &p_operator, const InputRef *p_link_to, const StringName &p_output) {
	const Ref<VFXEmitter> emitter = graph->_get_emitter(p_column);
	ERR_FAIL_COND_V(emitter.is_null(), -1);
	// Under the id the emitter would give it: redo puts it back under the same one.
	const int id = emitter->get_next_operator_id();

	EditorUndoRedoManager *undo_redo = vfx_begin_action(TTR("Add VFX Operator"), graph->system.ptr());
	undo_redo->add_do_method(emitter.ptr(), "add_operator", p_operator, id);
	undo_redo->add_undo_method(emitter.ptr(), "remove_operator", id);
	if (p_link_to) {
		_add_link(undo_redo, *p_link_to, id, p_output);
	}
	undo_redo->commit_action();

	select_after_rebuild.emitter = emitter->get_instance_id();
	select_after_rebuild.id = id;
	return id;
}

int VFXGraphOperators::add_operator(int p_column, const StringName &p_class, const Vector2 &p_position) {
	const Ref<VFXEmitter> emitter = graph->_get_emitter(p_column);
	ERR_FAIL_COND_V(emitter.is_null(), -1);
	const Ref<VFXOperator> op = instantiate_operator(p_class);
	if (op.is_null()) {
		return -1;
	}
	op->set_meta(POSITION_META, p_position);
	return _add_operator(p_column, op, nullptr, StringName());
}

void VFXGraphOperators::_remove_operators(const LocalVector<Removal> &p_removals) {
	bool any = false;
	for (const Removal &removal : p_removals) {
		any = any || !removal.ids.is_empty();
	}
	if (!any) {
		return;
	}
	EditorUndoRedoManager *undo_redo = vfx_begin_action(TTR("Remove VFX Operators"), graph->system.ptr());
	for (const Removal &removal : p_removals) {
		const Ref<VFXEmitter> emitter = graph->_get_emitter(removal.column);
		HashSet<int> removed;
		for (const int id : removal.ids) {
			removed.insert(id);
		}
		// Undo adds the operators back first, then their links (the whole set of each consumer, in
		// its order); links do not need their operator to exist.
		for (const int id : removal.ids) {
			undo_redo->add_undo_method(emitter.ptr(), "add_operator", emitter->get_operator(id), id);
		}
		// Every link to a removed operator, from the operators that stay and from the blocks.
		for (const int id : emitter->get_operator_ids()) {
			if (removed.has(id)) {
				continue; // Removed with its links, which come back with it.
			}
			const Ref<VFXOperator> op = emitter->get_operator(id);
			const Dictionary links = op->get_links();
			bool changed = false;
			for (const KeyValue<Variant, Variant> &link : links) {
				const Array source = link.value;
				if (source.size() == 2 && removed.has(int(source[0]))) {
					undo_redo->add_do_method(op.ptr(), "clear_input_link", link.key);
					changed = true;
				}
			}
			if (changed) {
				undo_redo->add_undo_method(op.ptr(), "set_links", links);
			}
		}
		for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
			for (const Ref<VFXBlock> &block : emitter->get_blocks(stage)) {
				const Dictionary links = block->get_links();
				bool changed = false;
				for (const KeyValue<Variant, Variant> &link : links) {
					const Array source = link.value;
					if (source.size() == 2 && removed.has(int(source[0]))) {
						undo_redo->add_do_method(block.ptr(), "unlink_property", link.key);
						changed = true;
					}
				}
				if (changed) {
					undo_redo->add_undo_method(block.ptr(), "set_links", links);
				}
			}
		}
		for (const int id : removal.ids) {
			undo_redo->add_do_method(emitter.ptr(), "remove_operator", id);
		}
	}
	undo_redo->commit_action();
}

void VFXGraphOperators::remove_operators(int p_column, const PackedInt32Array &p_ids) {
	const Ref<VFXEmitter> emitter = graph->_get_emitter(p_column);
	ERR_FAIL_COND(emitter.is_null());
	Removal removal;
	removal.column = p_column;
	for (const int id : p_ids) {
		ERR_CONTINUE_MSG(!emitter->has_operator(id), vformat("The emitter %d has no operator %d.", p_column, id));
		if (!removal.ids.has(id)) {
			removal.ids.push_back(id);
		}
	}
	LocalVector<Removal> removals;
	removals.push_back(removal);
	_remove_operators(removals);
}

void VFXGraphOperators::connect_operators(int p_column, int p_from, const StringName &p_from_port, int p_to, const StringName &p_to_port) {
	const Ref<VFXEmitter> emitter = graph->_get_emitter(p_column);
	ERR_FAIL_COND(emitter.is_null());
	ERR_FAIL_COND_MSG(!can_connect(p_column, p_from, p_from_port, p_to, p_to_port), vformat("The output \"%s\" of operator %d cannot feed the input \"%s\" of operator %d.", p_from_port, p_from, p_to_port, p_to));
	InputRef input;
	input.emitter = emitter->get_instance_id();
	input.op = p_to;
	input.port = p_to_port;
	_link(input, p_from, p_from_port, TTR("Connect VFX Operators"));
}

void VFXGraphOperators::disconnect_operator_input(int p_column, int p_operator, const StringName &p_port) {
	const Ref<VFXEmitter> emitter = graph->_get_emitter(p_column);
	ERR_FAIL_COND(emitter.is_null());
	ERR_FAIL_COND_MSG(!emitter->has_operator(p_operator), vformat("The emitter %d has no operator %d.", p_column, p_operator));
	InputRef input;
	input.emitter = emitter->get_instance_id();
	input.op = p_operator;
	input.port = p_port;
	_unlink(input, TTR("Disconnect VFX Operator Input"));
}

void VFXGraphOperators::link_block_property(int p_column, int p_stage, int p_block, const StringName &p_property, int p_from, const StringName &p_from_port) {
	const Ref<VFXEmitter> emitter = graph->_get_emitter(p_column);
	ERR_FAIL_COND(emitter.is_null());
	ERR_FAIL_COND(p_stage != VFXBlock::STAGE_INIT && p_stage != VFXBlock::STAGE_UPDATE);
	const Vector<Ref<VFXBlock>> &blocks = emitter->get_blocks(VFXBlock::Stage(p_stage));
	ERR_FAIL_INDEX(p_block, blocks.size());
	InputRef input;
	input.emitter = emitter->get_instance_id();
	input.block = blocks[p_block]->get_instance_id();
	input.port = p_property;
	ERR_FAIL_COND_MSG(!_can_link(p_column, p_from, p_from_port, input), vformat("The output \"%s\" of operator %d cannot feed the property \"%s\".", p_from_port, p_from, p_property));
	_link(input, p_from, p_from_port, TTR("Link VFX Block Property"));
}

void VFXGraphOperators::unlink_block_property(int p_column, int p_stage, int p_block, const StringName &p_property) {
	const Ref<VFXEmitter> emitter = graph->_get_emitter(p_column);
	ERR_FAIL_COND(emitter.is_null());
	ERR_FAIL_COND(p_stage != VFXBlock::STAGE_INIT && p_stage != VFXBlock::STAGE_UPDATE);
	const Vector<Ref<VFXBlock>> &blocks = emitter->get_blocks(VFXBlock::Stage(p_stage));
	ERR_FAIL_INDEX(p_block, blocks.size());
	InputRef input;
	input.emitter = emitter->get_instance_id();
	input.block = blocks[p_block]->get_instance_id();
	input.port = p_property;
	_unlink(input, TTR("Unlink VFX Block Property"));
}

void VFXGraphOperators::set_operator_position(int p_column, int p_operator, const Vector2 &p_position) {
	const Ref<VFXEmitter> emitter = graph->_get_emitter(p_column);
	ERR_FAIL_COND(emitter.is_null());
	const Ref<VFXOperator> op = emitter->get_operator(p_operator);
	ERR_FAIL_COND_MSG(op.is_null(), vformat("The emitter %d has no operator %d.", p_column, p_operator));
	// The node moves now, as with a drag.
	for (OperatorNode &entry : nodes) {
		if (entry.emitter == emitter->get_instance_id() && entry.id == p_operator) {
			const bool was_updating = graph->updating;
			graph->updating = true;
			entry.node->set_position_offset(p_position * EDSCALE);
			graph->updating = was_updating;
			entry.saved_position = true;
			entry.dragged = false;
		}
	}
	const Variant old_position = get_position_meta(op);
	if (old_position.get_type() == Variant::VECTOR2 && Vector2(old_position) == p_position) {
		return;
	}
	EditorUndoRedoManager *undo_redo = vfx_begin_action(TTR("Move VFX Operator"), graph->system.ptr());
	// No metadata before: undo removes it again (setting null removes metadata).
	undo_redo->add_do_method(op.ptr(), "set_meta", POSITION_META, p_position);
	undo_redo->add_undo_method(op.ptr(), "set_meta", POSITION_META, old_position);
	// Metadata does not emit `changed`: the graph follows undo and redo by itself.
	undo_redo->add_do_method(graph, "queue_rebuild");
	undo_redo->add_undo_method(graph, "queue_rebuild");
	undo_redo->commit_action();
}

Vector2 VFXGraphOperators::get_operator_position(int p_column, int p_operator) const {
	const Ref<VFXEmitter> emitter = graph->_get_emitter(p_column);
	ERR_FAIL_COND_V(emitter.is_null(), Vector2());
	const Ref<VFXOperator> op = emitter->get_operator(p_operator);
	ERR_FAIL_COND_V_MSG(op.is_null(), Vector2(), vformat("The emitter %d has no operator %d.", p_column, p_operator));
	// Where the node stands (its default place, if it has no saved one), else the saved place.
	for (const OperatorNode &entry : nodes) {
		if (entry.emitter == emitter->get_instance_id() && entry.id == p_operator) {
			return entry.node->get_position_offset() / EDSCALE;
		}
	}
	const Variant position = get_position_meta(op);
	return position.get_type() == Variant::VECTOR2 ? Vector2(position) : Vector2();
}

void VFXGraphOperators::_node_moved(int p_column, int p_operator) {
	if (graph->updating) {
		return; // Laid out by the graph, not dragged.
	}
	for (OperatorNode &entry : nodes) {
		if (entry.column == p_column && entry.id == p_operator) {
			entry.dragged = true;
		}
	}
}

void VFXGraphOperators::take_moved_nodes(LocalVector<PositionChange> &r_changes) {
	for (OperatorNode &entry : nodes) {
		if (!entry.dragged) {
			continue;
		}
		entry.dragged = false;
		const int column = _find_column(entry.emitter);
		const Ref<VFXOperator> op = column >= 0 ? graph->system->get_emitter(column)->get_operator(entry.id) : Ref<VFXOperator>();
		if (op.is_null()) {
			continue;
		}
		const Vector2 position = entry.node->get_position_offset() / EDSCALE;
		const Variant old_position = get_position_meta(op);
		if (old_position.get_type() == Variant::VECTOR2 && Vector2(old_position) == position) {
			continue;
		}
		// It stays where it was dropped until the rebuild.
		entry.saved_position = true;
		PositionChange change;
		change.op = op;
		change.position = position;
		change.old_position = old_position;
		r_changes.push_back(change);
	}
}

void VFXGraphOperators::get_column_follow_moves(const Ref<VFXEmitter> &p_emitter, const Vector2 &p_delta, const HashSet<ObjectID> &p_already_moved, LocalVector<PositionChange> &r_moves) {
	if (p_emitter.is_null() || p_delta == Vector2()) {
		return;
	}
	for (const int id : p_emitter->get_operator_ids()) {
		const Ref<VFXOperator> op = p_emitter->get_operator(id);
		if (op.is_null() || p_already_moved.has(op->get_instance_id())) {
			continue;
		}
		const Variant saved = get_position_meta(op);
		if (saved.get_type() != Variant::VECTOR2) {
			continue; // Laid out under the column: it follows by itself.
		}
		PositionChange change;
		change.op = op;
		change.position = Vector2(saved) + p_delta;
		change.old_position = saved;
		r_moves.push_back(change);
	}
}

void VFXGraphOperators::follow_column(int p_column, const Vector2 &p_delta) {
	for (OperatorNode &entry : nodes) {
		if (entry.column == p_column && entry.saved_position && !entry.dragged) {
			entry.node->set_position_offset(entry.node->get_position_offset() + p_delta * EDSCALE);
		}
	}
}

bool VFXGraphOperators::take_select_after_rebuild(int &r_column, int &r_operator) {
	const SelectedOperator selected = select_after_rebuild;
	select_after_rebuild = SelectedOperator();
	if (selected.emitter.is_null()) {
		return false;
	}
	for (const OperatorNode &entry : nodes) {
		if (entry.emitter == selected.emitter && entry.id == selected.id) {
			r_column = entry.column;
			r_operator = entry.id;
			return true;
		}
	}
	return false;
}

// GraphEdit signals.

bool VFXGraphOperators::is_operator_connection(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port) const {
	int column = -1;
	int id = -1;
	if (find_operator_node(p_from, column, id) || find_operator_node(p_to, column, id)) {
		return true;
	}
	for (const BlockInput &input : block_inputs) {
		if (input.port == p_to_port && input.node->get_name() == p_to) {
			return true;
		}
	}
	return false;
}

bool VFXGraphOperators::is_hover_valid(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port) const {
	int from_column = -1;
	int from = -1;
	VFXOperator::Port output;
	int to_column = -1;
	InputRef input;
	return _get_output(p_from, p_from_port, from_column, from, output) && _get_input(p_to, p_to_port, to_column, input) && from_column == to_column && _can_link(from_column, from, output.name, input);
}

void VFXGraphOperators::connection_request(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port) {
	int from_column = -1;
	int from = -1;
	VFXOperator::Port output;
	int to_column = -1;
	InputRef input;
	const bool valid = _get_output(p_from, p_from_port, from_column, from, output) && _get_input(p_to, p_to_port, to_column, input) && from_column == to_column && _can_link(from_column, from, output.name, input);

	if (pending_disconnect) {
		// The link dragged off an input lands on another one: one action moves it.
		pending_disconnect = false;
		const InputRef old_input = pending_input;
		int old_from = -1;
		StringName old_port;
		const bool old_linked = _get_input_link(old_input, old_from, old_port);
		if (valid && old_linked && old_input == input && old_from == from && old_port == output.name) {
			graph->_queue_rebuild(true); // Back where it was: the hidden link is shown again.
			return;
		}
		if (!valid || !old_linked) {
			_unlink(old_input, old_input.block.is_valid() ? TTR("Unlink VFX Block Property") : TTR("Disconnect VFX Operator Input"));
			if (valid) {
				_link(input, from, output.name, input.block.is_valid() ? TTR("Link VFX Block Property") : TTR("Connect VFX Operators"));
			}
			return;
		}
		EditorUndoRedoManager *undo_redo = vfx_begin_action(TTR("Move VFX Operator Link"), graph->system.ptr());
		_add_unlink(undo_redo, old_input);
		_add_link(undo_redo, input, from, output.name);
		undo_redo->commit_action();
		return;
	}
	if (valid) {
		_link(input, from, output.name, input.block.is_valid() ? TTR("Link VFX Block Property") : TTR("Connect VFX Operators"));
	}
}

bool VFXGraphOperators::begin_pending_disconnect(const StringName &p_to, int p_to_port) {
	int column = -1;
	InputRef input;
	int from = -1;
	StringName port;
	if (!_get_input(p_to, p_to_port, column, input) || !_get_input_link(input, from, port)) {
		return false;
	}
	pending_disconnect = true;
	pending_input = input;
	return true;
}

void VFXGraphOperators::flush_pending_disconnect() {
	if (!pending_disconnect) {
		return;
	}
	pending_disconnect = false;
	_unlink(pending_input, pending_input.block.is_valid() ? TTR("Unlink VFX Block Property") : TTR("Disconnect VFX Operator Input"));
}

void VFXGraphOperators::delete_nodes(const TypedArray<StringName> &p_nodes) {
	LocalVector<Removal> removals;
	for (int i = 0; i < p_nodes.size(); i++) {
		const StringName name = p_nodes[i];
		for (const OperatorNode &entry : nodes) {
			if (entry.node->get_name() != name) {
				continue;
			}
			const int column = _find_column(entry.emitter);
			if (column < 0 || !graph->system->get_emitter(column)->has_operator(entry.id)) {
				break;
			}
			Removal *removal = nullptr;
			for (Removal &other : removals) {
				if (other.column == column) {
					removal = &other;
				}
			}
			if (!removal) {
				removals.push_back(Removal());
				removal = &removals[removals.size() - 1];
				removal->column = column;
			}
			if (!removal->ids.has(entry.id)) {
				removal->ids.push_back(entry.id);
			}
			break;
		}
	}
	_remove_operators(removals);
}

// The "Add Operator" menu.

void VFXGraphOperators::_fill_menu() {
	if (!menu_items.is_empty()) {
		return;
	}
	const auto get_group = [](const StringName &p_class) {
		for (const char *name : INPUT_CLASSES) {
			if (p_class == StringName(name)) {
				return MENU_INPUTS;
			}
		}
		for (const char *name : VECTOR_CLASSES) {
			if (p_class == StringName(name)) {
				return MENU_VECTOR;
			}
		}
		for (const char *name : SAMPLING_CLASSES) {
			if (p_class == StringName(name)) {
				return MENU_SAMPLING;
			}
		}
		return MENU_MATH;
	};
	for (const String &class_name : get_operator_classes()) {
		const Ref<VFXOperator> op = instantiate_operator(class_name);
		// An operator with an `operation` setting gets an item per operation.
		List<PropertyInfo> properties;
		op->get_property_list(&properties);
		String operations;
		for (const PropertyInfo &property : properties) {
			if (property.name == "operation" && property.type == Variant::INT && property.hint == PROPERTY_HINT_ENUM) {
				operations = property.hint_string;
			}
		}
		MenuItem item;
		item.class_name = class_name;
		item.group = get_group(class_name);
		if (operations.is_empty()) {
			item.text = op->get_operator_name();
			menu_items.push_back(item);
			continue;
		}
		const Vector<String> names = operations.split(",");
		for (int i = 0; i < names.size(); i++) {
			// "Name" or "Name:value".
			const int colon = names[i].find_char(':');
			item.operation = colon == -1 ? i : names[i].substr(colon + 1).to_int();
			const Ref<VFXOperator> variant = instantiate_operator(class_name, item.operation);
			item.text = variant->get_operator_name();
			menu_items.push_back(item);
		}
	}
	struct ItemSort {
		bool operator()(const MenuItem &p_a, const MenuItem &p_b) const {
			if (p_a.group != p_b.group) {
				return p_a.group < p_b.group;
			}
			return p_a.text.naturalnocasecmp_to(p_b.text) < 0;
		}
	};
	menu_items.sort_custom<ItemSort>();
	for (uint32_t i = 0; i < menu_items.size(); i++) {
		submenus[menu_items[i].group]->add_item(menu_items[i].text, i);
	}
}

void VFXGraphOperators::_popup_menu(const Vector2 &p_local_position) {
	_fill_menu();
	menu->set_position(graph->get_screen_position() + p_local_position);
	menu->reset_size();
	menu->popup();
}

void VFXGraphOperators::popup_add_menu(const Vector2 &p_local_position) {
	if (graph->system.is_null() || graph->columns.is_empty()) {
		return;
	}
	// The emitter whose column's x-range is nearest the click.
	const Vector2 position = _to_graph_position(p_local_position);
	int nearest = -1;
	float nearest_distance = 0.0;
	for (uint32_t c = 0; c < graph->columns.size(); c++) {
		const VFXGraph::Column &column = graph->columns[c];
		const GraphNode *spawn = column.nodes[VFXGraph::CONTEXT_SPAWN];
		const float left = column.origin.x;
		const float right = left + (spawn ? spawn->get_size().x / EDSCALE : 0.0);
		const float distance = MAX(0.0f, MAX(left - position.x, position.x - right));
		if (nearest == -1 || distance < nearest_distance) {
			nearest = int(c);
			nearest_distance = distance;
		}
	}
	menu_request = MenuRequest();
	menu_request.emitter = graph->columns[nearest].emitter;
	menu_request.position = position;
	_popup_menu(p_local_position);
}

void VFXGraphOperators::popup_add_menu_from_output(const StringName &p_node, int p_port, const Vector2 &p_local_position) {
	int column = -1;
	int id = -1;
	VFXOperator::Port output;
	if (!_get_output(p_node, p_port, column, id, output)) {
		return;
	}
	menu_request = MenuRequest();
	menu_request.emitter = graph->system->get_emitter(column)->get_instance_id();
	menu_request.position = _to_graph_position(p_local_position);
	menu_request.from_output = true;
	menu_request.output_op = id;
	menu_request.output_port = output.name;
	_popup_menu(p_local_position);
}

void VFXGraphOperators::popup_add_menu_to_input(const StringName &p_node, int p_port, const Vector2 &p_local_position) {
	int column = -1;
	InputRef input;
	if (!_get_input(p_node, p_port, column, input)) {
		return;
	}
	menu_request = MenuRequest();
	menu_request.emitter = input.emitter;
	// Left of the input it feeds.
	menu_request.position = _to_graph_position(p_local_position) - Vector2(OPERATOR_MIN_WIDTH + OPERATOR_STACK_GAP, 0);
	menu_request.to_input = true;
	menu_request.input = input;
	_popup_menu(p_local_position);
}

PopupMenu *VFXGraphOperators::get_add_menu() {
	_fill_menu();
	return menu;
}

void VFXGraphOperators::_menu_id_pressed(int p_id) {
	ERR_FAIL_UNSIGNED_INDEX(uint32_t(p_id), menu_items.size());
	const MenuRequest request = menu_request;
	const int column = _find_column(request.emitter);
	if (column < 0) {
		return; // The emitter is gone.
	}
	const Ref<VFXEmitter> emitter = graph->system->get_emitter(column);
	const MenuItem &item = menu_items[p_id];
	const Ref<VFXOperator> op = instantiate_operator(item.class_name, item.operation);
	ERR_FAIL_COND(op.is_null());
	op->set_meta(POSITION_META, request.position);

	// A typed operator takes the type of the port it is connected to, where it can.
	const auto match_type = [&op](VFXOperator::PortType p_type) {
		VFXOperatorTyped *typed = Object::cast_to<VFXOperatorTyped>(op.ptr());
		if (typed && p_type >= typed->get_min_type()) {
			typed->set_type(p_type);
		}
	};

	if (request.from_output) {
		const Ref<VFXOperator> source = emitter->get_operator(request.output_op);
		VFXOperator::Port output;
		if (source.is_valid() && source->find_output_port(request.output_port, output)) {
			match_type(output.type);
			// Its first input that can take the output; set before it is added, so the add brings it.
			LocalVector<VFXOperator::Port> inputs;
			op->get_input_ports(inputs);
			for (const VFXOperator::Port &input : inputs) {
				if (input.linkable && VFXOperator::can_convert(output.type, input.type)) {
					op->set_input_link(input.name, request.output_op, request.output_port);
					break;
				}
			}
		}
	} else if (request.to_input) {
		VFXOperator::PortType type = VFXOperator::PORT_FLOAT;
		if (_get_input_type(request.input, type)) {
			match_type(type);
			// Its first output that can feed the input.
			LocalVector<VFXOperator::Port> outputs;
			op->get_output_ports(outputs);
			for (const VFXOperator::Port &output : outputs) {
				if (VFXOperator::can_convert(output.type, type)) {
					_add_operator(column, op, &request.input, output.name);
					return;
				}
			}
		}
	}
	_add_operator(column, op, nullptr, StringName());
}

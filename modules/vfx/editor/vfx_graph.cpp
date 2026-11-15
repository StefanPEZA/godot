/**************************************************************************/
/*  vfx_graph.cpp                                                         */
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

#include "vfx_graph.h"

#include "vfx_graph_operators.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/graph_node.h"
#include "scene/gui/label.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/texture_rect.h"

namespace {

const char *POSITION_META = "_vfx_graph_position";
const char *DRAG_TYPE = "vfx_block";

// Unscaled sizes of the layout.
constexpr float NODE_MIN_WIDTH = 220.0;
constexpr float CONTEXT_GAP = 36.0;

const Color EVENT_PORT_COLOR = Color(0.95, 0.62, 0.3);

const char *CONTEXT_KEYS[VFXGraph::CONTEXT_MAX] = { "spawn", "initialize", "update", "output" };

String get_spawn_mode_name(VFXEmitter::SpawnMode p_mode) {
	switch (p_mode) {
		case VFXEmitter::SPAWN_RATE:
			return TTR("Rate");
		case VFXEmitter::SPAWN_BURST:
			return TTR("Burst");
		case VFXEmitter::SPAWN_EVENT:
			return TTR("Event");
	}
	return String();
}

// The saved column position, or null. (Object::get_meta() with a null default reports a missing
// key as an error: an emitter made by a script has none.)
Variant get_position_meta(const Ref<VFXEmitter> &p_emitter) {
	return p_emitter->has_meta(POSITION_META) ? p_emitter->get_meta(POSITION_META) : Variant();
}

} // namespace

EditorUndoRedoManager *vfx_begin_action(const String &p_name, Object *p_system, UndoRedo::MergeMode p_merge_mode) {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_name, p_merge_mode, p_system);
	undo_redo->force_fixed_history();
	return undo_redo;
}

// Static helpers.

const char *VFXGraph::get_output_class(int p_type) {
	switch (p_type) {
		case 0:
			return "VFXOutputBillboard";
		case 1:
			return "VFXOutputMesh";
		case 2:
			return "VFXOutputRibbon";
	}
	return "";
}

String VFXGraph::get_output_type_name(int p_type) {
	switch (p_type) {
		case 0:
			return TTR("Billboard");
		case 1:
			return TTR("Mesh");
		case 2:
			return TTR("Ribbon");
	}
	return String();
}

String VFXGraph::format_number(double p_value) {
	return String::num(p_value, 3);
}

String VFXGraph::get_emitter_display_name(const Ref<VFXEmitter> &p_emitter, int p_index) {
	const String name = p_emitter->get_emitter_name();
	return name.is_empty() ? vformat(TTR("Emitter %d"), p_index + 1) : name;
}

// System.

void VFXGraph::set_system(const Ref<VFXSystem> &p_system) {
	if (system == p_system) {
		return;
	}
	const Callable on_changed = callable_mp(this, &VFXGraph::_system_changed);
	const Callable on_constant_changed = callable_mp(this, &VFXGraph::_operator_constant_changed);
	if (system.is_valid()) {
		system->disconnect_changed(on_changed);
		system->disconnect(SNAME("shaders_changed"), on_changed);
		system->disconnect(SNAME("operator_constant_changed"), on_constant_changed);
	}
	system = p_system;
	if (system.is_valid()) {
		system->connect_changed(on_changed);
		// A compile can change the errors.
		system->connect(SNAME("shaders_changed"), on_changed);
		// A constant is shown on its operator's node, rewritten in place (it is no `changed`).
		system->connect(SNAME("operator_constant_changed"), on_constant_changed);
	}
	selected_block = ObjectID();
	initial_scroll_pending = system.is_valid();
	// Nodes of the previous system must not be selected in the new one.
	for (Column &column : columns) {
		for (GraphNode *node : column.nodes) {
			if (node) {
				node->set_selected(false);
			}
		}
	}
	_rebuild();
}

Ref<VFXSystem> VFXGraph::get_system() const {
	return system;
}

void VFXGraph::_system_changed() {
	_queue_rebuild(false);
}

void VFXGraph::_operator_constant_changed(const Ref<VFXEmitter> &p_emitter, int p_operator, const StringName &p_port) {
	graph_operators->update_constant_labels(p_emitter, p_operator);
}

void VFXGraph::queue_rebuild() {
	_queue_rebuild(true);
}

void VFXGraph::_queue_rebuild(bool p_forced) {
	rebuild_forced = rebuild_forced || p_forced;
	if (rebuild_queued) {
		return;
	}
	rebuild_queued = true;
	// Deferred and coalesced: `changed` is emitted several times by one undo/redo action, and
	// possibly by a control of a node that the rebuild frees.
	callable_mp(this, &VFXGraph::_process_queued_rebuild).call_deferred();
}

void VFXGraph::_process_queued_rebuild() {
	if (!rebuild_queued) {
		return; // set_system() rebuilt in the meantime.
	}
	// Most edits (a slider dragged in the Inspector) change nothing the graph shows: keep the
	// nodes, their popups and the focus as they are.
	if (!rebuild_forced && _compute_signature() == shown_signature) {
		rebuild_queued = false;
		return;
	}
	_rebuild();
}

String VFXGraph::_compute_signature() {
	if (system.is_null()) {
		return String();
	}
	const int count = system->get_emitter_count();
	String ret = itos(count);
	for (int i = 0; i < count; i++) {
		const Ref<VFXEmitter> emitter = system->get_emitter(i);
		ret += vformat("\n%d|%s|%d|%d|%s|%d|%d|%s|%d|%d|%s|%s", uint64_t(emitter->get_instance_id()), emitter->get_emitter_name(), int(emitter->is_enabled()), int(emitter->get_spawn_mode()),
				format_number(emitter->get_rate()), emitter->get_capacity(), emitter->get_event_target(), format_number(emitter->get_lifetime()),
				int(emitter->get_event_trigger()), emitter->get_burst_count(), format_number(emitter->get_event_interval()), get_position_meta(emitter).stringify());
		for (int b = 0; b < emitter->get_burst_count(); b++) {
			ret += "|" + itos(emitter->get_burst_amount(b));
		}
		const Ref<VFXOutput> output = emitter->get_output();
		ret += output.is_valid() ? vformat("|%s#%d", output->get_class_name(), uint64_t(output->get_instance_id())) : String("|-");
		for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
			ret += "|[";
			for (const Ref<VFXBlock> &block : emitter->get_blocks(stage)) {
				ret += vformat("%d:%s:%d,", uint64_t(block->get_instance_id()), block->get_block_name(), int(block->is_enabled()));
			}
			ret += "]";
		}
		for (const VFXCompileError &error : system->get_emitter_error_entries(i)) {
			ret += vformat("|%d:%s", int(error.source), error.message);
			for (const VFXCompileError::Block &source : error.blocks) {
				ret += vformat(":%d.%d.%d", int(source.stage), source.index, uint64_t(source.block));
			}
			for (const int id : error.operators) {
				ret += vformat(":o%d", id);
			}
		}
	}
	graph_operators->append_signature(ret);
	return ret;
}

Ref<VFXEmitter> VFXGraph::_get_emitter(int p_index) const {
	if (system.is_null() || p_index < 0 || p_index >= system->get_emitter_count()) {
		return Ref<VFXEmitter>();
	}
	return system->get_emitter(p_index);
}

bool VFXGraph::_find_node(const StringName &p_name, int &r_column, Context &r_context) const {
	for (uint32_t i = 0; i < columns.size(); i++) {
		for (int c = 0; c < CONTEXT_MAX; c++) {
			if (columns[i].nodes[c] && columns[i].nodes[c]->get_name() == p_name) {
				r_column = i;
				r_context = Context(c);
				return true;
			}
		}
	}
	return false;
}

const LocalVector<VFXGraph::BlockType> &VFXGraph::_get_block_types() {
	if (!block_types.is_empty()) {
		return block_types;
	}
	LocalVector<StringName> classes;
	ClassDB::get_inheriters_from_class(SNAME("VFXBlock"), classes);
	for (const StringName &class_name : classes) {
		if (!ClassDB::can_instantiate(class_name) || !ClassDB::is_class_exposed(class_name)) {
			continue;
		}
		Object *object = ClassDB::instantiate(class_name);
		Ref<VFXBlock> block = Object::cast_to<VFXBlock>(object);
		if (block.is_null()) {
			if (object) {
				memdelete(object);
			}
			continue;
		}
		BlockType type;
		type.class_name = class_name;
		type.name = block->get_block_name();
		type.stages = block->get_supported_stages();
		block_types.push_back(type);
	}
	struct NameSort {
		bool operator()(const BlockType &p_a, const BlockType &p_b) const {
			return p_a.name.naturalnocasecmp_to(p_b.name) < 0;
		}
	};
	block_types.sort_custom<NameSort>();
	return block_types;
}

PackedStringArray VFXGraph::get_block_classes(int p_stage) {
	PackedStringArray ret;
	for (const BlockType &type : _get_block_types()) {
		if (type.stages & uint32_t(p_stage)) {
			ret.push_back(type.class_name);
		}
	}
	return ret;
}

// Building.

void VFXGraph::_rebuild() {
	rebuild_queued = false;
	rebuild_forced = false;
	shown_signature = _compute_signature();

	// The nodes are recreated: remember the selection by emitter and context.
	LocalVector<SelectedNode> selection;
	for (const Column &column : columns) {
		for (int c = 0; c < CONTEXT_MAX; c++) {
			if (column.nodes[c] && column.nodes[c]->is_selected()) {
				SelectedNode selected;
				selected.emitter = column.emitter;
				selected.context = Context(c);
				selection.push_back(selected);
			}
		}
	}

	const bool was_updating = updating;
	updating = true;

	clear_connections();
	// The old nodes are freed at the end of the frame, not here: a rebuild can run inside a
	// GraphEdit callback that iterates the children (set_system() from a selection that
	// inspects another object), or a signal of one of their own controls. Until then they are
	// hidden and renamed, so the new nodes get the stable names.
	for (Column &column : columns) {
		for (GraphNode *&node : column.nodes) {
			if (node) {
				node->set_name(vformat("_removed_%d", uint64_t(node->get_instance_id())));
				node->hide();
				node->queue_free();
				node = nullptr;
			}
		}
	}
	columns.clear();
	block_buttons.clear();
	graph_operators->clear();
	if (drop_marker.row.is_valid()) {
		_clear_drop_marker();
	}

	bool block_found = false;
	if (system.is_valid()) {
		const int count = system->get_emitter_count();
		for (int i = 0; i < count; i++) {
			_build_column(i);
			const Ref<VFXEmitter> emitter = system->get_emitter(i);
			for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
				for (const Ref<VFXBlock> &block : emitter->get_blocks(stage)) {
					block_found = block_found || block->get_instance_id() == selected_block;
				}
			}
		}
		// Event links. Invalid targets (out of range, the emitter itself) are not drawn; the
		// validation reports them.
		for (int i = 0; i < count; i++) {
			const int target = system->get_emitter(i)->get_event_target();
			if (target >= 0 && target < count && target != i) {
				connect_node(columns[i].nodes[CONTEXT_UPDATE]->get_name(), 0, columns[target].nodes[CONTEXT_SPAWN]->get_name(), 0);
			}
		}
		// The operator nodes and their links, selected again if they were.
		graph_operators->build_nodes();
		for (const SelectedNode &selected : selection) {
			for (Column &column : columns) {
				if (column.emitter == selected.emitter) {
					column.nodes[selected.context]->set_selected(true);
				}
			}
		}
	}
	if (!block_found) {
		selected_block = ObjectID();
	}

	_layout();
	updating = was_updating;

	_update_block_highlight();
	queue_redraw();
	if (initial_scroll_pending) {
		// After GraphEdit has taken in the new nodes (deferred), so the scroll range fits them.
		callable_mp(this, &VFXGraph::_apply_initial_scroll).call_deferred();
	}

	// A new emitter is selected (and so inspected) once its column exists.
	const ObjectID new_emitter = select_after_rebuild;
	select_after_rebuild = ObjectID();
	for (uint32_t i = 0; i < columns.size(); i++) {
		if (new_emitter.is_valid() && columns[i].emitter == new_emitter) {
			select_context(i, CONTEXT_SPAWN);
			return; // Emitted `selection_changed`.
		}
	}
	// So is a new operator, once its node exists.
	int operator_column = -1;
	int operator_id = -1;
	if (graph_operators->take_select_after_rebuild(operator_column, operator_id)) {
		select_operator(operator_column, operator_id);
		return; // Emitted `selection_changed`.
	}
	emit_signal(SNAME("selection_changed"));
}

GraphNode *VFXGraph::_add_context_node(int p_column, Context p_context, const String &p_title) {
	GraphNode *node = memnew(GraphNode);
	node->set_name(vformat("e%d_%s", p_column, CONTEXT_KEYS[p_context]));
	node->set_title(p_title);
	node->set_custom_minimum_size(Size2(NODE_MIN_WIDTH * EDSCALE, 0));
	node->connect(SNAME("position_offset_changed"), callable_mp(this, &VFXGraph::_node_moved).bind(p_column, int(p_context)));
	node->connect(SceneStringName(resized), callable_mp(this, &VFXGraph::_queue_layout));
	node->connect(SceneStringName(item_rect_changed), callable_mp((CanvasItem *)this, &CanvasItem::queue_redraw));
	node->set_drag_forwarding(Callable(), callable_mp(this, &VFXGraph::_outside_rows_can_drop_data), Callable());
	add_child(node);
	columns[p_column].nodes[p_context] = node;
	return node;
}

void VFXGraph::_build_column(int p_index) {
	const Ref<VFXEmitter> emitter = system->get_emitter(p_index);
	Column column;
	column.emitter = emitter->get_instance_id();
	column.origin = _get_saved_position(p_index);
	columns.push_back(column);

	const Color dim_color = get_theme_color(SNAME("font_disabled_color"), EditorStringName(Editor));

	// Spawn: the emitter name carries the event input; then the spawn settings.
	GraphNode *spawn = _add_context_node(p_index, CONTEXT_SPAWN, TTR("Spawn"));
	Label *name_label = memnew(Label);
	name_label->set_text(get_emitter_display_name(emitter, p_index) + (emitter->is_enabled() ? String() : " " + TTR("(disabled)")));
	name_label->set_theme_type_variation(SNAME("HeaderSmall"));
	name_label->set_tooltip_text(TTR("Event input: drag an event link from another emitter's Update node here."));
	name_label->set_mouse_filter(MOUSE_FILTER_PASS);
	spawn->add_child(name_label);
	columns[p_index].name_label = name_label;

	const auto add_info = [](GraphNode *p_node, const String &p_text) {
		Label *label = memnew(Label);
		label->set_text(p_text);
		p_node->add_child(label);
	};
	add_info(spawn, vformat(TTR("Mode: %s"), get_spawn_mode_name(emitter->get_spawn_mode())));
	switch (emitter->get_spawn_mode()) {
		case VFXEmitter::SPAWN_RATE: {
			add_info(spawn, vformat(TTR("Rate: %s /s"), format_number(emitter->get_rate())));
		} break;
		case VFXEmitter::SPAWN_BURST: {
			int particles = 0;
			for (int i = 0; i < emitter->get_burst_count(); i++) {
				particles += emitter->get_burst_amount(i);
			}
			add_info(spawn, vformat(TTR("Bursts: %d (%d particles)"), emitter->get_burst_count(), particles));
		} break;
		case VFXEmitter::SPAWN_EVENT: {
			String source = TTR("none");
			for (int i = 0; i < system->get_emitter_count(); i++) {
				if (i != p_index && system->get_emitter(i)->get_event_target() == p_index) {
					source = get_emitter_display_name(system->get_emitter(i), i);
					break;
				}
			}
			add_info(spawn, vformat(TTR("Spawned by: %s"), source));
		} break;
	}
	add_info(spawn, vformat(TTR("Capacity: %d"), emitter->get_capacity()));
	add_info(spawn, vformat(TTR("Lifetime: %s s"), format_number(emitter->get_lifetime())));
	spawn->set_slot(0, true, PORT_TYPE_EVENT, EVENT_PORT_COLOR, false, 0, Color());

	// Initialize.
	GraphNode *initialize = _add_context_node(p_index, CONTEXT_INITIALIZE, TTR("Initialize"));
	_add_block_rows(initialize, p_index, VFXBlock::STAGE_INIT);

	// Update: the event output, then the blocks.
	GraphNode *update = _add_context_node(p_index, CONTEXT_UPDATE, TTR("Update"));
	Label *event_label = memnew(Label);
	const int target = emitter->get_event_target();
	if (target >= 0 && target < system->get_emitter_count() && target != p_index) {
		String trigger;
		switch (emitter->get_event_trigger()) {
			case VFXEmitter::EVENT_ON_DEATH:
				trigger = TTR("On Death");
				break;
			case VFXEmitter::EVENT_ON_COLLISION:
				trigger = TTR("On Collision");
				break;
			case VFXEmitter::EVENT_INTERVAL:
				trigger = vformat(TTR("Every %s s"), format_number(emitter->get_event_interval()));
				break;
		}
		event_label->set_text(vformat(TTR("Event (%s): %s"), trigger, get_emitter_display_name(system->get_emitter(target), target)));
	} else {
		event_label->set_text(TTR("Event"));
		event_label->add_theme_color_override(SceneStringName(font_color), dim_color);
	}
	event_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
	event_label->set_tooltip_text(TTR("Event output: drag to another emitter's Spawn node to spawn its particles from this emitter's events."));
	event_label->set_mouse_filter(MOUSE_FILTER_PASS);
	update->add_child(event_label);
	update->set_slot(0, false, 0, Color(), true, PORT_TYPE_EVENT, EVENT_PORT_COLOR);
	_add_block_rows(update, p_index, VFXBlock::STAGE_UPDATE);

	// Output: the type selector.
	GraphNode *output = _add_context_node(p_index, CONTEXT_OUTPUT, TTR("Output"));
	OptionButton *type_button = memnew(OptionButton);
	type_button->set_accessibility_name(TTR("Output Type"));
	type_button->set_tooltip_text(TTR("Output Type"));
	int selected_type = -1;
	const Ref<VFXOutput> emitter_output = emitter->get_output();
	for (int i = 0; i < OUTPUT_TYPE_COUNT; i++) {
		type_button->add_item(get_output_type_name(i), i);
		if (emitter_output.is_valid() && emitter_output->get_class_name() == StringName(get_output_class(i))) {
			selected_type = i;
		}
	}
	// select() emits nothing; only a choice in the popup does.
	type_button->select(selected_type);
	// Clicks only: no keyboard focus is kept on it (keys then go to the graph), screen readers
	// can still reach it.
	type_button->set_focus_mode(FOCUS_ACCESSIBILITY);
	// By the emitter's identity: a popup left open across a rebuild must not change the emitter
	// that now has this column's index.
	type_button->connect(SceneStringName(item_selected), callable_mp(this, &VFXGraph::_output_type_selected).bind(emitter->get_instance_id()));
	output->add_child(type_button);

	_add_errors(p_index, system->get_emitter_error_entries(p_index));

	if (!emitter->is_enabled()) {
		for (GraphNode *node : columns[p_index].nodes) {
			node->set_modulate(Color(1, 1, 1, 0.6));
		}
	}
}

void VFXGraph::_add_block_rows(GraphNode *p_node, int p_column, VFXBlock::Stage p_stage) {
	const Ref<VFXEmitter> emitter = system->get_emitter(p_column);
	const Vector<Ref<VFXBlock>> &blocks = emitter->get_blocks(p_stage);

	if (blocks.is_empty()) {
		Label *empty = memnew(Label);
		empty->set_text(TTR("No blocks"));
		empty->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("font_disabled_color"), EditorStringName(Editor)));
		p_node->add_child(empty);
	}

	for (int i = 0; i < blocks.size(); i++) {
		const Ref<VFXBlock> &block = blocks[i];
		// The row takes the mouse, so pressing it never starts a node drag; dragging it moves
		// the block (drag forwarding on the row; its children pass the mouse on).
		HBoxContainer *row = memnew(HBoxContainer);
		row->set_mouse_filter(MOUSE_FILTER_STOP);
		row->connect(SceneStringName(draw), callable_mp(this, &VFXGraph::_draw_drop_marker).bind(row));
		row->set_drag_forwarding(
				callable_mp(this, &VFXGraph::_block_get_drag_data).bind(p_column, p_stage, i, row),
				callable_mp(this, &VFXGraph::_block_can_drop_data).bind(p_column, p_stage, i, row),
				callable_mp(this, &VFXGraph::_block_drop_data).bind(p_column, p_stage, i, row));
		p_node->add_child(row);

		// Shows or hides the block's inputs, below the row.
		const bool expanded = expanded_blocks.has(block->get_instance_id());
		LocalVector<VFXGraphOperators::BlockInputRow> inputs;
		VFXGraphOperators::get_block_input_rows(block.ptr(), true, inputs);
		Button *expand_button = memnew(Button);
		expand_button->set_flat(true);
		expand_button->set_button_icon(get_editor_theme_icon(expanded ? SNAME("GuiTreeArrowDown") : (is_layout_rtl() ? SNAME("GuiTreeArrowLeft") : SNAME("GuiTreeArrowRight"))));
		expand_button->set_tooltip_text(inputs.is_empty() ? TTR("This block has no inputs an operator can feed.") : (expanded ? TTR("Hide the block's inputs (the linked ones stay).") : TTR("Show the block's inputs.")));
		expand_button->set_accessibility_name(expanded ? TTR("Collapse Inputs") : TTR("Expand Inputs"));
		expand_button->set_disabled(inputs.is_empty());
		expand_button->set_focus_mode(FOCUS_ACCESSIBILITY);
		expand_button->set_mouse_filter(MOUSE_FILTER_PASS);
		expand_button->connect(SceneStringName(pressed), callable_mp(this, &VFXGraph::_block_expand_pressed).bind(p_column, p_stage, i));
		row->add_child(expand_button);

		TextureRect *handle = memnew(TextureRect);
		handle->set_texture(get_editor_theme_icon(SNAME("TripleBar")));
		handle->set_stretch_mode(TextureRect::STRETCH_KEEP_CENTERED);
		handle->set_default_cursor_shape(CURSOR_MOVE);
		handle->set_tooltip_text(TTR("Drag to reorder."));
		handle->set_mouse_filter(MOUSE_FILTER_PASS);
		row->add_child(handle);

		Button *name_button = memnew(Button);
		name_button->set_flat(true);
		name_button->set_text(block->get_block_name());
		name_button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
		name_button->set_h_size_flags(SIZE_EXPAND_FILL);
		name_button->set_tooltip_text(TTR("Select to edit the block in the Inspector; drag to reorder."));
		name_button->set_mouse_filter(MOUSE_FILTER_PASS);
		if (!block->is_enabled()) {
			name_button->set_modulate(Color(1, 1, 1, 0.5));
		}
		name_button->connect(SceneStringName(pressed), callable_mp(this, &VFXGraph::_block_pressed).bind(p_column, p_stage, i));
		row->add_child(name_button);
		BlockButton entry;
		entry.block = block->get_instance_id();
		entry.button = name_button;
		entry.column = p_column;
		entry.stage = p_stage;
		entry.index = i;
		block_buttons.push_back(entry);

		CheckBox *enabled_check = memnew(CheckBox);
		enabled_check->set_pressed_no_signal(block->is_enabled());
		enabled_check->set_tooltip_text(TTR("Enable"));
		enabled_check->set_accessibility_name(TTR("Enable"));
		enabled_check->set_mouse_filter(MOUSE_FILTER_PASS);
		enabled_check->connect(SceneStringName(toggled), callable_mp(this, &VFXGraph::_block_toggled).bind(p_column, p_stage, i));
		row->add_child(enabled_check);

		Button *remove_button = memnew(Button);
		remove_button->set_flat(true);
		remove_button->set_button_icon(get_editor_theme_icon(SNAME("Remove")));
		remove_button->set_tooltip_text(TTR("Remove Block"));
		remove_button->set_accessibility_name(TTR("Remove Block"));
		remove_button->set_mouse_filter(MOUSE_FILTER_PASS);
		remove_button->connect(SceneStringName(pressed), callable_mp(this, &VFXGraph::_block_remove_pressed).bind(p_column, p_stage, i));
		row->add_child(remove_button);

		graph_operators->add_block_input_rows(p_node, p_column, p_stage, i, expanded);
	}

	MenuButton *add_button = memnew(MenuButton);
	add_button->set_text(TTR("Add Block"));
	add_button->set_flat(false);
	add_button->set_button_icon(get_editor_theme_icon(SNAME("Add")));
	add_button->set_accessibility_name(TTR("Add Block"));
	PopupMenu *popup = add_button->get_popup();
	add_button->connect(SNAME("about_to_popup"), callable_mp(this, &VFXGraph::_fill_add_block_menu).bind(popup, int(p_stage)));
	popup->connect(SceneStringName(id_pressed), callable_mp(this, &VFXGraph::_add_block_id_pressed).bind(p_column, p_stage));
	p_node->add_child(add_button);
}

void VFXGraph::_fill_add_block_menu(PopupMenu *p_popup, int p_stage) {
	if (p_popup->get_item_count() > 0) {
		return;
	}
	const LocalVector<BlockType> &types = _get_block_types();
	for (uint32_t i = 0; i < types.size(); i++) {
		if (types[i].stages & uint32_t(p_stage)) {
			p_popup->add_item(types[i].name, i);
		}
	}
}

void VFXGraph::_add_errors(int p_column, const LocalVector<VFXCompileError> &p_errors) {
	if (p_errors.is_empty()) {
		return;
	}
	Column &column = columns[p_column];
	const Color error_color = get_theme_color(SNAME("error_color"), EditorStringName(Editor));
	PackedStringArray texts[CONTEXT_MAX];
	PackedStringArray all;
	const auto add_text = [&](int p_context, const String &p_message) {
		if (!texts[p_context].has(p_message)) {
			texts[p_context].push_back(p_message);
		}
	};
	for (const VFXCompileError &error : p_errors) {
		all.push_back(error.message);
		switch (error.source) {
			case VFXCompileError::SOURCE_OUTPUT: {
				add_text(CONTEXT_OUTPUT, error.message);
			} break;
			case VFXCompileError::SOURCE_BLOCKS: {
				// On the node of each block, and on the block's row.
				for (const VFXCompileError::Block &source : error.blocks) {
					add_text(source.stage == VFXBlock::STAGE_INIT ? CONTEXT_INITIALIZE : CONTEXT_UPDATE, error.message);
					for (BlockButton &entry : block_buttons) {
						if (entry.column == p_column && entry.stage == source.stage && entry.index == source.index && entry.block == source.block) {
							entry.errors.push_back(error.message);
						}
					}
				}
				if (error.blocks.is_empty()) {
					add_text(CONTEXT_SPAWN, error.message);
				}
			} break;
			case VFXCompileError::SOURCE_OPERATORS: {
				// On the operators' nodes (VFXGraphOperators); the emitter's if none of them is
				// shown.
				const Ref<VFXEmitter> emitter = _get_emitter(p_column);
				bool shown = false;
				for (const int id : error.operators) {
					shown = shown || (emitter.is_valid() && emitter->has_operator(id));
				}
				if (!shown) {
					add_text(CONTEXT_SPAWN, error.message);
				}
			} break;
			default: {
				// Event links, attribute space, the shader as a whole: the emitter's.
				add_text(CONTEXT_SPAWN, error.message);
			} break;
		}
	}
	for (BlockButton &entry : block_buttons) {
		if (entry.column == p_column && !entry.errors.is_empty()) {
			entry.button->set_tooltip_text(TTR("Select to edit the block in the Inspector; drag to reorder.") + "\n\n" + String("\n").join(entry.errors));
		}
	}
	for (int c = 0; c < CONTEXT_MAX; c++) {
		if (texts[c].is_empty()) {
			continue;
		}
		Label *label = memnew(Label);
		label->set_text(String("\n").join(texts[c]));
		label->add_theme_color_override(SceneStringName(font_color), error_color);
		label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		// Wraps at the node's width instead of widening it.
		label->set_custom_minimum_size(Size2(NODE_MIN_WIDTH * 0.5 * EDSCALE, 0));
		label->set_mouse_filter(MOUSE_FILTER_PASS);
		column.nodes[c]->add_child(label);
		column.error_labels[c] = label;
	}
	// The emitter's name heads the column.
	column.name_label->add_theme_color_override(SceneStringName(font_color), error_color);
	column.name_label->set_tooltip_text(TTR("This emitter has errors; it keeps playing its last good shader:") + "\n" + String("\n").join(all));
}

void VFXGraph::_apply_initial_scroll() {
	if (!initial_scroll_pending || system.is_null()) {
		initial_scroll_pending = false;
		return;
	}
	if (get_size().x <= 0 || get_size().y <= 0) {
		return; // Tried again once the graph has a size.
	}
	initial_scroll_pending = false;
	// The top-left of the columns sits just below and right of GraphEdit's zoom toolbar. A system
	// without emitters scrolls to where its first column will go (the default position of the
	// first emitter), so adding it does not move the view.
	Vector2 top_left = columns.is_empty() ? _get_saved_position(0) : columns[0].origin;
	for (const Column &column : columns) {
		top_left = top_left.min(column.origin);
	}
	// Operator nodes with a saved position may stand anywhere.
	top_left = graph_operators->get_top_left(top_left);
	float toolbar_bottom = 0.0;
	const Control *toolbar_panel = Object::cast_to<Control>(get_menu_hbox()->get_parent());
	if (toolbar_panel && toolbar_panel->is_visible()) {
		toolbar_bottom = toolbar_panel->get_position().y + MAX(toolbar_panel->get_size().y, toolbar_panel->get_combined_minimum_size().y);
	}
	const Vector2 margin = Vector2(16, 12) * EDSCALE;
	const Vector2 offset = top_left * EDSCALE * get_zoom() - Vector2(margin.x, toolbar_bottom + margin.y);
	// The first call lets GraphEdit fit its scroll range to the nodes, the second one lands.
	set_scroll_offset(offset);
	set_scroll_offset(offset);
}

void VFXGraph::_queue_layout() {
	if (layout_queued || updating) {
		return;
	}
	layout_queued = true;
	callable_mp(this, &VFXGraph::_layout).call_deferred();
}

void VFXGraph::_layout() {
	layout_queued = false;
	const bool was_updating = updating;
	updating = true;
	for (uint32_t i = 0; i < columns.size(); i++) {
		_layout_column(i);
	}
	graph_operators->layout();
	updating = was_updating;
	queue_redraw();
}

void VFXGraph::_layout_column(int p_column) {
	Column &column = columns[p_column];
	// All nodes of a column share a width, so the flow arrows are vertical.
	float width = 0.0;
	for (GraphNode *node : column.nodes) {
		width = MAX(width, node->get_combined_minimum_size().x);
	}
	Vector2 offset;
	for (int c = 0; c < CONTEXT_MAX; c++) {
		GraphNode *node = column.nodes[c];
		node->set_size(Size2(width, 0));
		column.offsets[c] = offset;
		node->set_position_offset(column.origin * EDSCALE + offset);
		offset.y += node->get_size().y + CONTEXT_GAP * EDSCALE;
	}
}

void VFXGraph::_update_block_highlight() {
	// The selected block in the accent colour, a block with errors in the error colour.
	const Color accent = get_theme_color(SNAME("accent_color"), EditorStringName(Editor));
	const Color error_color = get_theme_color(SNAME("error_color"), EditorStringName(Editor));
	for (const BlockButton &entry : block_buttons) {
		const bool selected = entry.block == selected_block;
		for (const StringName &name : { SceneStringName(font_color), SNAME("font_hover_color"), SNAME("font_focus_color"), SNAME("font_pressed_color"), SNAME("font_hover_pressed_color") }) {
			if (selected || !entry.errors.is_empty()) {
				entry.button->add_theme_color_override(name, selected ? accent : error_color);
			} else {
				entry.button->remove_theme_color_override(name);
			}
		}
	}
}

// Positions.

Vector2 VFXGraph::_get_saved_position(int p_index) const {
	const Ref<VFXEmitter> emitter = _get_emitter(p_index);
	if (emitter.is_valid()) {
		const Variant position = get_position_meta(emitter);
		if (position.get_type() == Variant::VECTOR2) {
			return position;
		}
	}
	return Vector2(p_index * COLUMN_SPACING, 0);
}

Vector2 VFXGraph::_find_free_position(const Vector2 &p_from) const {
	Vector2 position = p_from + Vector2(COLUMN_SPACING, 0);
	const int count = system.is_valid() ? system->get_emitter_count() : 0;
	bool moved = true;
	while (moved) {
		moved = false;
		for (int i = 0; i < count; i++) {
			const Vector2 other = _get_saved_position(i);
			if (Math::abs(other.x - position.x) < COLUMN_SPACING * 0.9 && Math::abs(other.y - position.y) < COLUMN_SPACING * 2.0) {
				position.x = other.x + COLUMN_SPACING;
				moved = true;
			}
		}
	}
	return position;
}

String VFXGraph::_make_unique_emitter_name(const String &p_base) const {
	// "Name 3" continues from 3; a name without a number starts at 2 (the original is the 1st).
	String stem = p_base;
	int first = 2;
	int digits = p_base.length();
	while (digits > 0 && is_digit(p_base[digits - 1])) {
		digits--;
	}
	if (digits > 1 && digits < p_base.length() && p_base[digits - 1] == ' ') {
		stem = p_base.substr(0, digits - 1);
		first = p_base.substr(digits).to_int() + 1;
	}
	// The names as the graph shows them: an unnamed emitter shows as "Emitter <n>".
	HashSet<String> names;
	const int count = system.is_valid() ? system->get_emitter_count() : 0;
	for (int i = 0; i < count; i++) {
		names.insert(get_emitter_display_name(system->get_emitter(i), i));
	}
	if (!names.has(p_base) && p_base != stem) {
		return p_base;
	}
	for (int n = first;; n++) {
		const String candidate = vformat("%s %d", stem, n);
		if (!names.has(candidate)) {
			return candidate;
		}
	}
}

void VFXGraph::_commit_positions() {
	if (system.is_null()) {
		return;
	}
	struct Move {
		Ref<VFXEmitter> emitter;
		Vector2 position;
		Vector2 delta; // From the saved place.
	};
	LocalVector<Move> moved;
	// By emitter, not index: the columns can be a frame behind the system (an emitter added,
	// removed or moved this frame, its rebuild still queued), and the drag still counts.
	for (Column &column : columns) {
		if (!column.dragged) {
			continue;
		}
		column.dragged = false;
		for (int i = 0; i < system->get_emitter_count(); i++) {
			const Ref<VFXEmitter> emitter = system->get_emitter(i);
			if (emitter->get_instance_id() == column.emitter) {
				if (column.origin != _get_saved_position(i)) {
					moved.push_back({ emitter, column.origin, column.origin - _get_saved_position(i) });
				}
				break;
			}
		}
	}
	// And the operator nodes dragged (alone, or selected with a node of a column): one action.
	LocalVector<VFXGraphOperators::PositionChange> operator_moves;
	graph_operators->take_moved_nodes(operator_moves);
	if (moved.is_empty() && operator_moves.is_empty()) {
		return;
	}
	// Named by what was moved, not by the operators that follow their column.
	String action;
	if (operator_moves.is_empty()) {
		action = moved.size() == 1 ? TTR("Move VFX Emitter") : TTR("Move VFX Emitters");
	} else if (moved.is_empty()) {
		action = operator_moves.size() == 1 ? TTR("Move VFX Operator") : TTR("Move VFX Operators");
	} else {
		action = TTR("Move VFX Nodes");
	}
	// The placed operators of a moved column go with it, except the ones dragged by themselves
	// (they move once, by their own drag).
	if (!moved.is_empty()) {
		HashSet<ObjectID> dragged;
		for (const VFXGraphOperators::PositionChange &move : operator_moves) {
			dragged.insert(move.op->get_instance_id());
		}
		for (const Move &move : moved) {
			VFXGraphOperators::get_column_follow_moves(move.emitter, move.delta, dragged, operator_moves);
		}
	}
	EditorUndoRedoManager *undo_redo = vfx_begin_action(action, system.ptr());
	for (const Move &move : moved) {
		// No metadata yet: undo removes it again (setting null removes metadata).
		undo_redo->add_do_method(move.emitter.ptr(), "set_meta", POSITION_META, move.position);
		undo_redo->add_undo_method(move.emitter.ptr(), "set_meta", POSITION_META, get_position_meta(move.emitter));
	}
	for (const VFXGraphOperators::PositionChange &move : operator_moves) {
		undo_redo->add_do_method(move.op.ptr(), "set_meta", POSITION_META, move.position);
		undo_redo->add_undo_method(move.op.ptr(), "set_meta", POSITION_META, move.old_position);
	}
	// Metadata does not emit `changed`: the graph follows undo and redo by itself.
	undo_redo->add_do_method(this, "queue_rebuild");
	undo_redo->add_undo_method(this, "queue_rebuild");
	undo_redo->commit_action();
}

void VFXGraph::set_emitter_position(int p_index, const Vector2 &p_position) {
	ERR_FAIL_COND(system.is_null());
	ERR_FAIL_INDEX(p_index, int(columns.size()));
	const Vector2 old_origin = columns[p_index].origin;
	columns[p_index].origin = p_position;
	columns[p_index].dragged = true;
	const bool was_updating = updating;
	updating = true;
	graph_operators->follow_column(p_index, p_position - old_origin);
	_layout_column(p_index);
	graph_operators->layout();
	updating = was_updating;
	queue_redraw();
	_commit_positions();
}

Vector2 VFXGraph::get_emitter_position(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, int(columns.size()), Vector2());
	return columns[p_index].origin;
}

// Operators (VFXGraphOperators makes the actions).

int VFXGraph::add_operator(int p_emitter, const StringName &p_class, const Vector2 &p_position) {
	ERR_FAIL_COND_V(system.is_null(), -1);
	ERR_FAIL_INDEX_V(p_emitter, system->get_emitter_count(), -1);
	return graph_operators->add_operator(p_emitter, p_class, p_position);
}

void VFXGraph::remove_operators(int p_emitter, const PackedInt32Array &p_ids) {
	ERR_FAIL_COND(system.is_null());
	ERR_FAIL_INDEX(p_emitter, system->get_emitter_count());
	graph_operators->remove_operators(p_emitter, p_ids);
}

void VFXGraph::connect_operators(int p_emitter, int p_from, const StringName &p_from_port, int p_to, const StringName &p_to_port) {
	ERR_FAIL_COND(system.is_null());
	ERR_FAIL_INDEX(p_emitter, system->get_emitter_count());
	graph_operators->connect_operators(p_emitter, p_from, p_from_port, p_to, p_to_port);
}

void VFXGraph::disconnect_operator_input(int p_emitter, int p_operator, const StringName &p_port) {
	ERR_FAIL_COND(system.is_null());
	ERR_FAIL_INDEX(p_emitter, system->get_emitter_count());
	graph_operators->disconnect_operator_input(p_emitter, p_operator, p_port);
}

void VFXGraph::link_block_property(int p_emitter, int p_stage, int p_block, const StringName &p_property, int p_from, const StringName &p_from_port) {
	ERR_FAIL_COND(system.is_null());
	ERR_FAIL_INDEX(p_emitter, system->get_emitter_count());
	graph_operators->link_block_property(p_emitter, p_stage, p_block, p_property, p_from, p_from_port);
}

void VFXGraph::unlink_block_property(int p_emitter, int p_stage, int p_block, const StringName &p_property) {
	ERR_FAIL_COND(system.is_null());
	ERR_FAIL_INDEX(p_emitter, system->get_emitter_count());
	graph_operators->unlink_block_property(p_emitter, p_stage, p_block, p_property);
}

void VFXGraph::set_operator_position(int p_emitter, int p_operator, const Vector2 &p_position) {
	ERR_FAIL_COND(system.is_null());
	ERR_FAIL_INDEX(p_emitter, system->get_emitter_count());
	graph_operators->set_operator_position(p_emitter, p_operator, p_position);
}

Vector2 VFXGraph::get_operator_position(int p_emitter, int p_operator) const {
	ERR_FAIL_COND_V(system.is_null(), Vector2());
	ERR_FAIL_INDEX_V(p_emitter, system->get_emitter_count(), Vector2());
	return graph_operators->get_operator_position(p_emitter, p_operator);
}

bool VFXGraph::can_connect(int p_emitter, int p_from, const StringName &p_from_port, int p_to, const StringName &p_to_port) const {
	if (system.is_null() || p_emitter < 0 || p_emitter >= system->get_emitter_count()) {
		return false;
	}
	return graph_operators->can_connect(p_emitter, p_from, p_from_port, p_to, p_to_port);
}

PackedStringArray VFXGraph::get_operator_classes() const {
	return VFXGraphOperators::get_operator_classes();
}

PopupMenu *VFXGraph::get_add_operator_menu() {
	return graph_operators->get_add_menu();
}

// Input from the graph.

void VFXGraph::_node_moved(int p_column, int p_context) {
	if (updating) {
		return;
	}
	ERR_FAIL_INDEX(p_column, int(columns.size()));
	// A dragged node takes the rest of its column along.
	Column &column = columns[p_column];
	const Vector2 old_origin = column.origin;
	column.origin = (column.nodes[p_context]->get_position_offset() - column.offsets[p_context]) / EDSCALE;
	column.dragged = true;
	const bool was_updating = updating;
	updating = true;
	// The placed operators too (committed with the column when the drag ends).
	graph_operators->follow_column(p_column, column.origin - old_origin);
	for (int c = 0; c < CONTEXT_MAX; c++) {
		if (c != p_context) {
			column.nodes[c]->set_position_offset(column.origin * EDSCALE + column.offsets[c]);
		}
	}
	// And the operator nodes that stand at their default place, beside it.
	graph_operators->layout();
	updating = was_updating;
	queue_redraw();
}

void VFXGraph::_end_node_move() {
	_commit_positions();
}

void VFXGraph::_node_selected(Node *p_node) {
	if (updating) {
		return;
	}
	int column = -1;
	Context context = CONTEXT_SPAWN;
	int operator_id = -1;
	if (graph_operators->find_operator_node(p_node->get_name(), column, operator_id)) {
		selected_block = ObjectID();
		_update_block_highlight();
		const Ref<VFXEmitter> emitter = _get_emitter(column);
		const Ref<VFXOperator> op = emitter.is_valid() ? emitter->get_operator(operator_id) : Ref<VFXOperator>();
		if (op.is_valid()) {
			emit_signal(SNAME("operator_selected"), op);
		}
		emit_signal(SNAME("selection_changed"));
		return;
	}
	if (!_find_node(p_node->get_name(), column, context)) {
		return;
	}
	selected_block = ObjectID();
	_update_block_highlight();
	if (context == CONTEXT_OUTPUT) {
		emit_signal(SNAME("output_selected"), column);
	} else {
		emit_signal(SNAME("emitter_selected"), column);
	}
	emit_signal(SNAME("selection_changed"));
}

void VFXGraph::_node_deselected(Node *p_node) {
	if (updating) {
		return;
	}
	int column = -1;
	Context context = CONTEXT_SPAWN;
	if (_find_node(p_node->get_name(), column, context) && selected_block.is_valid()) {
		// The block of a deselected node is no longer selected either.
		const Ref<VFXBlock> block = get_selected_block();
		const Ref<VFXEmitter> emitter = _get_emitter(column);
		if (block.is_valid() && emitter.is_valid() && context != CONTEXT_SPAWN && context != CONTEXT_OUTPUT) {
			const VFXBlock::Stage stage = context == CONTEXT_INITIALIZE ? VFXBlock::STAGE_INIT : VFXBlock::STAGE_UPDATE;
			if (emitter->get_blocks(stage).has(block)) {
				selected_block = ObjectID();
				_update_block_highlight();
			}
		}
	}
	emit_signal(SNAME("selection_changed"));
}

bool VFXGraph::is_node_hover_valid(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port) {
	if (graph_operators->is_operator_connection(p_from, p_from_port, p_to, p_to_port)) {
		// Within an emitter, of types that convert, closing no cycle.
		return graph_operators->is_hover_valid(p_from, p_from_port, p_to, p_to_port);
	}
	int from_column = -1;
	int to_column = -1;
	Context from_context = CONTEXT_SPAWN;
	Context to_context = CONTEXT_SPAWN;
	if (!_find_node(p_from, from_column, from_context) || !_find_node(p_to, to_column, to_context)) {
		return false;
	}
	// An emitter cannot spawn its own particles from its events.
	return from_context == CONTEXT_UPDATE && to_context == CONTEXT_SPAWN && from_column != to_column && GraphEdit::is_node_hover_valid(p_from, p_from_port, p_to, p_to_port);
}

void VFXGraph::_connection_request(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port) {
	if (graph_operators->is_operator_connection(p_from, p_from_port, p_to, p_to_port)) {
		// An event link cannot be waiting: it is the same drag.
		graph_operators->connection_request(p_from, p_from_port, p_to, p_to_port);
		return;
	}
	int source = -1;
	int target = -1;
	Context from_context = CONTEXT_SPAWN;
	Context to_context = CONTEXT_SPAWN;
	if (!_find_node(p_from, source, from_context) || !_find_node(p_to, target, to_context)) {
		return;
	}
	if (from_context != CONTEXT_UPDATE || to_context != CONTEXT_SPAWN || source == target) {
		return;
	}
	const Ref<VFXEmitter> emitter = _get_emitter(source);
	if (pending_disconnect.is_valid() && emitter.is_valid() && emitter->get_instance_id() == pending_disconnect) {
		// The link dragged off a Spawn port lands on another one (or back on its own): one action,
		// as connecting replaces the source's link.
		pending_disconnect = ObjectID();
		if (!_connect_event(source, target, TTR("Move VFX Event Link"))) {
			_queue_rebuild(true); // Nothing changed: the hidden link is shown again.
		}
		return;
	}
	_flush_pending_disconnect();
	connect_event(source, target);
}

void VFXGraph::_disconnection_request(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port) {
	if (graph_operators->is_operator_connection(p_from, p_from_port, p_to, p_to_port)) {
		// As with an event link: the unlink waits for the end of the drag, so dropping the link on
		// another input moves it in one action.
		_flush_pending_disconnect();
		if (graph_operators->begin_pending_disconnect(p_to, p_to_port)) {
			disconnect_node(p_from, p_from_port, p_to, p_to_port);
			rebuild_forced = true;
			callable_mp(this, &VFXGraph::_flush_pending_disconnect_if_idle).call_deferred();
		}
		return;
	}
	int source = -1;
	int target = -1;
	Context from_context = CONTEXT_SPAWN;
	Context to_context = CONTEXT_SPAWN;
	if (!_find_node(p_from, source, from_context) || !_find_node(p_to, target, to_context)) {
		return;
	}
	const Ref<VFXEmitter> emitter = _get_emitter(source);
	if (emitter.is_null() || emitter->get_event_target() != target) {
		return;
	}
	// GraphEdit asks for this when a link is grabbed at its Spawn port, then drags it on: the
	// action waits for the end of that drag, so moving the link to another Spawn port is one
	// action. The link is hidden meanwhile. Without a drag (a script), it is made next frame.
	_flush_pending_disconnect();
	pending_disconnect = emitter->get_instance_id();
	disconnect_node(p_from, p_from_port, p_to, p_to_port);
	// The next rebuild draws the links as they are then, even if the system looks unchanged.
	rebuild_forced = true;
	callable_mp(this, &VFXGraph::_flush_pending_disconnect_if_idle).call_deferred();
}

void VFXGraph::_connection_drag_started(const StringName &p_from, int p_from_port, bool p_is_output) {
	connection_dragging = true;
}

void VFXGraph::_connection_drag_ended() {
	connection_dragging = false;
	// Dropped on nothing (or on a port that takes no link): the link stays disconnected.
	_flush_pending_disconnect();
}

void VFXGraph::_flush_pending_disconnect_if_idle() {
	if (!connection_dragging) {
		_flush_pending_disconnect();
	}
}

void VFXGraph::_flush_pending_disconnect() {
	graph_operators->flush_pending_disconnect();
	if (pending_disconnect.is_null()) {
		return;
	}
	const ObjectID emitter_id = pending_disconnect;
	pending_disconnect = ObjectID();
	for (int i = 0; system.is_valid() && i < system->get_emitter_count(); i++) {
		if (system->get_emitter(i)->get_instance_id() == emitter_id) {
			disconnect_event(i);
			return;
		}
	}
}

void VFXGraph::_delete_nodes_request(const TypedArray<StringName> &p_nodes) {
	// Only operator nodes can be deleted; the columns go with the toolbar's "Remove Emitter".
	graph_operators->delete_nodes(p_nodes);
}

void VFXGraph::_popup_request(const Vector2 &p_position) {
	graph_operators->popup_add_menu(p_position);
}

void VFXGraph::_connection_to_empty(const StringName &p_from, int p_from_port, const Vector2 &p_release_position) {
	// An event link dropped on nothing makes nothing.
	graph_operators->popup_add_menu_from_output(p_from, p_from_port, p_release_position);
}

void VFXGraph::_connection_from_empty(const StringName &p_to, int p_to_port, const Vector2 &p_release_position) {
	graph_operators->popup_add_menu_to_input(p_to, p_to_port, p_release_position);
}

// Input from the controls inside the nodes.

void VFXGraph::_block_pressed(int p_column, int p_stage, int p_index) {
	select_block(p_column, p_stage, p_index);
}

void VFXGraph::_block_expand_pressed(int p_column, int p_stage, int p_index) {
	set_block_expanded(p_column, p_stage, p_index, !is_block_expanded(p_column, p_stage, p_index));
}

void VFXGraph::_block_toggled(bool p_pressed, int p_column, int p_stage, int p_index) {
	set_block_enabled(p_column, p_stage, p_index, p_pressed);
}

void VFXGraph::_block_remove_pressed(int p_column, int p_stage, int p_index) {
	remove_block(p_column, p_stage, p_index);
}

void VFXGraph::_add_block_id_pressed(int p_id, int p_column, int p_stage) {
	const LocalVector<BlockType> &types = _get_block_types();
	ERR_FAIL_UNSIGNED_INDEX(uint32_t(p_id), types.size());
	add_block(p_column, p_stage, types[p_id].class_name);
}

void VFXGraph::_output_type_selected(int p_index, ObjectID p_emitter) {
	for (int i = 0; system.is_valid() && i < system->get_emitter_count(); i++) {
		if (system->get_emitter(i)->get_instance_id() == p_emitter) {
			// set_output_type() makes no action for the type the emitter already has.
			set_output_type(i, get_output_class(p_index));
			return;
		}
	}
}

Variant VFXGraph::_block_get_drag_data(const Point2 &p_pos, int p_column, int p_stage, int p_index, Control *p_row) {
	const Ref<VFXEmitter> emitter = _get_emitter(p_column);
	if (emitter.is_null() || p_index >= emitter->get_blocks(VFXBlock::Stage(p_stage)).size()) {
		return Variant();
	}
	Dictionary drag_data;
	drag_data["type"] = DRAG_TYPE;
	drag_data["graph"] = uint64_t(get_instance_id());
	drag_data["emitter"] = p_column;
	drag_data["stage"] = p_stage;
	drag_data["index"] = p_index;

	Label *preview = memnew(Label);
	preview->set_text(emitter->get_blocks(VFXBlock::Stage(p_stage))[p_index]->get_block_name());
	set_drag_preview(preview);
	return drag_data;
}

bool VFXGraph::_accepts_block_drop(const Variant &p_data, int p_column, int p_stage) const {
	if (p_data.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary drag_data = p_data;
	// Blocks move within their own list only.
	return String(drag_data.get("type", String())) == DRAG_TYPE && uint64_t(drag_data.get("graph", 0)) == uint64_t(get_instance_id()) && int(drag_data.get("emitter", -1)) == p_column && int(drag_data.get("stage", 0)) == p_stage;
}

bool VFXGraph::_block_can_drop_data(const Point2 &p_pos, const Variant &p_data, int p_column, int p_stage, int p_index, Control *p_row) {
	if (!_accepts_block_drop(p_data, p_column, p_stage)) {
		if (drop_marker.row == p_row->get_instance_id()) {
			_clear_drop_marker();
		}
		return false;
	}
	// The line shows where the block lands, if it moves at all.
	const Dictionary drag_data = p_data;
	const int from = drag_data["index"];
	const bool after = p_pos.y > p_row->get_size().y * 0.5;
	const int gap = after ? p_index + 1 : p_index;
	if (gap == from || gap == from + 1) {
		_clear_drop_marker();
	} else if (drop_marker.row != p_row->get_instance_id() || drop_marker.after != after) {
		_clear_drop_marker();
		drop_marker.row = p_row->get_instance_id();
		drop_marker.after = after;
		drop_marker.column = p_column;
		drop_marker.stage = p_stage;
		drop_marker.gap = gap;
		p_row->queue_redraw();
	}
	return true;
}

bool VFXGraph::_outside_rows_can_drop_data(const Point2 &p_pos, const Variant &p_data) {
	// The drag is over the graph or a node, not over a row: no line.
	_clear_drop_marker();
	return false;
}

void VFXGraph::_block_drop_data(const Point2 &p_pos, const Variant &p_data, int p_column, int p_stage, int p_index, Control *p_row) {
	_clear_drop_marker();
	if (!_accepts_block_drop(p_data, p_column, p_stage)) {
		return;
	}
	const Dictionary drag_data = p_data;
	const int from = drag_data["index"];
	// The lower half of a row drops after it.
	const int gap = p_pos.y > p_row->get_size().y * 0.5 ? p_index + 1 : p_index;
	const int to = gap > from ? gap - 1 : gap;
	if (to != from) {
		move_block(p_column, p_stage, from, to);
	}
}

void VFXGraph::_clear_drop_marker() {
	Control *row = ObjectDB::get_instance<Control>(drop_marker.row);
	drop_marker = DropMarker();
	if (row) {
		row->queue_redraw();
	}
}

void VFXGraph::_draw_drop_marker(Control *p_row) {
	if (drop_marker.row != p_row->get_instance_id()) {
		return;
	}
	// A line across the row's top or bottom edge, where the block goes in.
	const float thickness = MAX(Math::round(2.0 * EDSCALE), 1.0);
	const float y = drop_marker.after ? p_row->get_size().y - thickness : 0.0;
	p_row->draw_rect(Rect2(0, y, p_row->get_size().x, thickness), get_theme_color(SNAME("accent_color"), EditorStringName(Editor)));
}

Dictionary VFXGraph::get_block_drop_marker() const {
	Dictionary ret;
	if (drop_marker.row.is_valid()) {
		ret["emitter"] = drop_marker.column;
		ret["stage"] = drop_marker.stage;
		ret["gap"] = drop_marker.gap;
	}
	return ret;
}

// Edit operations.

int VFXGraph::add_emitter() {
	ERR_FAIL_COND_V(system.is_null(), -1);
	const int count = system->get_emitter_count();

	Ref<VFXEmitter> emitter;
	emitter.instantiate();
	emitter->set_emitter_name(_make_unique_emitter_name(vformat("%s %d", TTR("Emitter"), count + 1)));
	Ref<VFXOutputBillboard> output;
	output.instantiate();
	emitter->set_output(output);
	// Right of the rightmost column.
	Vector2 position;
	for (int i = 0; i < count; i++) {
		const Vector2 other = _get_saved_position(i);
		if (i == 0 || other.x > position.x) {
			position = other;
		}
	}
	emitter->set_meta(POSITION_META, count > 0 ? _find_free_position(position) : Vector2());

	EditorUndoRedoManager *undo_redo = vfx_begin_action(TTR("Add VFX Emitter"), system.ptr());
	undo_redo->add_do_method(system.ptr(), "add_emitter", emitter, count);
	undo_redo->add_undo_method(system.ptr(), "remove_emitter", count);
	_add_undo_event_targets(undo_redo);
	undo_redo->commit_action();

	select_after_rebuild = emitter->get_instance_id();
	return count;
}

void VFXGraph::remove_emitter(int p_index) {
	ERR_FAIL_COND(system.is_null());
	ERR_FAIL_INDEX(p_index, system->get_emitter_count());
	const Ref<VFXEmitter> emitter = system->get_emitter(p_index);

	EditorUndoRedoManager *undo_redo = vfx_begin_action(TTR("Remove VFX Emitter"), system.ptr());
	undo_redo->add_do_method(system.ptr(), "remove_emitter", p_index);
	undo_redo->add_undo_method(system.ptr(), "add_emitter", emitter, p_index);
	// Removing rewrites the event targets of the other emitters, and adding it back does not
	// restore the links that pointed at it: restore every target exactly, after the add.
	_add_undo_event_targets(undo_redo);
	undo_redo->commit_action();
}

void VFXGraph::_add_undo_event_targets(EditorUndoRedoManager *p_undo_redo) {
	// After the undo's own add or remove, which remaps (or clears) them: a target one past the
	// last emitter is invalid before an add, valid after it, and cleared by removing it again.
	for (int i = 0; i < system->get_emitter_count(); i++) {
		const Ref<VFXEmitter> emitter = system->get_emitter(i);
		p_undo_redo->add_undo_property(emitter.ptr(), "event_target", emitter->get_event_target());
	}
}

Ref<VFXEmitter> VFXGraph::copy_emitter(const Ref<VFXEmitter> &p_source, const Vector2 &p_offset) {
	ERR_FAIL_COND_V(p_source.is_null(), Ref<VFXEmitter>());
	// A shallow copy shares the blocks and the output: copy them too. Their own built-in
	// subresources (curves, gradients) are copied; external ones (textures, meshes) are shared.
	Ref<VFXEmitter> copy = p_source->duplicate();
	for (const VFXBlock::Stage stage : { VFXBlock::STAGE_INIT, VFXBlock::STAGE_UPDATE }) {
		TypedArray<VFXBlock> blocks;
		for (const Ref<VFXBlock> &block : p_source->get_blocks(stage)) {
			blocks.push_back(block->duplicate_deep(RESOURCE_DEEP_DUPLICATE_INTERNAL));
		}
		if (stage == VFXBlock::STAGE_INIT) {
			copy->set_init_blocks(blocks);
		} else {
			copy->set_update_blocks(blocks);
		}
	}
	if (p_source->get_output().is_valid()) {
		copy->set_output(p_source->get_output()->duplicate_deep(RESOURCE_DEEP_DUPLICATE_INTERNAL));
	}
	// The operators keep their ids, so the links of the copied blocks and operators still match.
	Dictionary operators;
	for (const int id : p_source->get_operator_ids()) {
		operators[id] = p_source->get_operator(id)->duplicate_deep(RESOURCE_DEEP_DUPLICATE_INTERNAL);
	}
	copy->set_operators(operators);
	copy->set_next_operator_id(p_source->get_next_operator_id());
	// Placed operators move with the column (the copy is new: no undo needed). The others are laid
	// out under it anyway.
	for (const int id : copy->get_operator_ids()) {
		const Ref<VFXOperator> op = copy->get_operator(id);
		const Variant position = op->has_meta(POSITION_META) ? op->get_meta(POSITION_META) : Variant();
		if (position.get_type() == Variant::VECTOR2) {
			op->set_meta(POSITION_META, Vector2(position) + p_offset);
		}
	}
	return copy;
}

int VFXGraph::duplicate_emitter(int p_index) {
	ERR_FAIL_COND_V(system.is_null(), -1);
	ERR_FAIL_INDEX_V(p_index, system->get_emitter_count(), -1);
	const Ref<VFXEmitter> source = system->get_emitter(p_index);
	const int count = system->get_emitter_count();

	const Vector2 source_origin = _get_saved_position(p_index);
	const Vector2 origin = _find_free_position(source_origin);
	Ref<VFXEmitter> copy = copy_emitter(source, origin - source_origin);
	// A second link to the same target would be invalid (one source per target).
	copy->set_event_target(-1);
	copy->set_emitter_name(_make_unique_emitter_name(get_emitter_display_name(source, p_index)));
	copy->set_meta(POSITION_META, origin);

	EditorUndoRedoManager *undo_redo = vfx_begin_action(TTR("Duplicate VFX Emitter"), system.ptr());
	undo_redo->add_do_method(system.ptr(), "add_emitter", copy, count);
	undo_redo->add_undo_method(system.ptr(), "remove_emitter", count);
	_add_undo_event_targets(undo_redo);
	undo_redo->commit_action();

	select_after_rebuild = copy->get_instance_id();
	return count;
}

bool VFXGraph::add_block(int p_emitter, int p_stage, const StringName &p_class) {
	const Ref<VFXEmitter> emitter = _get_emitter(p_emitter);
	ERR_FAIL_COND_V(emitter.is_null(), false);
	ERR_FAIL_COND_V(p_stage != VFXBlock::STAGE_INIT && p_stage != VFXBlock::STAGE_UPDATE, false);
	if (!ClassDB::class_exists(p_class) || !ClassDB::is_parent_class(p_class, SNAME("VFXBlock")) || !ClassDB::can_instantiate(p_class)) {
		return false;
	}
	Object *object = ClassDB::instantiate(p_class);
	Ref<VFXBlock> block = Object::cast_to<VFXBlock>(object);
	if (block.is_null()) {
		if (object) {
			memdelete(object);
		}
		return false;
	}
	if (!(block->get_supported_stages() & uint32_t(p_stage))) {
		return false;
	}
	const int index = emitter->get_blocks(VFXBlock::Stage(p_stage)).size();

	EditorUndoRedoManager *undo_redo = vfx_begin_action(TTR("Add VFX Block"), system.ptr());
	undo_redo->add_do_method(emitter.ptr(), "add_block", p_stage, block, index);
	undo_redo->add_undo_method(emitter.ptr(), "remove_block", p_stage, index);
	undo_redo->commit_action();

	// Show the new block in the Inspector.
	select_block(p_emitter, p_stage, index);
	return true;
}

void VFXGraph::remove_block(int p_emitter, int p_stage, int p_index) {
	const Ref<VFXEmitter> emitter = _get_emitter(p_emitter);
	ERR_FAIL_COND(emitter.is_null());
	ERR_FAIL_COND(p_stage != VFXBlock::STAGE_INIT && p_stage != VFXBlock::STAGE_UPDATE);
	const Vector<Ref<VFXBlock>> &blocks = emitter->get_blocks(VFXBlock::Stage(p_stage));
	ERR_FAIL_INDEX(p_index, blocks.size());
	const Ref<VFXBlock> block = blocks[p_index];

	EditorUndoRedoManager *undo_redo = vfx_begin_action(TTR("Remove VFX Block"), system.ptr());
	undo_redo->add_do_method(emitter.ptr(), "remove_block", p_stage, p_index);
	undo_redo->add_undo_method(emitter.ptr(), "add_block", p_stage, block, p_index);
	undo_redo->commit_action();
}

void VFXGraph::move_block(int p_emitter, int p_stage, int p_from, int p_to) {
	const Ref<VFXEmitter> emitter = _get_emitter(p_emitter);
	ERR_FAIL_COND(emitter.is_null());
	ERR_FAIL_COND(p_stage != VFXBlock::STAGE_INIT && p_stage != VFXBlock::STAGE_UPDATE);
	const int count = emitter->get_blocks(VFXBlock::Stage(p_stage)).size();
	ERR_FAIL_INDEX(p_from, count);
	ERR_FAIL_INDEX(p_to, count);
	if (p_from == p_to) {
		return;
	}
	EditorUndoRedoManager *undo_redo = vfx_begin_action(TTR("Move VFX Block"), system.ptr());
	undo_redo->add_do_method(emitter.ptr(), "move_block", p_stage, p_from, p_to);
	undo_redo->add_undo_method(emitter.ptr(), "move_block", p_stage, p_to, p_from);
	undo_redo->commit_action();
}

void VFXGraph::set_block_enabled(int p_emitter, int p_stage, int p_index, bool p_enabled) {
	const Ref<VFXEmitter> emitter = _get_emitter(p_emitter);
	ERR_FAIL_COND(emitter.is_null());
	ERR_FAIL_COND(p_stage != VFXBlock::STAGE_INIT && p_stage != VFXBlock::STAGE_UPDATE);
	const Vector<Ref<VFXBlock>> &blocks = emitter->get_blocks(VFXBlock::Stage(p_stage));
	ERR_FAIL_INDEX(p_index, blocks.size());
	const Ref<VFXBlock> block = blocks[p_index];
	if (block->is_enabled() == p_enabled) {
		return;
	}
	EditorUndoRedoManager *undo_redo = vfx_begin_action(p_enabled ? TTR("Enable VFX Block") : TTR("Disable VFX Block"), system.ptr());
	undo_redo->add_do_property(block.ptr(), "enabled", p_enabled);
	undo_redo->add_undo_property(block.ptr(), "enabled", !p_enabled);
	undo_redo->commit_action();
}

void VFXGraph::connect_event(int p_source, int p_target) {
	_connect_event(p_source, p_target, TTR("Connect VFX Event"));
}

bool VFXGraph::_connect_event(int p_source, int p_target, const String &p_action) {
	ERR_FAIL_COND_V(system.is_null(), false);
	const int count = system->get_emitter_count();
	ERR_FAIL_INDEX_V(p_source, count, false);
	ERR_FAIL_INDEX_V(p_target, count, false);
	ERR_FAIL_COND_V_MSG(p_source == p_target, false, "An emitter cannot spawn its own particles from its events.");

	struct TargetChange {
		Ref<VFXEmitter> emitter;
		int from = -1;
		int to = -1;
	};
	LocalVector<TargetChange> changes;
	for (int i = 0; i < count; i++) {
		const Ref<VFXEmitter> emitter = system->get_emitter(i);
		const int old_target = emitter->get_event_target();
		// The target keeps one source: another emitter linked to it loses its link.
		const int new_target = i == p_source ? p_target : (old_target == p_target ? -1 : old_target);
		if (new_target != old_target) {
			TargetChange change;
			change.emitter = emitter;
			change.from = old_target;
			change.to = new_target;
			changes.push_back(change);
		}
	}
	const Ref<VFXEmitter> target = system->get_emitter(p_target);
	const VFXEmitter::SpawnMode old_mode = target->get_spawn_mode();
	if (changes.is_empty() && old_mode == VFXEmitter::SPAWN_EVENT) {
		return false;
	}

	EditorUndoRedoManager *undo_redo = vfx_begin_action(p_action, system.ptr());
	for (const TargetChange &change : changes) {
		undo_redo->add_do_property(change.emitter.ptr(), "event_target", change.to);
	}
	if (old_mode != VFXEmitter::SPAWN_EVENT) {
		undo_redo->add_do_property(target.ptr(), "spawn_mode", VFXEmitter::SPAWN_EVENT);
		undo_redo->add_undo_property(target.ptr(), "spawn_mode", old_mode);
	}
	for (const TargetChange &change : changes) {
		undo_redo->add_undo_property(change.emitter.ptr(), "event_target", change.from);
	}
	undo_redo->commit_action();
	return true;
}

void VFXGraph::disconnect_event(int p_source) {
	const Ref<VFXEmitter> emitter = _get_emitter(p_source);
	ERR_FAIL_COND(emitter.is_null());
	const int old_target = emitter->get_event_target();
	if (old_target == -1) {
		return;
	}
	// The target keeps its Event spawn mode; the validation reports it has no source.
	EditorUndoRedoManager *undo_redo = vfx_begin_action(TTR("Disconnect VFX Event"), system.ptr());
	undo_redo->add_do_property(emitter.ptr(), "event_target", -1);
	undo_redo->add_undo_property(emitter.ptr(), "event_target", old_target);
	undo_redo->commit_action();
}

void VFXGraph::set_output_type(int p_emitter, const StringName &p_class) {
	const Ref<VFXEmitter> emitter = _get_emitter(p_emitter);
	ERR_FAIL_COND(emitter.is_null());
	bool known = false;
	for (int i = 0; i < OUTPUT_TYPE_COUNT; i++) {
		known = known || p_class == StringName(get_output_class(i));
	}
	ERR_FAIL_COND_MSG(!known, vformat("\"%s\" is not an output type.", p_class));
	const Ref<VFXOutput> old_output = emitter->get_output();
	if (old_output.is_valid() && old_output->get_class_name() == p_class) {
		return;
	}
	Ref<VFXOutput> output = Object::cast_to<VFXOutput>(ClassDB::instantiate(p_class));
	ERR_FAIL_COND(output.is_null());

	EditorUndoRedoManager *undo_redo = vfx_begin_action(TTR("Change VFX Output Type"), system.ptr());
	undo_redo->add_do_property(emitter.ptr(), "output", output);
	undo_redo->add_undo_property(emitter.ptr(), "output", old_output);
	undo_redo->commit_action();
}

// Selection.

void VFXGraph::select_block(int p_emitter, int p_stage, int p_index) {
	const Ref<VFXEmitter> emitter = _get_emitter(p_emitter);
	ERR_FAIL_COND(emitter.is_null());
	ERR_FAIL_COND(p_stage != VFXBlock::STAGE_INIT && p_stage != VFXBlock::STAGE_UPDATE);
	const Vector<Ref<VFXBlock>> &blocks = emitter->get_blocks(VFXBlock::Stage(p_stage));
	ERR_FAIL_INDEX(p_index, blocks.size());
	const Ref<VFXBlock> block = blocks[p_index];

	// Select the node of the block too (if it is built yet), without inspecting the emitter.
	if (p_emitter < int(columns.size()) && columns[p_emitter].emitter == emitter->get_instance_id()) {
		const bool was_updating = updating;
		updating = true;
		set_selected(columns[p_emitter].nodes[p_stage == VFXBlock::STAGE_INIT ? CONTEXT_INITIALIZE : CONTEXT_UPDATE]);
		updating = was_updating;
	}
	// After the node: a listener of the node's selection may have selected another block.
	selected_block = block->get_instance_id();
	_update_block_highlight();
	emit_signal(SNAME("block_selected"), block);
	emit_signal(SNAME("selection_changed"));
}

Ref<VFXBlock> VFXGraph::get_selected_block() const {
	return Ref<VFXBlock>(ObjectDB::get_instance<VFXBlock>(selected_block));
}

void VFXGraph::select_context(int p_emitter, int p_context) {
	ERR_FAIL_INDEX(p_emitter, int(columns.size()));
	ERR_FAIL_INDEX(p_context, CONTEXT_MAX);
	// As a click on the node does.
	set_selected(columns[p_emitter].nodes[p_context]);
}

void VFXGraph::select_operator(int p_emitter, int p_operator) {
	ERR_FAIL_INDEX(p_emitter, int(columns.size()));
	GraphNode *node = graph_operators->get_operator_node(p_emitter, p_operator);
	ERR_FAIL_NULL_MSG(node, vformat("The emitter %d has no operator node %d.", p_emitter, p_operator));
	// As a click on the node does.
	set_selected(node);
}

void VFXGraph::set_block_expanded(int p_emitter, int p_stage, int p_index, bool p_expanded) {
	const Ref<VFXEmitter> emitter = _get_emitter(p_emitter);
	ERR_FAIL_COND(emitter.is_null());
	ERR_FAIL_COND(p_stage != VFXBlock::STAGE_INIT && p_stage != VFXBlock::STAGE_UPDATE);
	const Vector<Ref<VFXBlock>> &blocks = emitter->get_blocks(VFXBlock::Stage(p_stage));
	ERR_FAIL_INDEX(p_index, blocks.size());
	const ObjectID block = blocks[p_index]->get_instance_id();
	if (expanded_blocks.has(block) == p_expanded) {
		return;
	}
	if (p_expanded) {
		expanded_blocks.insert(block);
	} else {
		expanded_blocks.erase(block);
	}
	// Deferred: the arrow pressed is a control of the node the rebuild frees.
	_queue_rebuild(true);
}

bool VFXGraph::is_block_expanded(int p_emitter, int p_stage, int p_index) const {
	const Ref<VFXEmitter> emitter = _get_emitter(p_emitter);
	ERR_FAIL_COND_V(emitter.is_null(), false);
	ERR_FAIL_COND_V(p_stage != VFXBlock::STAGE_INIT && p_stage != VFXBlock::STAGE_UPDATE, false);
	const Vector<Ref<VFXBlock>> &blocks = emitter->get_blocks(VFXBlock::Stage(p_stage));
	ERR_FAIL_INDEX_V(p_index, blocks.size(), false);
	return expanded_blocks.has(blocks[p_index]->get_instance_id());
}

int VFXGraph::get_selected_emitter() const {
	if (system.is_null()) {
		return -1;
	}
	const Ref<VFXBlock> block = get_selected_block();
	if (block.is_valid()) {
		for (int i = 0; i < system->get_emitter_count(); i++) {
			const Ref<VFXEmitter> emitter = system->get_emitter(i);
			if (emitter->get_blocks(VFXBlock::STAGE_INIT).has(block) || emitter->get_blocks(VFXBlock::STAGE_UPDATE).has(block)) {
				return i;
			}
		}
	}
	for (uint32_t i = 0; i < columns.size(); i++) {
		for (GraphNode *node : columns[i].nodes) {
			if (node && node->is_selected() && int(i) < system->get_emitter_count() && system->get_emitter(i)->get_instance_id() == columns[i].emitter) {
				return i;
			}
		}
	}
	const int column = graph_operators->get_selected_column();
	if (column >= 0 && column < int(columns.size()) && column < system->get_emitter_count() && system->get_emitter(column)->get_instance_id() == columns[column].emitter) {
		return column;
	}
	return -1;
}

// Introspection.

GraphNode *VFXGraph::get_context_node(int p_emitter, int p_context) const {
	ERR_FAIL_INDEX_V(p_emitter, int(columns.size()), nullptr);
	ERR_FAIL_INDEX_V(p_context, CONTEXT_MAX, nullptr);
	return columns[p_emitter].nodes[p_context];
}

PackedStringArray VFXGraph::get_add_block_menu_items(int p_emitter, int p_stage) {
	PackedStringArray ret;
	ERR_FAIL_INDEX_V(p_emitter, int(columns.size()), ret);
	ERR_FAIL_COND_V(p_stage != VFXBlock::STAGE_INIT && p_stage != VFXBlock::STAGE_UPDATE, ret);
	const GraphNode *node = columns[p_emitter].nodes[p_stage == VFXBlock::STAGE_INIT ? CONTEXT_INITIALIZE : CONTEXT_UPDATE];
	for (int i = 0; i < node->get_child_count(); i++) {
		MenuButton *button = Object::cast_to<MenuButton>(node->get_child(i));
		if (button) {
			PopupMenu *popup = button->get_popup();
			// As opening the menu does.
			_fill_add_block_menu(popup, p_stage);
			for (int j = 0; j < popup->get_item_count(); j++) {
				ret.push_back(popup->get_item_text(j));
			}
		}
	}
	return ret;
}

String VFXGraph::get_error_text(int p_emitter, int p_context) const {
	ERR_FAIL_INDEX_V(p_emitter, int(columns.size()), String());
	ERR_FAIL_INDEX_V(p_context, CONTEXT_MAX, String());
	const Label *label = columns[p_emitter].error_labels[p_context];
	return label ? label->get_text() : String();
}

String VFXGraph::get_block_error_text(int p_emitter, int p_stage, int p_index) const {
	for (const BlockButton &entry : block_buttons) {
		if (entry.column == p_emitter && int(entry.stage) == p_stage && entry.index == p_index) {
			return String("\n").join(entry.errors);
		}
	}
	return String();
}

bool VFXGraph::has_error_title(int p_emitter) const {
	ERR_FAIL_INDEX_V(p_emitter, int(columns.size()), false);
	const Label *label = columns[p_emitter].name_label;
	return label && label->has_theme_color_override(SceneStringName(font_color));
}

GraphNode *VFXGraph::get_operator_node(int p_emitter, int p_operator) const {
	ERR_FAIL_INDEX_V(p_emitter, int(columns.size()), nullptr);
	return graph_operators->get_operator_node(p_emitter, p_operator);
}

String VFXGraph::get_operator_error_text(int p_emitter, int p_operator) const {
	ERR_FAIL_INDEX_V(p_emitter, int(columns.size()), String());
	return graph_operators->get_operator_error_text(p_emitter, p_operator);
}

void VFXGraph::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE:
		case NOTIFICATION_THEME_CHANGED: {
			// Icons, colours and sizes come from the theme.
			queue_rebuild();
		} break;
		case NOTIFICATION_RESIZED: {
			if (initial_scroll_pending) {
				callable_mp(this, &VFXGraph::_apply_initial_scroll).call_deferred();
			}
		} break;
		case NOTIFICATION_DRAG_END:
		case NOTIFICATION_MOUSE_EXIT: {
			// The drop line goes when the drag ends or leaves the graph.
			_clear_drop_marker();
		} break;
		case NOTIFICATION_DRAW: {
			// The flow arrows, under the nodes and connections.
			const float graph_zoom = get_zoom();
			const Color color = get_theme_color(SNAME("font_disabled_color"), EditorStringName(Editor));
			const float width = Math::round(2.0 * EDSCALE * graph_zoom);
			const float head = 6.0 * EDSCALE * graph_zoom;
			for (const Column &column : columns) {
				for (int c = 0; c + 1 < CONTEXT_MAX; c++) {
					const GraphNode *from_node = column.nodes[c];
					const GraphNode *to_node = column.nodes[c + 1];
					if (!from_node || !to_node) {
						continue;
					}
					const Vector2 from = from_node->get_position() + Vector2(from_node->get_size().x * 0.5, from_node->get_size().y) * graph_zoom;
					const Vector2 to = to_node->get_position() + Vector2(to_node->get_size().x * 0.5, 0) * graph_zoom;
					const Vector2 direction = (to - from).normalized();
					if (direction == Vector2()) {
						continue;
					}
					const Vector2 normal = direction.orthogonal();
					draw_line(from, to - direction * head, color, width, true);
					const Vector<Vector2> arrow = { to, to - direction * head + normal * head * 0.6, to - direction * head - normal * head * 0.6 };
					draw_colored_polygon(arrow, color);
				}
			}
		} break;
	}
}

void VFXGraph::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_system", "system"), &VFXGraph::set_system);
	ClassDB::bind_method(D_METHOD("get_system"), &VFXGraph::get_system);
	ClassDB::bind_method(D_METHOD("add_emitter"), &VFXGraph::add_emitter);
	ClassDB::bind_method(D_METHOD("remove_emitter", "index"), &VFXGraph::remove_emitter);
	ClassDB::bind_method(D_METHOD("duplicate_emitter", "index"), &VFXGraph::duplicate_emitter);
	ClassDB::bind_method(D_METHOD("add_block", "emitter", "stage", "class_name"), &VFXGraph::add_block);
	ClassDB::bind_method(D_METHOD("remove_block", "emitter", "stage", "index"), &VFXGraph::remove_block);
	ClassDB::bind_method(D_METHOD("move_block", "emitter", "stage", "from", "to"), &VFXGraph::move_block);
	ClassDB::bind_method(D_METHOD("set_block_enabled", "emitter", "stage", "index", "enabled"), &VFXGraph::set_block_enabled);
	ClassDB::bind_method(D_METHOD("connect_event", "source", "target"), &VFXGraph::connect_event);
	ClassDB::bind_method(D_METHOD("disconnect_event", "source"), &VFXGraph::disconnect_event);
	ClassDB::bind_method(D_METHOD("set_output_type", "emitter", "class_name"), &VFXGraph::set_output_type);
	ClassDB::bind_method(D_METHOD("set_emitter_position", "index", "position"), &VFXGraph::set_emitter_position);
	ClassDB::bind_method(D_METHOD("get_emitter_position", "index"), &VFXGraph::get_emitter_position);
	ClassDB::bind_method(D_METHOD("select_block", "emitter", "stage", "index"), &VFXGraph::select_block);
	ClassDB::bind_method(D_METHOD("get_selected_block"), &VFXGraph::get_selected_block);
	ClassDB::bind_method(D_METHOD("select_context", "emitter", "context"), &VFXGraph::select_context);
	ClassDB::bind_method(D_METHOD("get_selected_emitter"), &VFXGraph::get_selected_emitter);
	ClassDB::bind_method(D_METHOD("get_context_node", "emitter", "context"), &VFXGraph::get_context_node);
	ClassDB::bind_method(D_METHOD("get_add_block_menu_items", "emitter", "stage"), &VFXGraph::get_add_block_menu_items);
	ClassDB::bind_method(D_METHOD("get_block_classes", "stage"), &VFXGraph::get_block_classes);
	ClassDB::bind_method(D_METHOD("get_error_text", "emitter", "context"), &VFXGraph::get_error_text);
	ClassDB::bind_method(D_METHOD("get_block_error_text", "emitter", "stage", "index"), &VFXGraph::get_block_error_text);
	ClassDB::bind_method(D_METHOD("get_block_drop_marker"), &VFXGraph::get_block_drop_marker);
	ClassDB::bind_method(D_METHOD("has_error_title", "emitter"), &VFXGraph::has_error_title);
	ClassDB::bind_method(D_METHOD("queue_rebuild"), &VFXGraph::queue_rebuild);
	ClassDB::bind_method(D_METHOD("select_operator", "emitter", "operator_id"), &VFXGraph::select_operator);
	ClassDB::bind_method(D_METHOD("get_operator_node", "emitter", "operator_id"), &VFXGraph::get_operator_node);
	ClassDB::bind_method(D_METHOD("get_operator_error_text", "emitter", "operator_id"), &VFXGraph::get_operator_error_text);
	ClassDB::bind_method(D_METHOD("set_block_expanded", "emitter", "stage", "index", "expanded"), &VFXGraph::set_block_expanded);
	ClassDB::bind_method(D_METHOD("is_block_expanded", "emitter", "stage", "index"), &VFXGraph::is_block_expanded);
	ClassDB::bind_method(D_METHOD("add_operator", "emitter", "class_name", "position"), &VFXGraph::add_operator);
	ClassDB::bind_method(D_METHOD("remove_operators", "emitter", "ids"), &VFXGraph::remove_operators);
	ClassDB::bind_method(D_METHOD("connect_operators", "emitter", "from", "from_port", "to", "to_port"), &VFXGraph::connect_operators);
	ClassDB::bind_method(D_METHOD("disconnect_operator_input", "emitter", "operator_id", "port"), &VFXGraph::disconnect_operator_input);
	ClassDB::bind_method(D_METHOD("link_block_property", "emitter", "stage", "block", "property", "from", "from_port"), &VFXGraph::link_block_property);
	ClassDB::bind_method(D_METHOD("unlink_block_property", "emitter", "stage", "block", "property"), &VFXGraph::unlink_block_property);
	ClassDB::bind_method(D_METHOD("set_operator_position", "emitter", "operator_id", "position"), &VFXGraph::set_operator_position);
	ClassDB::bind_method(D_METHOD("get_operator_position", "emitter", "operator_id"), &VFXGraph::get_operator_position);
	ClassDB::bind_method(D_METHOD("can_connect", "emitter", "from", "from_port", "to", "to_port"), &VFXGraph::can_connect);
	ClassDB::bind_method(D_METHOD("get_operator_classes"), &VFXGraph::get_operator_classes);
	ClassDB::bind_method(D_METHOD("get_add_operator_menu"), &VFXGraph::get_add_operator_menu);

	ADD_SIGNAL(MethodInfo("block_selected", PropertyInfo(Variant::OBJECT, "block", PROPERTY_HINT_RESOURCE_TYPE, "VFXBlock")));
	ADD_SIGNAL(MethodInfo("operator_selected", PropertyInfo(Variant::OBJECT, "operator", PROPERTY_HINT_RESOURCE_TYPE, "VFXOperator")));
	ADD_SIGNAL(MethodInfo("emitter_selected", PropertyInfo(Variant::INT, "index")));
	ADD_SIGNAL(MethodInfo("output_selected", PropertyInfo(Variant::INT, "index")));
	ADD_SIGNAL(MethodInfo("selection_changed"));
}

VFXGraph::VFXGraph() {
	set_v_size_flags(SIZE_EXPAND_FILL);
	set_h_size_flags(SIZE_EXPAND_FILL);
	// Columns are laid out by the graph; automatic arrangement would break them apart.
	set_show_arrange_button(false);
	// Dragging a link off a Spawn input disconnects it.
	set_right_disconnects(true);

	graph_operators = memnew(VFXGraphOperators);
	graph_operators->setup(this);
	// The conversions the compiler makes on a link. A type connects to itself without a rule.
	for (int from = VFXOperator::PORT_FLOAT; from <= VFXOperator::PORT_COLOR; from++) {
		for (int to = VFXOperator::PORT_FLOAT; to <= VFXOperator::PORT_COLOR; to++) {
			if (from != to && VFXOperator::can_convert(VFXOperator::PortType(from), VFXOperator::PortType(to))) {
				add_valid_connection_type(PORT_TYPE_VALUE + from, PORT_TYPE_VALUE + to);
			}
		}
	}

	connect(SNAME("connection_request"), callable_mp(this, &VFXGraph::_connection_request));
	connect(SNAME("disconnection_request"), callable_mp(this, &VFXGraph::_disconnection_request));
	connect(SNAME("connection_drag_started"), callable_mp(this, &VFXGraph::_connection_drag_started));
	connect(SNAME("connection_drag_ended"), callable_mp(this, &VFXGraph::_connection_drag_ended));
	connect(SNAME("node_selected"), callable_mp(this, &VFXGraph::_node_selected));
	connect(SNAME("node_deselected"), callable_mp(this, &VFXGraph::_node_deselected));
	connect(SNAME("end_node_move"), callable_mp(this, &VFXGraph::_end_node_move));
	connect(SNAME("delete_nodes_request"), callable_mp(this, &VFXGraph::_delete_nodes_request));
	connect(SNAME("popup_request"), callable_mp(this, &VFXGraph::_popup_request));
	connect(SNAME("connection_to_empty"), callable_mp(this, &VFXGraph::_connection_to_empty));
	connect(SNAME("connection_from_empty"), callable_mp(this, &VFXGraph::_connection_from_empty));
	// A block row dragged over the graph (not a row) shows no drop line.
	set_drag_forwarding(Callable(), callable_mp(this, &VFXGraph::_outside_rows_can_drop_data), Callable());
}

VFXGraph::~VFXGraph() {
	memdelete(graph_operators);
	graph_operators = nullptr;
}

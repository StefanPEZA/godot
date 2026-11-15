/**************************************************************************/
/*  vfx_graph.h                                                           */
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

#include "../vfx_system.h"

#include "core/object/undo_redo.h"
#include "core/templates/hash_set.h"
#include "scene/gui/graph_edit.h"

class Button;
class EditorUndoRedoManager;
class GraphNode;
class Label;
class PopupMenu;
class VFXGraphOperators;

// Starts an undo/redo action for an edit of `p_system` and pins every object added to it to
// that history, so new emitters and blocks (which have no path yet) never cause a history
// mismatch. MERGE_ENDS suits a value dragged with a slider (one action per drag).
EditorUndoRedoManager *vfx_begin_action(const String &p_name, Object *p_system, UndoRedo::MergeMode p_merge_mode = UndoRedo::MERGE_DISABLE);

// The effect graph: one column per emitter of four GraphNodes (Spawn, Initialize, Update,
// Output), joined top to bottom by flow arrows drawn by the graph itself (they are not
// GraphEdit connections, so they cannot be edited). Event links are GraphEdit connections from
// an emitter's Update node (output port) to another emitter's Spawn node (input port). A link
// grabbed at its Spawn port and dropped on another Spawn port moves in one undo action; dropped
// anywhere else, it is disconnected (one action). While a block row is dragged, a line on the row
// it hovers shows where the block will land.
//
// Each context node lists the errors of its emitter that belong to it (validation and compile
// errors, placed by what VFXSystem::get_emitter_error_entries() says they are about: blocks, the
// output, else the emitter on its Spawn node) in a red label at its bottom; the row of a block
// with errors turns red and lists them in its tooltip; and the emitter's name, the title of the
// column, turns red.
//
// The graph only reads the system: every edit is one EditorUndoRedoManager action, and the
// graph is rebuilt (deferred, once per frame) when the system emits `changed` and something it
// shows is different (an edit of a block property it does not show costs nothing). A rebuild keeps
// the scroll offset and zoom (GraphEdit state that is not touched) and the selection (stored by
// emitter and context, and by block). Column positions are saved on each emitter as the
// metadata `_vfx_graph_position` (in unscaled graph units), written through undo/redo when a
// node drag ends.
//
// Operators: each block row has an expand arrow that shows the block's inputs as sub-rows with
// input ports (the linked ones show while collapsed too); the operators of each emitter are nodes
// of their own, connected to the inputs they feed. The expanded blocks are view state, not undone.
// Right-clicking the canvas opens "Add Operator" (for the emitter whose column is nearest), as does
// a connection dragged from an operator or block input port and dropped on nothing (the new
// operator is connected to that port). Connections between operators and block inputs, the Delete
// key on operator nodes and operator node drags are edits like the others. VFXGraphOperators
// builds that part and makes those edits.
class VFXGraph : public GraphEdit {
	GDCLASS(VFXGraph, GraphEdit);

	friend class VFXGraphOperators;

public:
	enum Context {
		CONTEXT_SPAWN,
		CONTEXT_INITIALIZE,
		CONTEXT_UPDATE,
		CONTEXT_OUTPUT,
		CONTEXT_MAX,
	};

	static constexpr int PORT_TYPE_EVENT = 1;
	// The port type of an operator value is PORT_TYPE_VALUE + its VFXOperator::PortType.
	static constexpr int PORT_TYPE_VALUE = 2;
	// Horizontal distance between the default positions of two columns, in unscaled units.
	static constexpr float COLUMN_SPACING = 280.0;

private:
	struct Column {
		ObjectID emitter;
		Vector2 origin; // Position of the Spawn node, in unscaled graph units.
		GraphNode *nodes[CONTEXT_MAX] = {};
		Vector2 offsets[CONTEXT_MAX]; // Of each node from the scaled origin, set by the layout.
		Label *name_label = nullptr;
		Label *error_labels[CONTEXT_MAX] = {}; // Null where the node has no error.
		// Moved by a drag (or set_emitter_position()) and not committed yet.
		bool dragged = false;
	};

	// Where a dragged block row would land: a line on the top or bottom edge of the hovered row.
	struct DropMarker {
		ObjectID row;
		bool after = false;
		int column = -1;
		int stage = 0;
		int gap = -1; // The index in the list the block would move to, before removing it.
	};

	struct BlockType {
		StringName class_name;
		String name;
		uint32_t stages = 0;
	};

	struct SelectedNode {
		ObjectID emitter;
		Context context = CONTEXT_SPAWN;
	};

	struct BlockButton {
		ObjectID block;
		Button *button = nullptr;
		int column = -1;
		VFXBlock::Stage stage = VFXBlock::STAGE_INIT;
		int index = -1;
		PackedStringArray errors; // The errors about the block.
	};

	Ref<VFXSystem> system;
	LocalVector<Column> columns;
	ObjectID selected_block;
	// The emitter whose Spawn node the next rebuild selects (one just added or duplicated).
	ObjectID select_after_rebuild;
	// The name button of every block row, for the selection highlight.
	LocalVector<BlockButton> block_buttons;
	// Block types offered by "Add Block", sorted by name. Filled on first use.
	LocalVector<BlockType> block_types;

	bool rebuild_queued = false;
	// The queued rebuild happens even if what the graph shows looks the same (theme, metadata).
	bool rebuild_forced = false;
	// What the graph shows, as of the last rebuild (see _compute_signature()).
	String shown_signature;
	bool layout_queued = false;
	// A new system scrolls so its first column clears the zoom toolbar, once the graph has a size.
	bool initial_scroll_pending = false;
	// Set while the graph changes its own nodes (rebuild, layout, restoring the selection), so
	// the signals that causes are not taken as user input.
	bool updating = false;
	// The emitter whose link was grabbed at its Spawn port: disconnected when the drag ends,
	// unless it lands on a Spawn port (then one action moves the link).
	ObjectID pending_disconnect;
	bool connection_dragging = false;
	DropMarker drop_marker;
	// The operator nodes and the block input ports.
	VFXGraphOperators *graph_operators = nullptr;
	// The blocks whose input sub-rows are all shown, kept while the graph lives.
	HashSet<ObjectID> expanded_blocks;

	void _system_changed();
	void _operator_constant_changed(const Ref<VFXEmitter> &p_emitter, int p_operator, const StringName &p_port);
	void _queue_rebuild(bool p_forced);
	void _process_queued_rebuild();
	// Everything the nodes show, as text: two equal signatures give the same graph.
	String _compute_signature();
	void _rebuild();
	void _build_column(int p_index);
	GraphNode *_add_context_node(int p_column, Context p_context, const String &p_title);
	void _add_block_rows(GraphNode *p_node, int p_column, VFXBlock::Stage p_stage);
	// Filled when the menu first opens, not on every rebuild.
	void _fill_add_block_menu(PopupMenu *p_popup, int p_stage);
	void _add_errors(int p_column, const LocalVector<VFXCompileError> &p_errors);
	void _apply_initial_scroll();
	void _queue_layout();
	void _layout();
	void _layout_column(int p_column);
	void _update_block_highlight();

	// Where `p_name` is in the graph; false if it is not one of the context nodes.
	bool _find_node(const StringName &p_name, int &r_column, Context &r_context) const;
	Ref<VFXEmitter> _get_emitter(int p_index) const;
	// The stored column position of the emitter, or its default one.
	Vector2 _get_saved_position(int p_index) const;
	// A position right of `p_from` that no column is near.
	Vector2 _find_free_position(const Vector2 &p_from) const;
	String _make_unique_emitter_name(const String &p_base) const;
	const LocalVector<BlockType> &_get_block_types();
	// Writes the column positions that differ from the saved ones, as one action.
	void _commit_positions();
	// Undo sets the event target of every emitter there is now back to what it is now.
	void _add_undo_event_targets(EditorUndoRedoManager *p_undo_redo);

	void _node_moved(int p_column, int p_context);
	void _end_node_move();
	void _node_selected(Node *p_node);
	void _node_deselected(Node *p_node);
	void _connection_request(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port);
	void _disconnection_request(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port);
	void _connection_drag_started(const StringName &p_from, int p_from_port, bool p_is_output);
	void _connection_drag_ended();
	// The pending event link and the pending operator link, if any.
	void _flush_pending_disconnect();
	void _flush_pending_disconnect_if_idle();
	void _delete_nodes_request(const TypedArray<StringName> &p_nodes);
	void _popup_request(const Vector2 &p_position);
	void _connection_to_empty(const StringName &p_from, int p_from_port, const Vector2 &p_release_position);
	void _connection_from_empty(const StringName &p_to, int p_to_port, const Vector2 &p_release_position);
	// connect_event() under the given action name; false if nothing changed (no action).
	bool _connect_event(int p_source, int p_target, const String &p_action);

	void _block_pressed(int p_column, int p_stage, int p_index);
	void _block_expand_pressed(int p_column, int p_stage, int p_index);
	void _block_toggled(bool p_pressed, int p_column, int p_stage, int p_index);
	void _block_remove_pressed(int p_column, int p_stage, int p_index);
	void _add_block_id_pressed(int p_id, int p_column, int p_stage);
	void _output_type_selected(int p_index, ObjectID p_emitter);
	Variant _block_get_drag_data(const Point2 &p_pos, int p_column, int p_stage, int p_index, Control *p_row);
	bool _accepts_block_drop(const Variant &p_data, int p_column, int p_stage) const;
	bool _block_can_drop_data(const Point2 &p_pos, const Variant &p_data, int p_column, int p_stage, int p_index, Control *p_row);
	void _block_drop_data(const Point2 &p_pos, const Variant &p_data, int p_column, int p_stage, int p_index, Control *p_row);
	// Over the graph or a node but not a row: clears the drop line, takes nothing.
	bool _outside_rows_can_drop_data(const Point2 &p_pos, const Variant &p_data);
	void _clear_drop_marker();
	void _draw_drop_marker(Control *p_row);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	static const char *get_output_class(int p_type);
	static String get_output_type_name(int p_type);
	static constexpr int OUTPUT_TYPE_COUNT = 3;
	// A number as the nodes show it (three decimals at most).
	static String format_number(double p_value);
	// The emitter's name, or "Emitter <n>" for an unnamed one.
	static String get_emitter_display_name(const Ref<VFXEmitter> &p_emitter, int p_index);
	// What duplicate_emitter() adds: a copy of the emitter with its own blocks, output and operators
	// (under the same ids). The saved positions of the operators are moved by `p_offset`, the move
	// of the copy's column, so they keep their place next to it.
	static Ref<VFXEmitter> copy_emitter(const Ref<VFXEmitter> &p_source, const Vector2 &p_offset);

	void set_system(const Ref<VFXSystem> &p_system);
	Ref<VFXSystem> get_system() const;

	virtual bool is_node_hover_valid(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port) override;

	// Edit operations, each one undo/redo action; the controls of the graph and the toolbar of
	// the dock call these. Also bound for scripted checks.
	// Appends an emitter with a billboard output, right of the other columns. Returns its index.
	int add_emitter();
	void remove_emitter(int p_index);
	// Appends a deep copy (blocks and output are copied, not shared) without its event link,
	// right of the original. Returns its index.
	int duplicate_emitter(int p_index);
	// Returns false if the class is not a block type that supports the stage.
	bool add_block(int p_emitter, int p_stage, const StringName &p_class);
	void remove_block(int p_emitter, int p_stage, int p_index);
	void move_block(int p_emitter, int p_stage, int p_from, int p_to);
	void set_block_enabled(int p_emitter, int p_stage, int p_index, bool p_enabled);
	// Links the source's events to the target and switches the target to SPAWN_EVENT. A target
	// has one source: another emitter that targeted it loses its link.
	void connect_event(int p_source, int p_target);
	void disconnect_event(int p_source);
	void set_output_type(int p_emitter, const StringName &p_class);
	// Moves the column of the emitter (unscaled graph units), as dragging one of its nodes does.
	void set_emitter_position(int p_index, const Vector2 &p_position);
	Vector2 get_emitter_position(int p_index) const;

	// Operators. Positions are in unscaled graph units; `p_emitter` is the emitter's index.
	// Adds an operator of the class at the position. Returns its id, or -1 if the class is not
	// an instantiable VFXOperator. Its node is selected once the graph has rebuilt.
	int add_operator(int p_emitter, const StringName &p_class, const Vector2 &p_position);
	// Removes the operators and every link to them (of operators and blocks); undo puts the
	// operators back under their ids, with every link.
	void remove_operators(int p_emitter, const PackedInt32Array &p_ids);
	// Links the input of `p_to` to the output of `p_from`, replacing its link. Refused (with an
	// error) where can_connect() is false.
	void connect_operators(int p_emitter, int p_from, const StringName &p_from_port, int p_to, const StringName &p_to_port);
	void disconnect_operator_input(int p_emitter, int p_operator, const StringName &p_port);
	// Links a block property (a number, vector or colour) to an operator output, and unbinds it.
	void link_block_property(int p_emitter, int p_stage, int p_block, const StringName &p_property, int p_from, const StringName &p_from_port);
	void unlink_block_property(int p_emitter, int p_stage, int p_block, const StringName &p_property);
	// Moves the operator's node, as a drag of it does.
	void set_operator_position(int p_emitter, int p_operator, const Vector2 &p_position);
	// Where its node stands (its default place if it has no saved one), else its saved place.
	Vector2 get_operator_position(int p_emitter, int p_operator) const;
	// False if either operator is not the emitter's, if the types do not convert, or if `p_from`
	// reads `p_to` (the link would close a cycle).
	bool can_connect(int p_emitter, int p_from, const StringName &p_from_port, int p_to, const StringName &p_to_port) const;
	// The operator classes the "Add Operator" menu offers, sorted by the name a new one shows.
	PackedStringArray get_operator_classes() const;

	// Selection. Selecting a block or a node emits the matching signal; the dock inspects it.
	void select_block(int p_emitter, int p_stage, int p_index);
	Ref<VFXBlock> get_selected_block() const;
	void select_context(int p_emitter, int p_context);
	// As a click on the operator's node does (emits `operator_selected`).
	void select_operator(int p_emitter, int p_operator);
	// The emitter of the selected block, else of the first selected node (a context node, else an
	// operator node), else -1.
	int get_selected_emitter() const;

	// View state, not an undoable edit: an expanded block shows a sub-row with an input port for
	// every linkable property the Inspector shows; a collapsed one, for its linked ones only.
	// Rebuilds the graph (deferred).
	void set_block_expanded(int p_emitter, int p_stage, int p_index, bool p_expanded);
	bool is_block_expanded(int p_emitter, int p_stage, int p_index) const;

	// Introspection for scripted checks.
	GraphNode *get_context_node(int p_emitter, int p_context) const;
	// The item texts of the "Add Block" menu of the Initialize or Update node.
	PackedStringArray get_add_block_menu_items(int p_emitter, int p_stage);
	// The block class names that support the stage, sorted by block name.
	PackedStringArray get_block_classes(int p_stage);
	// The text of the error label at the bottom of a context node, or "" if it has none.
	String get_error_text(int p_emitter, int p_context) const;
	// The errors shown on a block's row, or "" if it has none.
	String get_block_error_text(int p_emitter, int p_stage, int p_index) const;
	// While a block row is dragged over a place it would move to: {emitter, stage, gap} (the
	// index the line is drawn before); else empty.
	Dictionary get_block_drop_marker() const;
	// Whether the column title (the emitter's name) shows that the emitter has errors.
	bool has_error_title(int p_emitter) const;
	// The node of the emitter's operator, or null if it has none (yet: the graph rebuilds deferred).
	GraphNode *get_operator_node(int p_emitter, int p_operator) const;
	// The errors shown on the operator's node, or "" if it has none.
	String get_operator_error_text(int p_emitter, int p_operator) const;
	// The "Add Operator" menu (its items filled): a submenu per group, whose item ids add.
	PopupMenu *get_add_operator_menu();
	// Rebuilds the graph, deferred, even if nothing it shows seems to have changed.
	void queue_rebuild();

	VFXGraph();
	~VFXGraph();
};

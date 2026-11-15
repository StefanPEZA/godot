/**************************************************************************/
/*  vfx_graph_operators.h                                                 */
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

#include "../vfx_emitter.h"

#include "core/object/object.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/typed_array.h"

class EditorUndoRedoManager;
class GraphNode;
class Label;
class PopupMenu;
class VFXGraph;
class VFXOperatorMenu;

// The operator part of the VFXGraph: the input ports under the block rows of the Initialize and
// Update nodes, one GraphNode per operator, the connections of their links and the operator
// errors. Owned by the graph, which calls it while it rebuilds; it only reads the system.
//
// A block's input sub-rows are the linkable properties (numbers, vectors and colours that are not
// choices) that the Inspector shows, while the block is expanded, and the linked ones always, so
// a link has a visible end. An operator node is named "o<column>_<id>" and stands at the
// operator's `_vfx_graph_position` metadata (unscaled graph units), else under its column's
// Output node, left-aligned with the column, stacked by id (within the column's own x-range, so
// never over a neighbouring column). Its rows pair input i (left) with output i (right); an input
// shows "a = <constant>", "a" while linked, or "a (required)". The constants follow edits in
// place (update_constant_labels()), without a rebuild.
//
// It also makes the operator edits, each one undo/redo action (the graph's bound methods and its
// GraphEdit signals call these): add (from the "Add Operator" menu too, connected to the port it
// was dragged from), remove (with every link to the removed operators), connect, disconnect,
// link and unlink a block input (linking removes the property's binding), and move. A link
// dragged off its input waits for the end of the drag, so moving it to another input is one
// action. Connections are refused across emitters, on a type the compiler cannot convert, and
// where they would close a cycle.
class VFXGraphOperators : public Object {
	GDCLASS(VFXGraphOperators, Object);

public:
	// A property of a block that gets an input sub-row.
	struct BlockInputRow {
		StringName property;
		VFXOperator::PortType type = VFXOperator::PORT_FLOAT;
		bool linked = false;
	};

	// An operator node moved by a drag, to be saved by the graph's move action.
	struct PositionChange {
		Ref<VFXOperator> op;
		Vector2 position; // Unscaled graph units.
		Variant old_position; // The metadata before, or null.
	};

private:
	// An input that can be linked, as the data knows it (it outlives a rebuild): an operator's
	// input port, or a block's property.
	struct InputRef {
		ObjectID emitter;
		ObjectID block; // Null for an operator input.
		int op = -1;
		StringName port; // The input port, or the block's property.

		bool operator==(const InputRef &p_other) const {
			return emitter == p_other.emitter && block == p_other.block && op == p_other.op && port == p_other.port;
		}
	};

	// What the "Add Operator" menu was opened for.
	struct MenuRequest {
		ObjectID emitter;
		Vector2 position; // Of the new node, in unscaled graph units.
		// Dragged from an operator output: the new operator's first input that can take it is linked.
		bool from_output = false;
		int output_op = -1;
		StringName output_port;
		// Dragged from an input: it is linked to the new operator's first output that can feed it.
		bool to_input = false;
		InputRef input;
	};

	struct InputLabel {
		StringName port;
		Label *label = nullptr;
	};

	struct OperatorNode {
		ObjectID emitter;
		int column = -1;
		int id = -1;
		GraphNode *node = nullptr;
		// At its saved position; else laid out by layout().
		bool saved_position = false;
		// Moved by a drag and not committed yet.
		bool dragged = false;
		LocalVector<InputLabel> inputs; // Every input, in port order.
		PackedStringArray errors;
		Label *error_label = nullptr;
	};

	// A sub-row with an input port, under a block row.
	struct BlockInput {
		int column = -1;
		VFXBlock::Stage stage = VFXBlock::STAGE_INIT;
		int block = -1;
		StringName property;
		VFXOperator::PortType type = VFXOperator::PORT_FLOAT;
		GraphNode *node = nullptr;
		int port = -1; // The left port index in the node.
	};

	struct SelectedOperator {
		ObjectID emitter;
		int id = -1;
	};

	// The operators to remove from one emitter.
	struct Removal {
		int column = -1;
		LocalVector<int> ids;
	};

	VFXGraph *graph = nullptr;
	LocalVector<OperatorNode> nodes; // By column, then by id.
	LocalVector<BlockInput> block_inputs;
	// The operator nodes selected when clear() ran, selected again by build_nodes().
	LocalVector<SelectedOperator> selection;
	// An operator just added: selected (and so inspected) once its node is built.
	SelectedOperator select_after_rebuild;

	// The "Add Operator" menu (its popup is a child of the graph), filled when it first opens.
	VFXOperatorMenu *add_menu = nullptr;
	MenuRequest menu_request;

	// The input whose link was grabbed at its port: unlinked when the drag ends, unless it lands
	// on another input (then one action moves the link).
	bool pending_disconnect = false;
	InputRef pending_input;

	const OperatorNode *_find_entry(int p_column, int p_operator) const;
	void _build_node(int p_column, int p_operator);
	void _add_errors(int p_column);
	void _add_connections();
	void _node_moved(int p_column, int p_operator);
	static String _get_input_text(const Ref<VFXOperator> &p_operator, const VFXOperator::Port &p_port);

	// Resolving.
	// The index of the emitter in the system, or -1.
	int _find_column(ObjectID p_emitter) const;
	// The output port `p_port` of an operator node.
	bool _get_output(const StringName &p_node, int p_port, int &r_column, int &r_operator, VFXOperator::Port &r_output) const;
	// The input of the left port `p_port` of an operator node or a block sub-row.
	bool _get_input(const StringName &p_node, int p_port, int &r_column, InputRef &r_input) const;
	// The operator or the block that owns the input; false if it is gone.
	bool _get_input_owner(const InputRef &p_input, Ref<VFXOperator> &r_operator, Ref<VFXBlock> &r_block) const;
	// False if the input is gone or cannot be linked.
	bool _get_input_type(const InputRef &p_input, VFXOperator::PortType &r_type) const;
	bool _get_input_link(const InputRef &p_input, int &r_operator, StringName &r_output) const;
	// Whether `p_from` reads the output of `p_on` (or is it), through the links of its inputs.
	static bool _depends_on(const Ref<VFXEmitter> &p_emitter, int p_from, int p_on);
	bool _can_link(int p_column, int p_from, const StringName &p_from_port, const InputRef &p_input) const;
	Vector2 _to_graph_position(const Vector2 &p_local) const;

	// Edits.
	// Adds the do and undo operations of linking the input (and, on a block, unbinding it).
	void _add_link(EditorUndoRedoManager *p_undo_redo, const InputRef &p_input, int p_from, const StringName &p_from_port);
	void _add_unlink(EditorUndoRedoManager *p_undo_redo, const InputRef &p_input);
	// One action each; nothing if the input is already so.
	void _link(const InputRef &p_input, int p_from, const StringName &p_from_port, const String &p_action);
	void _unlink(const InputRef &p_input, const String &p_action);
	// `p_link_to`: linked to the output `p_output` of the new operator, in the same action.
	int _add_operator(int p_column, const Ref<VFXOperator> &p_operator, const InputRef *p_link_to, const StringName &p_output);
	void _remove_operators(const LocalVector<Removal> &p_removals);

	// The "Add Operator" menu.
	void _popup_menu(const Vector2 &p_local_position);
	void _operator_chosen(const StringName &p_class, int p_operation);

public:
	static Color get_port_color(VFXOperator::PortType p_type);
	// The constant as the graph shows it: "1.5", "(1, 0, 2)".
	static String format_constant(const Vector4 &p_value, VFXOperator::PortType p_type);
	// The port type a linked property reads; false if the property cannot be linked.
	static bool get_linked_port_type(const PropertyInfo &p_property, VFXOperator::PortType &r_type);
	// The sub-rows of the block, in property order: every linkable property the Inspector shows
	// if `p_expanded`, else only the linked ones.
	static void get_block_input_rows(const VFXBlock *p_block, bool p_expanded, LocalVector<BlockInputRow> &r_rows);

	// Adds the "Add Operator" menu to the graph.
	void setup(VFXGraph *p_graph);
	// After a block row of a context node: one sub-row per input (see get_block_input_rows()),
	// with a left port of type VFXGraph::PORT_TYPE_VALUE + its PortType.
	void add_block_input_rows(GraphNode *p_node, int p_column, VFXBlock::Stage p_stage, int p_block_index, bool p_expanded);
	// The operator nodes and every connection of a link (operator to operator, operator to block
	// input); after the columns.
	void build_nodes();
	// Before a rebuild: the nodes are hidden, renamed and freed at the end of the frame, as the
	// context nodes are. Remembers the selected ones.
	void clear();
	// Places the nodes without a saved position, from the layout of their column.
	void layout();
	// Everything the operator part shows except the constants: ids, classes, names, port layouts,
	// links, positions, and the block sub-rows.
	void append_signature(String &r_signature) const;

	bool find_operator_node(const StringName &p_node, int &r_column, int &r_operator) const;
	GraphNode *get_operator_node(int p_column, int p_operator) const;
	String get_operator_error_text(int p_column, int p_operator) const;
	// The column of the first selected operator node, or -1.
	int get_selected_column() const;
	// `p_top_left` moved up and left to include every operator node (unscaled graph units).
	Vector2 get_top_left(const Vector2 &p_top_left) const;
	// Rewrites the constant labels of the operator's node, in place.
	void update_constant_labels(const Ref<VFXEmitter> &p_emitter, int p_operator);

	// The port type a property of the block reads when it is linked; false if it cannot be.
	static bool get_property_port_type(const VFXBlock *p_block, const StringName &p_property, VFXOperator::PortType &r_type);
	// A new operator of the class (with the operation set, if not -1), or null if the class is not
	// an instantiable VFXOperator.
	static Ref<VFXOperator> instantiate_operator(const StringName &p_class, int p_operation = -1);
	// Every registered, instantiable VFXOperator class, sorted by the name a new one shows.
	static PackedStringArray get_operator_classes();

	// The edits behind VFXGraph's methods of the same names (`p_column`: the emitter's index).
	int add_operator(int p_column, const StringName &p_class, const Vector2 &p_position);
	void remove_operators(int p_column, const PackedInt32Array &p_ids);
	void connect_operators(int p_column, int p_from, const StringName &p_from_port, int p_to, const StringName &p_to_port);
	void disconnect_operator_input(int p_column, int p_operator, const StringName &p_port);
	void link_block_property(int p_column, int p_stage, int p_block, const StringName &p_property, int p_from, const StringName &p_from_port);
	void unlink_block_property(int p_column, int p_stage, int p_block, const StringName &p_property);
	void set_operator_position(int p_column, int p_operator, const Vector2 &p_position);
	Vector2 get_operator_position(int p_column, int p_operator) const;
	bool can_connect(int p_column, int p_from, const StringName &p_from_port, int p_to, const StringName &p_to_port) const;

	// The GraphEdit signals, from the graph.
	// Whether the output end is an operator node, or the input end an operator or a block input.
	bool is_operator_connection(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port) const;
	bool is_hover_valid(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port) const;
	void connection_request(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port);
	// The link into the input is grabbed at its port: true if there is one, which waits.
	bool begin_pending_disconnect(const StringName &p_to, int p_to_port);
	// Unlinks the waiting input, if any (one action).
	void flush_pending_disconnect();
	// Removes the operators among the nodes, in one action.
	void delete_nodes(const TypedArray<StringName> &p_nodes);
	// Opens the "Add Operator" menu for the emitter whose column is nearest the point.
	void popup_add_menu(const Vector2 &p_local_position);
	// The same, for a connection dragged from an operator output or an input and dropped on
	// nothing: the new operator joins the port's emitter and is connected to it.
	void popup_add_menu_from_output(const StringName &p_node, int p_port, const Vector2 &p_local_position);
	void popup_add_menu_to_input(const StringName &p_node, int p_port, const Vector2 &p_local_position);
	PopupMenu *get_add_menu();
	// The operator nodes moved since the last call. `r_dragged` gets every operator whose node was
	// dragged, even one dropped where it started (it has no change, and must not follow its column).
	void take_moved_nodes(LocalVector<PositionChange> &r_changes, HashSet<ObjectID> &r_dragged);
	// The output that feeds an input of the given type: the first of that exact type, else the
	// first that converts to it, else nullptr.
	static const VFXOperator::Port *find_feeding_output(const LocalVector<VFXOperator::Port> &p_outputs, VFXOperator::PortType p_input_type);
	// A column moved by `p_delta` (unscaled units): the placed operators of its emitter move
	// by the same delta, except the ones in `p_already_moved` (dragged by themselves in the same
	// drag). Nothing is saved here.
	static void get_column_follow_moves(const Ref<VFXEmitter> &p_emitter, const Vector2 &p_delta, const HashSet<ObjectID> &p_already_moved, LocalVector<PositionChange> &r_moves);
	// While a column is dragged: the nodes of its placed operators move with it (those not
	// dragged themselves), so the drop does not make them jump.
	void follow_column(int p_column, const Vector2 &p_delta);
	// The operator to select after a rebuild, if its node exists.
	bool take_select_after_rebuild(int &r_column, int &r_operator);

	~VFXGraphOperators();
};

# VFX Graph Operators (Phase 2) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Let any numeric, vector or colour block property of a `VFXEmitter` be driven by a graph of operator nodes, compiled into the emitter's particle shader, with operator constants as live uniforms.

**Architecture:** Each emitter owns operator resources by stable id; blocks and operators store links to their sources. `VFXCodeBuilder::value()` expands a linked property's operators into locals in front of the block's code and checks the graph as it walks it. Unlinked operator constants are uniforms `o<id>_<port>`: editing one emits `operator_constant_changed` (never `changed`), and `VFXInstance3D` writes the value into its materials without a recompile.

**Tech Stack:** C++17 (Godot module), SCons, doctest, Godot shading language (particles), `GraphEdit`, `EditorUndoRedoManager`.

**Spec:** `docs/superpowers/specs/2026-11-15-vfx-graph-operators-design.md` (phase 1: `docs/superpowers/specs/2026-11-15-vfx-graph-design.md`, `docs/superpowers/plans/2026-11-15-vfx-graph.md`)

## Global Constraints

- Branch: work on `vfx-operators`, created from the tip of `polygames`; one commit per task, subject prefix `VFX: `. Never push, rebase or amend `polygames` commits.
- No file outside `modules/vfx/` is modified (the `docs/` tree excepted). If a task seems to need a core, renderer or editor change, stop and report.
- An emitter without operators compiles to **byte-identical** source to phase 1 (pinned by Task 1's golden test). Phase 1 `.tres` files load and behave the same; bindings keep working.
- The compiler is a pure function of the emitter and the system's parameter list; same input, same source (no pointers, no hash-map iteration order, no timestamps).
- A failed validation or compile never replaces the last good shader; each error names its source (`SOURCE_OPERATORS` with operator ids, or the block).
- An operator constant edit emits `constant_changed` / `operator_constant_changed` and **never** `changed`; structural edits keep the deferred, coalesced recompile.
- Every editor edit is one `EditorUndoRedoManager` action made through `vfx_begin_action()`; operators live in the existing `VFXGraph` dock.
- Qualities, in order when they conflict: correctness, smoothness, simplicity, efficiency.
- Every source file starts with the standard Godot copyright header; headers use `#pragma once`. Every registered class has `doc_classes/<Class>.xml` (generate with `bin\godot.windows.editor.x86_64.console.exe --doctool .` from the repo root, keep only the new files under `modules/vfx/doc_classes/`, revert anything else it touched, then fill the descriptions) and is listed in `config.py`.
- Build: `scons platform=windows target=editor tests=yes` from the repo root, incremental, never clean, one build at a time. Tests: `bin\godot.windows.editor.x86_64.console.exe --test --test-case="*[VFX]*"`. New test cases are named `"[VFX] Operators: ..."` or `"[SceneTree][VFX] Operators: ..."` so `--test-case="*Operators:*"` runs them alone.
- New tests go in `modules/vfx/tests/test_vfx_operators.h`, which `#include "test_vfx.h"` and opens `namespace TestVFXOperators { using namespace TestVFX; ... }` to reuse `make_emitter`, `make_block`, `TestBlock`, `TestOutput`, `is_valid_shader`, `has_error_containing`, `add_instance`, `process_material`, `VFX_REQUIRE`.
- Operator display names used in messages: exactly the `get_operator_name()` values listed in each task.
- Editor checks (Tasks 8–10) use the **local godot-ai checkout** `D:\github\godot-ai`, never an AssetLib or GitHub release. The MCP server already runs from its `.venv` (the `godot-ai` entry in `~/.claude.json`). The scratch project, outside the repository (e.g. `%TEMP%\vfx_ops_scratch`), gets the add-on as a junction: `New-Item -ItemType Junction -Path <project>\addons\godot_ai -Target D:\github\godot-ai\plugin\addons\godot_ai`, with the plugin enabled in `project.godot`.
- The editor is launched on the **second display** (DISPLAY2, at x = -1920; the primary is DISPLAY1): `bin\godot.windows.editor.x86_64.console.exe --editor --path <project> --screen <index of DISPLAY2>`. Confirm the window's position is at x < 0 (e.g. `DisplayServer.window_get_position()` through godot-ai), and fix the index if it is not.

## Review Focus

1. **Constant edited while a structural edit is pending or failing.** After the next good compile, every instance's material shows the latest constant, not the one from the last compile. Pinned in Task 4.
2. **Operator removed and put back (undo).** `remove_operator(id)` then `add_operator(op, id)` gives byte-identical source and the same uniform names. Pinned in Task 2 (data) and Task 3 (source).
3. **Operator retyped under a live link** (Float → Vector3 → Float). The mismatch is reported on the consumer, the last good shader stays, the constants come back unchanged and the compile recovers. Pinned in Task 3.
4. **The same Random operator read twice** (two properties, or Initialize and Update). Each read gives the same expression with the same salt; two different Random operators give different salts. Pinned in Task 5.
5. **A parameter used by a Parameter operator is renamed, retyped or removed.** A rename keeps the source valid with the new uniform name. A retype or a removal reports the error on the operator and keeps the last good shader. Pinned in Task 5.

## File Structure

```
modules/vfx/
  vfx_operator.h/.cpp              (new) VFXOperator base: ports, constants, links, signals
  vfx_operators_input.h/.cpp       (new) Constant, Parameter, Attribute, Collision, Time, Random
  vfx_operators_math.h/.cpp        (new) Binary, Unary, Mix, Clamp, Smoothstep, Remap, Vector, Compose, Split
  vfx_operators_sampling.h/.cpp    (new) SampleCurve, SampleGradient, Noise
  vfx_block.h/.cpp                 + links
  vfx_block_utils.h/.cpp           + NOISE_FUNCTIONS, noise_vector(); hide_unless_bound() honours links
  vfx_blocks_update.cpp            Turbulence uses the shared noise
  vfx_emitter.h/.cpp               + operators by id, next_operator_id, signal forwarding
  vfx_compiler.h/.cpp              + operator expansion in value(), VFXUsedConstant, SOURCE_OPERATORS
  vfx_system.h/.cpp                + constant snapshot, operator_constant_changed, renames, validation skip
  vfx_instance_3d.h/.cpp           + constant uniforms
  editor/vfx_graph_operators.h/.cpp (new) VFXGraphOperators: operator nodes, block input ports, their actions
  editor/vfx_graph.h/.cpp          delegates to VFXGraphOperators; expand arrows; new bound methods
  editor/vfx_binding_inspector.*   linked state, Unlink
  editor/vfx_editor_plugin.*       inspects a selected operator
  register_types.cpp, config.py, doc_classes/VFXOperator*.xml
  tests/test_vfx_operators.h       (new)
```

(The spec's single `vfx_operators.*` is split in three files by category; nothing else differs.)

---

### Task 1: Golden phase 1 source, `VFXOperator` base and block links

**Files:**
- Create: `vfx_operator.h`, `vfx_operator.cpp`, `tests/test_vfx_operators.h`, `doc_classes/VFXOperator.xml`
- Modify: `vfx_block.h/.cpp`, `vfx_block_utils.cpp` (`hide_unless_bound`), `register_types.cpp` (`GDREGISTER_ABSTRACT_CLASS(VFXOperator)`), `config.py`, `doc_classes/VFXBlock.xml`

**Interfaces — Produces:**

```cpp
class VFXOperator : public Resource {            // signal constant_changed(port: StringName)
public:
	enum PortType { PORT_FLOAT, PORT_VECTOR2, PORT_VECTOR3, PORT_VECTOR4, PORT_COLOR };  // bound; enum hint "Float,Vector2,Vector3,Vector4,Color"
	struct Port {
		StringName name;
		PortType type = PORT_FLOAT;
		bool required = false;   // no constant: must be linked
		bool linkable = true;    // false only for VFXOperatorConstant's value
		Vector4 default_value;
	};
	virtual String get_operator_name() const = 0;
	virtual void get_input_ports(LocalVector<Port> &r_ports) const = 0;
	virtual void get_output_ports(LocalVector<Port> &r_ports) const = 0;
	virtual uint32_t get_supported_stages() const;   // VFXBlock::STAGE_INIT | STAGE_UPDATE
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const = 0;
	// Renames a parameter the operator reads; returns whether it changed (and so emitted `changed`).
	virtual bool rename_parameter(const StringName &p_from, const StringName &p_to);   // base: false
	bool find_input_port(const StringName &p_name, Port &r_port) const;
	bool find_output_port(const StringName &p_name, Port &r_port) const;
	static String get_port_type_name(PortType p_type);  // "Float", "Vector2", "Vector3", "Vector4", "Color"
	static String get_glsl_type(PortType p_type);       // "float", "vec2", "vec3", "vec4", "vec4"
	static Variant constant_to_variant(const Vector4 &p_value, PortType p_type);  // double / Vector2 / Vector3 / Vector4 / Color(x,y,z,w)

	void set_input_constant(const StringName &p_port, const Vector4 &p_value); // emits constant_changed(port) only, and only on a change
	Vector4 get_input_constant(const StringName &p_port) const;               // stored, else the port's default, else zero
	void set_constants(const Dictionary &p_constants); Dictionary get_constants() const;  // storage "constants": port -> Vector4, insertion order
	void set_input_link(const StringName &p_port, int p_operator, const StringName &p_output);  // emits changed
	void clear_input_link(const StringName &p_port);                                            // emits changed if linked
	bool get_input_link(const StringName &p_port, int &r_operator, StringName &r_output) const;
	void set_links(const Dictionary &p_links); Dictionary get_links() const;  // storage "links": port -> [int id, StringName output]
};
// VFXBlock additions (storage property "links", same format and insertion order as `bindings`):
void link_property(const StringName &p_property, int p_operator, const StringName &p_output);
void unlink_property(const StringName &p_property);
bool get_link(const StringName &p_property, int &r_operator, StringName &r_output) const;
bool is_linked(const StringName &p_property) const;
Dictionary get_links() const; void set_links(const Dictionary &p_links);
```

Inspector exposure of constants: `_get_property_list` lists `inputs/<port>` (usage EDITOR only, typed by the port; Color for `PORT_COLOR`) for every input port that is not `required` and not linked. `_set` / `_get` map them onto `set_input_constant` / `get_input_constant`. Link edits and edits that change the port layout call `notify_property_list_changed()`. Bound methods: everything listed above except the `Port` helpers and `get_input_link` / `get_link` (bind `get_links` / `get_constants` instead), plus `get_operator_name`.

- [ ] **Step 1: Branch.** `git switch -c vfx-operators` from `polygames`; check `git status` is clean apart from untracked files that are not yours.
- [ ] **Step 2: Write the golden test first, against the unchanged compiler.** `TEST_CASE("[SceneTree][VFX] Operators: phase 1 source is unchanged")` builds a system with two emitters: emitter 0 is Rate with every built-in Initialize block, every built-in Update block (gradients and curves set with `make_gradient()` / `make_curve()`, Collide in Bounce), one Set Attribute on `heat` (Vector3), a Custom Code block, a FLOAT parameter `speed` bound to Velocity `speed_max`, and an on-death event to emitter 1 (Event spawn, one Force block). It saves the system to `OS::get_user_data_dir().path_join("vfx_golden.tres")`, loads it back, compiles both emitters and checks `code.sha256_text()` against two recorded hashes. On a mismatch it prints the code with `MESSAGE`. Record the hashes by running the test once with placeholder strings and copying the printed ones. It also checks that the saved text contains neither `links =` nor `operators =`.
- [ ] **Step 3: Run it.** `--test-case="*Operators: phase 1*"` → PASS against phase 1 code. Commit this test alone (`VFX: Pin the phase 1 generated source`) so later diffs show it unchanged.
- [ ] **Step 4: Write the failing data tests** in `test_vfx_operators.h`. Define a `TestOperator : public VFXOperator` (public `LocalVector<Port> inputs, outputs`, `uint32_t stages`, `StringName parameter`; its name is `"Test Operator"`; each output generates `<glsl type>(<first input's .x, or the input itself if Float, or 0.0>)`; `rename_parameter` renames `parameter`) and `make_test_operator()` (one input `a` Float default `(0.5,0,0,0)`, one output `result` Float).
  - `"[VFX] Operators: constants keep four components and emit only constant_changed"`: `set_input_constant("a", Vector4(1,2,3,4))`; a `SignalWatcher` sees one `constant_changed` with `["a"]` and no `changed`; setting the same value again emits nothing; `get_input_constant("b")` on a port that does not exist returns zero; an unset `a` returns `(0.5,0,0,0)`; retyping the port (change `inputs[0].type` to Vector3) and back keeps `(1,2,3,4)`; `set("inputs/a", 7.0)` stores `(7,2,3,4)` when the port is Float.
  - `"[VFX] Operators: links on operators and blocks"`: `set_input_link("a", 3, "result")` emits `changed` once, `get_input_link` returns `(3, "result")`, `inputs/a` disappears from the property list, `clear_input_link` brings it back; `set_links` skips an entry with an id < 1 or an empty output (`ERR_PRINT_OFF` around it); on a `TestBlock`, `link_property("amount", 2, "result")` emits `changed`, `is_linked("amount")`, and `get_links()` keeps insertion order over three properties; `hide_unless_bound` keeps a linked, unused property visible (use `VFXBlockPositionShape` with shape Point and `radius` linked: `radius` is shown).
- [ ] **Step 5: Run them.** Expected: they fail to compile (no `VFXOperator`).
- [ ] **Step 6: Implement** `VFXOperator` and the block links as specified above, register the abstract class, add `"VFXOperator"` to `config.py`, and write `doc_classes/VFXOperator.xml` plus the new `VFXBlock` members.
- [ ] **Step 7: Build and run** `*[VFX]*`. Expected: all pass, the golden test included.
- [ ] **Step 8: Commit** `VFX: Add the operator base class and block links`.

---

### Task 2: Emitters own operators; the system forwards and renames

**Files:** Modify `vfx_emitter.h/.cpp`, `vfx_system.h/.cpp`, `editor/vfx_graph.cpp` (`duplicate_emitter`), `doc_classes/VFXEmitter.xml`, `doc_classes/VFXSystem.xml`; test in `tests/test_vfx_operators.h`.

**Interfaces — Consumes:** Task 1. **Produces:**

```cpp
// VFXEmitter. Ids start at 1 and are never reused. Signal operator_constant_changed(operator_id: int, port: StringName).
int add_operator(const Ref<VFXOperator> &p_operator, int p_id = -1);  // returns the id; -1 with an error for null, an operator already in the emitter, an id < 1 or one in use. An explicit id >= next_operator_id moves next_operator_id to id + 1.
void remove_operator(int p_id);                 // does not touch links pointing at it
Ref<VFXOperator> get_operator(int p_id) const;  // null if absent
bool has_operator(int p_id) const;
int find_operator(const Ref<VFXOperator> &p_operator) const;  // id or -1
PackedInt32Array get_operator_ids() const;      // ascending
void set_operators(const Dictionary &p_operators); Dictionary get_operators() const;  // property "operators" (storage + editor-hidden), ascending ids; set also raises next_operator_id past the largest id
void set_next_operator_id(int p_id); int get_next_operator_id() const;  // storage; never below largest id + 1
// VFXSystem. Signal operator_constant_changed(emitter: VFXEmitter, operator_id: int, port: StringName); emits neither `changed` nor marks anything dirty.
```

The emitter connects each operator's `changed` to `_child_changed` and its `constant_changed` to its own forwarder (disconnected on removal and on `set_operators`). `rename_parameter()` also calls `rename_parameter` on every operator of every emitter inside the existing `batching` section, so it still emits one `changed`. `validate_emitter_entries()` skips the bindings of linked properties (`block->is_linked(property)`). `VFXGraph::duplicate_emitter` gives the copy a deep duplicate of every operator under the same id (`duplicate_deep(RESOURCE_DEEP_DUPLICATE_INTERNAL)`, then `set_operators`) and keeps `next_operator_id`.

- [ ] **Step 1: Write the failing tests.**
  - `"[VFX] Operators: emitter ids"`: three adds return 1, 2, 3; remove 3 then add returns 4; `add_operator(op, 2)` fails while 2 exists; after `remove_operator(2)`, `add_operator(op, 2)` succeeds and `get_next_operator_id()` stays 5; `get_operator_ids()` is `[1, 2, 4]`; adding the same operator twice fails; adding or removing emits `changed` once on the emitter and on the system.
  - `"[VFX] Operators: signals are forwarded"`: a structural edit (`set_input_link`) reaches the system as one `changed`; a constant edit reaches the system as `operator_constant_changed(emitter, id, "a")` and no `changed`, and after `MessageQueue::get_singleton()->flush()` `get_emitter_shader(0)` is the same object with the same code as before; a removed operator's constant edits are no longer forwarded.
  - `"[SceneTree][VFX] Operators: emitters round trip and duplicate"`: save and load a system whose emitter has operators 1 and 4 with links and constants; ids, `next_operator_id` (5), links and constants come back. A copy made as `duplicate_emitter` makes it (`emitter->duplicate()`, then `set_operators()` with each operator's `duplicate_deep(RESOURCE_DEEP_DUPLICATE_INTERNAL)` under the same id) has distinct operator objects with the same ids and the same `next_operator_id`; editing a constant on the copy leaves the original unchanged.
  - `"[VFX] Operators: renames and validation"`: `rename_parameter("speed", "pace")` renames a `TestOperator::parameter` and emits exactly one `changed` on the system. A property that is both linked and bound to a missing parameter produces no "Missing parameter" error.
- [ ] **Step 2: Run** `*Operators:*`. Expected: FAIL (compile errors on the new API).
- [ ] **Step 3: Implement** the interfaces above and update the class reference.
- [ ] **Step 4: Run** `*[VFX]*`. Expected: PASS.
- [ ] **Step 5: Commit** `VFX: Let emitters own operators`.

---

### Task 3: Compiler — expanding operators inside `value()`

**Files:** Modify `vfx_compiler.h/.cpp`; test in `tests/test_vfx_operators.h`.

**Interfaces — Consumes:** Tasks 1–2. **Produces:**

```cpp
struct VFXUsedConstant {                     // vfx_compiler.h (includes vfx_operator.h)
	String uniform;                          // "o<id>_<port>"
	int operator_id = -1;
	StringName port;
	VFXOperator::PortType type = VFXOperator::PORT_FLOAT;  // as compiled
	Vector4 value;                           // the constant at compile time
};
// VFXCompileError: new Source SOURCE_OPERATORS, new member LocalVector<int> operators (ids, in walk order).
// VFXCompileResult: new member LocalVector<VFXUsedConstant> constants (declaration order).
// VFXCodeBuilder, public additions for operators:
const VFXSystem *get_system() const;
int get_operator_id() const;                                    // the operator being generated, else -1
String parameter_uniform(const StringName &p_name);             // "p_<name>", marks it used; missing -> error, returns ""
String texture_uniform(const Ref<Texture2D> &p_texture, bool p_lookup_table);  // the existing t_N path; p_lookup_table adds " : repeat_disable"; texture() now uses it
```
(`particle_random()` is added in Task 5.)

Behaviour (spec, "Compilation"):

- `value(block, property)`: if `block->get_link(property, ...)`, expand and return the linked output converted to the property's port type (`FLOAT`→Float, `VECTOR2/3/4`, `COLOR`→Color; any other property type is the error `"<Block>: Property <p> cannot be linked."`). Otherwise the phase 1 code path, unchanged.
- Expansion is depth first over input ports in port order, memoized per `value()` call. Linked inputs are expanded and converted. An unlinked input with a constant is the uniform `o<id>_<port>`, declared once per shader (first-use order) after the parameter and texture uniforms, colour with `: source_color`, and recorded in `constants`. Each operator's outputs come from `generate()` with `get_operator_id()` set. On any error, a zero literal of the right type stands in so generation can go on.
- Conversions: identical, Float → any (`vec2(x)`, `vec3(x)`, `vec4(x)`), Vector4 ↔ Color (no-op).
- Errors (exact text; `<Op>` is `get_operator_name()`, `<Block>` is `get_block_name()`, stage names are `Initialize` / `Update`). Each error is reported once per compile: an identical message about the same sources is not added again.
  - `"<Block>: <property> is linked to a missing operator."` / `"<Op>: Input <port> is linked to a missing operator."`
  - `"<Block>: <property> is linked to <Source Op>.<output>, which does not exist."` / same with `"<Op>: Input <port> ..."`
  - `"Operators form a cycle: <Op A>, <Op B>."`: names in the order the walk entered them; `operators` lists the same ids.
  - `"<Block>: <property> expects a <Type> but <Source Op>.<output> is a <Type>."` / `"<Op>: Input <port> expects ..."`
  - `"<Op>: Input <port> must be connected."`
  - `"<Op>: Not available in <Stage> (read by <Block>.<property>)."`
  - Sources: messages starting with `<Block>` are on that block (`SOURCE_BLOCKS`); every other one is `SOURCE_OPERATORS` with the operators named. `builder.error()` called inside `generate()` is prefixed `"<Op>: "` and is on that operator.

- [ ] **Step 1: Write the failing tests** (TestOperator from Task 1; a `TestBlock` with `write_velocity` reads `amount` through `value()`):
  - `"[SceneTree][VFX] Operators: a linked property reads its operators"`: block `amount` → op 1 (input `a` linked to op 2) → op 2 (input `a` constant `(3,0,0,0)`). The source contains `uniform float o2_a;`, does not contain `o1_a`, contains no literal `3.0` for it, and `is_valid_shader()`. `result.constants` is `[{ "o2_a", 2, "a", PORT_FLOAT, (3,0,0,0) }]`. Compiling twice gives identical code.
  - `"[SceneTree][VFX] Operators: conversions"`: a Float output into a Vector3 operator input is written `vec3(` + expression + `)`; Color into Vector4 and back compile; a Vector3 output into a Float input gives `"Test Operator: Input a expects a Float but Test Operator.result is a Vector3."` with `SOURCE_OPERATORS` and the consumer's id. The same into the block gives the `"Test Block: amount expects ..."` form on the block.
  - `"[SceneTree][VFX] Operators: a shared operator is generated once per value() call"`: ops 2 and 3 both read op 1, the block reads op 4 = f(2, 3). The TestOperator's generate counter for op 1 is 1 per compile (add a `mutable int generate_count`).
  - `"[SceneTree][VFX] Operators: graph errors keep the last good shader"`: one sub-case per error above. Each one: compile a good graph through `VFXSystem::get_emitter_shader`, break it, flush, and check that `get_emitter_error_entries(0)` has the exact message and source (ids/block) and that the shader code is still the good one. Cycle: ops 1 → 2 → 1 reached from the block gives one error listing `[1, 2]`. Missing operator id 9 on the block. Missing output `nope`. Required input unconnected (`inputs[0].required = true`). Stage: TestOperator with `stages = STAGE_UPDATE` read by an Initialize block → `"Test Operator: Not available in Initialize (read by Test Block.amount)."`. Unlinkable: link a `TestBlock` `texture` property.
  - `"[SceneTree][VFX] Operators: unreachable and disabled are not checked"`: a broken operator nobody links to causes no error, and neither does a linked property of a disabled block.
  - `"[SceneTree][VFX] Operators: retype and recover"` (Review Focus 3): op 2's output retyped to Vector3 under a Float link → error, last good shader kept. Retyped back → compiles to the original code, and op 2's constant is unchanged.
  - `"[SceneTree][VFX] Operators: remove and restore"` (Review Focus 2): `remove_operator(2)` then `add_operator(op2, 2)` → source byte-identical to before.
- [ ] **Step 2: Run** `*Operators:*`. Expected: the new cases FAIL.
- [ ] **Step 3: Implement** the expansion in `vfx_compiler.cpp`. Keep the walk in private `VFXCodeBuilder` helpers (`_link_value`, `_expand_operator`, `_convert`). Extend `ErrorSource` with `LocalVector<int> operators` and `make_error()` with `SOURCE_OPERATORS`.
- [ ] **Step 4: Run** `*[VFX]*`. Expected: PASS, golden test included.
- [ ] **Step 5: Commit** `VFX: Compile operator graphs into block inputs`.

---

### Task 4: Constants as live uniforms (system cache and instances)

**Files:** Modify `vfx_system.h/.cpp`, `vfx_instance_3d.h/.cpp`, `doc_classes/VFXInstance3D.xml` (behaviour note); test in `tests/test_vfx_operators.h`.

**Interfaces — Consumes:** `VFXCompileResult::constants`, `VFXUsedConstant`, the signals of Task 2. **Produces:**

```cpp
// VFXSystem: EmitterShader keeps `LocalVector<VFXUsedConstant> constants` from the last good compile.
LocalVector<VFXUsedConstant> get_emitter_constant_snapshot(int p_index);  // not bound; compiles like the other getters
// VFXInstance3D: EmitterNode gains `LocalVector<VFXUsedConstant> constants`, taken wherever `parameters` is
// (_create_emitter_node, _refresh_shaders). New private:
void _write_constant(EmitterNode &p_entry, const VFXUsedConstant &p_constant);  // live operator value if the emitter still has that id, else the snapshot value; converted with VFXOperator::constant_to_variant(value, p_constant.type); set only if different
void _operator_constant_changed(const Ref<VFXEmitter> &p_emitter, int p_operator, const StringName &p_port);  // connected/disconnected with the system like _shaders_changed; writes the matching constants of the node whose emitter id matches; never asks the system for anything
```

- [ ] **Step 1: Write the failing tests** (`[SceneTree]`, using `add_instance` and `process_material`):
  - `"[SceneTree][VFX] Operators: constants reach the material"`: a block linked to op 1 with constant `a = (2,0,0,0)` → `process_material(instance, 0)->get_shader_parameter("o1_a") == 2.0`. A Color port's constant arrives as a `Color`.
  - `"[SceneTree][VFX] Operators: a constant edit does not recompile"`: watch the system's `changed` and `shaders_changed` and save the shader code. `set_input_constant("a", (5,0,0,0))`, then flush and process a frame. No `changed`, no `shaders_changed`, same code, and both instances of the system read `5.0`.
  - `"[SceneTree][VFX] Operators: a constant edited while a recompile is pending"` (Review Focus 1): make a structural edit that introduces a new constant uniform, then edit both the old and the new constant before the deferred recompile. After the flush, the material has both latest values. Same when the structural edit fails to compile: the old uniform gets the new value at once, the failed one never reaches the material.
  - `"[SceneTree][VFX] Operators: a removed operator keeps its value"`: remove a linked operator (the compile fails). The material keeps the last value (not zero), and a new instance created now gets the snapshot value.
- [ ] **Step 2: Run** `*Operators:*`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `*[VFX]*`. Expected: PASS.
- [ ] **Step 5: Commit** `VFX: Write operator constants as uniforms without recompiling`.

---

### Task 5: Input operators

**Files:** Create `vfx_operators_input.h/.cpp`, `doc_classes/VFXOperatorConstant.xml` … one per class; modify `vfx_compiler.h/.cpp` (add `String particle_random(int p_components)` to `VFXCodeBuilder`), `register_types.cpp`, `config.py`; test in `tests/test_vfx_operators.h`.

**Interfaces — Consumes:** Tasks 1–4. **Produces** (all `GDREGISTER_CLASS`; `get_operator_name()` in quotes; settings are bound properties that emit `changed`):

| Class | Name | Settings | Inputs | Outputs and code |
|---|---|---|---|---|
| `VFXOperatorConstant` | "Constant" | `type: PortType` | `value` (type, `linkable = false`, default 0) | `value` = the input |
| `VFXOperatorParameter` | "Parameter" | `parameter_name: StringName`, `parameter_type: VFXSystem::ParameterType` (default FLOAT) | — | `value`: Float for FLOAT/INT, Vector2, Vector3, Color for COLOR, Float otherwise. INT reads `float(p_x)` |
| `VFXOperatorAttribute` | "Attribute" | `attribute: enum { POSITION, VELOCITY, COLOR, SIZE, ANGLE, AGE, AGE_FRACTION, LIFETIME, CUSTOM }`, `custom_name: StringName`, `custom_type: PortType` (Float–Vector4; only shown for CUSTOM) | — | `value`: Vector3 / Vector3 / Color / Float…; AGE = `(<age> * <lifetime>)`, AGE_FRACTION = `<age>`, CUSTOM declares the attribute with its type |
| `VFXOperatorCollision` | "Collision" | — | — | `collided` = `(COLLIDED ? 1.0 : 0.0)`, `normal` = `COLLISION_NORMAL`, `depth` = `COLLISION_DEPTH`; stages UPDATE only |
| `VFXOperatorTime` | "Time" | — | — | `time` = `TIME`, `delta` = `DELTA` |
| `VFXOperatorRandom` | "Random" | `type: PortType` | `min` (0), `max` (1) | `value` = `mix(min, max, <particle_random(n)>)` |

Errors raised in `generate()` via `builder.error()` (so prefixed `"<Op>: "`): Parameter `"Missing parameter <name>."`, `"Parameter <name> is a <Type>, not a <Type>."` (type names: `Float, Int, Bool, Vector2, Vector3, Color, Texture, Curve, Gradient`), `"Parameter <name> cannot be read by an operator."` (Bool, Texture, Curve, Gradient); Attribute `"Attribute <name> is reserved."` for `base_color`, `base_size`, `was_colliding`, and `"An attribute needs a name."` for an empty custom name. `VFXOperatorParameter` and the sampling operators override `rename_parameter`.

`particle_random(n)` adds once, through `add_function("vfx_particle_random", ...)`:
```glsl
float vfx_particle_random(uint p_number, uint p_seed, uint p_salt) {
	return float(vfx_hash(vfx_hash(p_number + p_seed) ^ p_salt) % uint(16777216)) / 16777216.0;
}
```
and returns `vfx_particle_random(NUMBER, RANDOM_SEED, uint(S0))` for n = 1, or `vecN(...)` with one call per component, where `Sk = hash_murmur3_one_32(k, hash_murmur3_one_32(operator_id)) & 0x7fffffff`.

- [ ] **Step 1: Write the failing tests:**
  - `"[SceneTree][VFX] Operators: every input operator compiles"`: for every operator, every enum value of its settings (iterate with `enum_values()`) and every stage it supports, link a fitting `TestBlock`/`VFXBlockSetAttribute` property to each output (use a Set Attribute block whose `type` matches the output) and check no errors plus `is_valid_shader()`. For Collision also check that Initialize gives the stage error.
  - `"[SceneTree][VFX] Operators: parameter operator"` (Review Focus 5): with a FLOAT parameter `speed`, the source has `uniform float p_speed;` and `used_parameters` lists it. An INT parameter reads `float(p_count)`. Renaming to `pace` compiles with `p_pace`. Retyping to VECTOR3 gives `"Parameter: Parameter pace is a Vector3, not a Float."` on the operator, and removing it gives `"Parameter: Missing parameter pace."`; both keep the last good shader.
  - `"[SceneTree][VFX] Operators: random is per particle and stable"` (Review Focus 4): one Random operator read by an Initialize and an Update block yields the same `vfx_particle_random(NUMBER, RANDOM_SEED, uint(S))` text in `start()` and `process()`, with S fixed by the id. A second Random operator has a different S. A Vector3 Random has three distinct salts. The blocks' `vfx_random(vfx_seed)` calls are the same in number and order as without the operator.
  - `"[SceneTree][VFX] Operators: attribute operator"`: AGE is `(CUSTOM.y * CUSTOM.w)`. A CUSTOM `heat` Vector2 is declared in a USERDATA slot. Reading `base_size` gives `"Attribute: Attribute base_size is reserved."`.
- [ ] **Step 2: Run** `*Operators:*`. Expected: FAIL.
- [ ] **Step 3: Implement, register, list in `config.py`, write the class reference.**
- [ ] **Step 4: Run** `*[VFX]*`. Expected: PASS.
- [ ] **Step 5: Commit** `VFX: Add input operators`.

---

### Task 6: Maths and vector operators

**Files:** Create `vfx_operators_math.h/.cpp`, `doc_classes/VFXOperator<Name>.xml` per class; modify `register_types.cpp`, `config.py`; test in `tests/test_vfx_operators.h`.

**Interfaces — Produces** (`type` / `size` settings default to Float / Vector3; ports typed by them unless noted):

| Class | Name | Settings | Inputs (default) | Output code |
|---|---|---|---|---|
| `VFXOperatorBinary` | "Add", "Subtract", "Multiply", "Divide", "Min", "Max", "Power", "Modulo", "Step" (by operation) | `operation`, `type` | `a` (0), `b` (1) | `(a + b)`, `(a - b)`, `(a * b)`, `(a / b)`, `min(a, b)`, `max(a, b)`, `pow(a, b)`, `mod(a, b)`, `step(a, b)` → `result` |
| `VFXOperatorUnary` | "Negate", "Abs", "One Minus", "Saturate", "Floor", "Ceil", "Round", "Fract", "Sign", "Sqrt", "Exp", "Log", "Sin", "Cos", "Tan" | `operation`, `type` | `x` (required) | `(-x)`, `abs(x)`, `(1.0 - x)`, `clamp(x, 0.0, 1.0)`, `floor`, `ceil`, `round`, `fract`, `sign`, `sqrt`, `exp`, `log`, `sin`, `cos`, `tan` → `result` |
| `VFXOperatorMix` | "Mix" | `type` | `a` (0), `b` (1), `t` (0.5) | `mix(a, b, t)` |
| `VFXOperatorClamp` | "Clamp" | `type` | `x` (required), `min` (0), `max` (1) | `clamp(x, min, max)` |
| `VFXOperatorSmoothstep` | "Smoothstep" | `type` | `edge0` (0), `edge1` (1), `x` (required) | `smoothstep(edge0, edge1, x)` |
| `VFXOperatorRemap` | "Remap" | `type` | `x` (required), `in_min` (0), `in_max` (1), `out_min` (0), `out_max` (1) | see below |
| `VFXOperatorVector` | "Length", "Distance", "Dot", "Cross", "Normalize" | `operation`, `size` (Vector2–Vector4; Cross is always Vector3) | `a` (required), `b` (0; Distance, Dot, Cross only) | `length(a)`, `distance(a, b)`, `dot(a, b)` (Float); `cross(a, b)`; Normalize: `(dot(a, a) > 0.0 ? normalize(a) : <zero>)` with `a` in a local |
| `VFXOperatorCompose` | "Compose" | `type` (Vector2–Color, default Vector3) | `x`, `y`, `z`, `w` Float (0, 0, 0, 1) as the type has them | `vecN(x, y, …)` → `vector` |
| `VFXOperatorSplit` | "Split" | `type` (Vector2–Color, default Vector3) | `vector` (required) | `x`, `y`, `z`, `w` as the type has them, `<local>.x` … with the input in a local |

Remap, with locals (`d`, `z` of the port's type; for vectors `step` / `abs` are per component):
```glsl
d = in_max - in_min;
z = step(abs(d), <type>(1e-12));                       // 1 where the input range is empty
result = mix(out_min, out_max, (x - in_min) / (d + z) * (<type>(1.0) - z));  // out_min where empty
```

- [ ] **Step 1: Write the failing tests:**
  - `"[SceneTree][VFX] Operators: every maths operator compiles"`: for every class, every `operation` and every `type` / `size` (via `enum_values()`), in both stages, fed by Attribute or Constant operators of the right type and read by a Set Attribute of the output type: no errors and `is_valid_shader()`. Also check that the operation's GLSL function name or operator appears in the source.
  - `"[SceneTree][VFX] Operators: maths semantics in source"`: Remap's source contains `step(abs(` and multiplies by `(<type>(1.0) - <z local>)`. Normalize guards with `dot(`. Compose Color with `w` defaulting to 1 declares `uniform float o<id>_w;` and the snapshot value `(1,0,0,0)`. Split Vector2 has only `x`, `y` outputs (`find_output_port("z")` is false). Cross ignores `size` (ports are Vector3).
  - `"[VFX] Operators: changing operation or type changes the ports and keeps constants"`: Binary `b` set to `(2,3,4,5)` survives Float → Vector3 → Float. Changing `operation` emits `changed` and `notify_property_list_changed`.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement, register, `config.py`, class reference.** One Binary/Unary/Vector class each with an `operation` enum; its name follows the operation.
- [ ] **Step 4: Run** `*[VFX]*`. Expected: PASS.
- [ ] **Step 5: Commit** `VFX: Add maths and vector operators`.

---

### Task 7: Sampling and noise operators

**Files:** Create `vfx_operators_sampling.h/.cpp`, their doc XML; modify `vfx_block_utils.h/.cpp` (move `NOISE_FUNCTIONS` there, add `String noise_vector(const String &p_field)` returning the three-sample `vec3(vfx_noise(...), ...)` expression Turbulence uses today), `vfx_blocks_update.cpp` (Turbulence uses both), `register_types.cpp`, `config.py`.

**Interfaces — Produces:**

| Class | Name | Settings | Inputs | Output |
|---|---|---|---|---|
| `VFXOperatorSampleCurve` | "Sample Curve" | `curve: Curve`, `parameter_name: StringName` (wins when set) | `t` Float (0) | `value` Float = `texture(<sampler>, vec2(t, 0.0)).r` |
| `VFXOperatorSampleGradient` | "Sample Gradient" | `gradient: Gradient`, `parameter_name` | `t` Float (0) | `color` Color = `VFXBlockUtils::sample_gradient(builder, sampler, t)` |
| `VFXOperatorNoise` | "Noise" | `vector: bool` | `position` Vector3 (required), `frequency` Float (1), `offset` Vector3 (0) | `value` Float = `vfx_noise(field)` or Vector3 = `noise_vector(field)`, `field = position * frequency + offset` in a local |

Each sampling operator owns its texture like `VFXBlockSizeOverLife` / `VFXBlockColorOverLife` (`CurveTexture` in `TEXTURE_MODE_RED`, `make_gradient_texture()`), exposed by `get_curve_texture()` / `get_gradient_texture()`. Setting the curve/gradient emits `changed` only when it goes from null to non-null or back. Replacing one resource with another, or editing its points, emits nothing (the owned texture follows). Setting `parameter_name` emits `changed`. The sampler is `parameter_uniform(name)` after checking the parameter is a Curve/Gradient (errors as in Task 5: `"Missing parameter <name>."`, `"Parameter <name> is a <Type>, not a Curve."`). Otherwise it is `texture_uniform(owned_texture, true)`. Without either: `"No curve."` / `"No gradient."`.

- [ ] **Step 1: Write the failing tests:**
  - `"[SceneTree][VFX] Operators: sampling and noise compile"`: own curve, Curve parameter, own gradient, Gradient parameter, Noise with `vector` false and true, each in both stages: no errors and `is_valid_shader()`. The own-curve case puts the `CurveTexture` in `result.textures`. With nothing set: `"Sample Curve: No curve."`.
  - `"[SceneTree][VFX] Operators: curve edits do not recompile"`: after a good compile, editing curve points and replacing the curve with another `Curve` emit no `changed` on the system, and the `Shader`'s default texture is still the operator's `CurveTexture`, whose `get_curve()` is the new curve. Setting it to null emits `changed`.
  - The golden test still passes with Turbulence using the moved noise.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement, register, `config.py`, class reference.**
- [ ] **Step 4: Run** `*[VFX]*` and `*[Sequencer]*`. Expected: PASS.
- [ ] **Step 5: Commit** `VFX: Add sampling and noise operators`.

---

### Task 8: Editor — showing operators and block inputs

**Files:** Create `editor/vfx_graph_operators.h/.cpp`; modify `editor/vfx_graph.h/.cpp`, `editor/vfx_binding_inspector.h/.cpp`, `editor/vfx_editor_plugin.h/.cpp`, `register_types.cpp` (`GDREGISTER_INTERNAL_CLASS(VFXGraphOperators)`).

**Interfaces — Consumes:** Tasks 1–7. **Produces:**

```cpp
class VFXGraphOperators : public Object {       // owned by VFXGraph (memnew in its constructor, memdelete in its destructor)
public:
	void setup(VFXGraph *p_graph);
	// After a block row of a context node: one sub-row per linkable property the Inspector shows
	// (all if expanded, else only the linked ones), with a left port of type PORT_TYPE_VALUE + PortType.
	void add_block_input_rows(GraphNode *p_node, int p_column, VFXBlock::Stage p_stage, int p_block_index, bool p_expanded);
	void build_nodes();                          // operator GraphNodes and all their connections; after the columns
	void clear();                                // before a rebuild (same deferred-free pattern as the context nodes)
	void append_signature(String &r_signature) const;  // ids, classes, port layouts, links, positions; not constants
	bool find_operator_node(const StringName &p_node, int &r_column, int &r_operator) const;
	GraphNode *get_operator_node(int p_column, int p_operator) const;
	String get_operator_error_text(int p_column, int p_operator) const;
	void update_constant_labels(const Ref<VFXEmitter> &p_emitter, int p_operator);  // in place, no rebuild
};
// VFXGraph: static constexpr int PORT_TYPE_VALUE = 2 (value port type = 2 + VFXOperator::PortType);
// add_valid_connection_type(Float -> each other value type, Vector4 <-> Color) in the constructor.
// Signal operator_selected(operator: VFXOperator). Bound: select_operator(emitter, id), get_operator_node(emitter, id),
// get_operator_error_text(emitter, id), set_block_expanded(emitter, stage, block, expanded), is_block_expanded(...).
```

Display rules (spec, "Editor"):
- Block rows get an expand arrow button. The expanded state is held in `HashSet<ObjectID> expanded_blocks` on `VFXGraph`; toggling forces a rebuild and is not an undo action.
- Sub-rows show the property name, indented. Linked ones show `name ←`.
- Operator node: named `o<column>_<id>`, at the operator's `_vfx_graph_position` metadata (unscaled units). The default when there is none is left of the column's Initialize node, stacked by id. The title is `get_operator_name()`, plus ` · <emitter display name>` when the system has more than one emitter. One row per `max(inputs, outputs)`: left label `a = <value>` (unlinked, constant formatted like the Spawn info), `a` (linked), `a (required)` (required, unlinked); right label is the output name. Port colours come from a fixed per-type table.
- Connections: an operator output to an operator input, and an operator output to a block sub-row port, for every stored link whose ends exist.
- Errors: entries with `SOURCE_OPERATORS` turn the title red (like the column title) and are shown in a red label at the node's bottom and in its tooltip.
- The graph connects to the system's `operator_constant_changed` and calls `update_constant_labels`.
- Selecting an operator node emits `operator_selected`. `VFXEditor` inspects it with `_inspect_part`.
- `VFXBindingProperty`: for a linked block property, shows `Linked: <operator name>` read-only in place of the editor. No revert arrow and no key button, as while bound.

- [ ] **Step 1: Implement.**
- [ ] **Step 2: Build.** Expected: success, no new warnings.
- [ ] **Step 3: Run** `*[VFX]*`. Expected: PASS.
- [ ] **Step 4: Verify in the editor** (set up godot-ai: `ToolSearch` for `mcp__godot-ai__*`, run the freshly built editor on a scratch project outside the repository, e.g. `%TEMP%\vfx_ops_scratch`, and activate a session). Build a system by script (`editor_manage`/`script` tools) with an emitter whose Velocity `speed_max` is linked to a Multiply fed by a Random and a Constant, and a cycle in a second emitter. Check with screenshots: the expand arrow shows and hides sub-rows, and linked rows stay visible while collapsed; operator nodes show their ports, labels and connections; the cycle's operators have red titles and the message; editing the Constant's value in the Inspector updates its label without the node being recreated (compare `get_operator_node` instance ids); selecting an operator inspects it; the linked property reads `Linked: Multiply` in the block's Inspector. Note every item you could not check.
- [ ] **Step 5: Commit** `VFX: Show operators and block inputs in the graph`.

---

### Task 9: Editor — editing operators

**Files:** Modify `editor/vfx_graph_operators.*`, `editor/vfx_graph.*`, `editor/vfx_binding_inspector.*`.

**Interfaces — Produces** (bound on `VFXGraph`; each is one undo action named as in quotes; positions are unscaled graph units):

```cpp
int add_operator(int p_emitter, const StringName &p_class, const Vector2 &p_position);  // "Add VFX Operator"; returns id or -1 (not a VFXOperator class)
void remove_operators(int p_emitter, const PackedInt32Array &p_ids);   // "Remove VFX Operators"; also clears every link to them (operators and blocks); undo restores operators under their ids and every link
void connect_operators(int p_emitter, int p_from, const StringName &p_from_port, int p_to, const StringName &p_to_port);  // "Connect VFX Operators"; replaces the input's link
void disconnect_operator_input(int p_emitter, int p_operator, const StringName &p_port);  // "Disconnect VFX Operator Input"
void link_block_property(int p_emitter, int p_stage, int p_block, const StringName &p_property, int p_from, const StringName &p_from_port);  // "Link VFX Block Property"; removes the binding too
void unlink_block_property(int p_emitter, int p_stage, int p_block, const StringName &p_property);  // "Unlink VFX Block Property"
void set_operator_position(int p_emitter, int p_operator, const Vector2 &p_position);  // as a node drag end does: "Move VFX Operator"
Vector2 get_operator_position(int p_emitter, int p_operator) const;
bool can_connect(int p_emitter, int p_from, const StringName &p_from_port, int p_to, const StringName &p_to_port) const;  // false across emitters, on a type mismatch, or if it would close a cycle
PackedStringArray get_operator_classes() const;  // registered, instantiable VFXOperator classes, sorted by menu text
```

Wiring:
- `is_node_hover_valid` / `connection_request` / `disconnection_request` delegate to the helper when either end is an operator node or a block sub-row port. The event-link handling stays as it is. A drag off a linked input uses the pending-disconnect pattern, so moving a link elsewhere is one action.
- `popup_request` opens "Add Operator", with submenus Inputs, Math, Vector and Sampling (Binary, Unary and Vector operations appear as separate items that set `operation`). The emitter is the column whose x-range is nearest the click.
- `connection_to_empty` / `connection_from_empty` open the same menu. The new operator belongs to the dragged port's emitter and is connected in the same action, named "Add VFX Operator".
- `delete_nodes_request` removes the operator nodes among the given ones.
- An operator node drag ends in `set_operator_position` (as the columns commit).
- `VFXBindingProperty`'s menu gets "Unlink" on a linked property. Binding a linked property unlinks it in the same action.
- All objects added to an action are pinned with `vfx_begin_action()`.

- [ ] **Step 1: Implement.**
- [ ] **Step 2: Build.** Expected: success.
- [ ] **Step 3: Run** `*[VFX]*`. Expected: PASS.
- [ ] **Step 4: Verify in the editor with godot-ai**, by script through the bound methods and by hand-like interactions where the tools allow. For each of the following, check the result, undo it, check the state is back, and redo it: add an operator; connect two operators; link one to a block property (a binding on it is removed, and undo restores it); disconnect; unlink from the Inspector; move a node (the position survives save and reopen); remove two operators that are linked to a block and to each other (undo restores the ids, the links and the same generated shader, via "Show Generated Shader"). `can_connect` refuses a cross-emitter link, a Vector3 into a Float, and a link that closes a cycle. With a `VFXInstance3D` playing in the scene, dragging a Constant's value slider in the Inspector changes the effect live with no `shaders_changed` (watch with a script). Note every item you could not check.
- [ ] **Step 5: Commit** `VFX: Edit operators in the graph`.

---

### Task 10: Sample graphs, class reference check, full suites

**Files:** `doc_classes/*.xml` (fixes only); nothing in the repository for the samples.

- [ ] **Step 1: Build the spec's two sample graphs** in the scratch project with the editor (godot-ai), and check them with screenshots while they play:
  - Sparks: Burst emitter. Velocity `speed_max` = Random(2, 6) × Parameter `power`. Colour (Initialize) = Sample Gradient(Length(velocity attribute) / 10). Gravity force, with Collision (Update) feeding a Set Attribute `hit`.
  - Smoke: Rate emitter. Size (Update, via Set Attribute `size`) = Sample Curve(Age Fraction) + Noise(position) × 0.2.
  Changing `power` on the instance and the Constant `10` in the graph both change the effect without a recompile. Record anything that does not behave as described as a defect to fix before continuing.
- [ ] **Step 2: Validate the class reference.** `python doc/tools/make_rst.py --dry-run doc/classes modules`. Expected: no errors or warnings for `VFXOperator*` and the changed VFX classes; every member, method, signal and enum value has a description.
- [ ] **Step 3: Run the full suites.** `bin\godot.windows.editor.x86_64.console.exe --test --test-case="*[VFX]*"` and `--test-case="*[Sequencer]*"`. Expected: both pass; record the summary lines.
- [ ] **Step 4: Commit** `VFX: Complete the operator class reference` (only if Step 1 or 2 changed files).

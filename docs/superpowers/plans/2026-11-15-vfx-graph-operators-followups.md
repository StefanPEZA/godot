# VFX Graph Operators — Follow-ups Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Close the gaps left by phase 2: operators that do not follow their column, a missing revert arrow and parameter picker, a truncated "Linked" label, a few correctness edges, and the duplication and test gaps the reviews deferred.

**Architecture:** No new subsystem. Shared operator rules (type conversion, port construction, menu category) move onto `VFXOperator` so the compiler and the editor read one definition. The editor gains one Inspector property (the parameter picker), and the "Add Operator" menu moves into its own class. Every behaviour change is test-first where the test runner can reach it; editor behaviour is checked in the live editor with godot-ai suites.

**Tech Stack:** C++17 (Godot module), SCons, doctest, Godot shading language, `GraphEdit`, `EditorInspectorPlugin`, `EditorUndoRedoManager`, godot-ai MCP (`test_run`).

**Spec:** `docs/superpowers/specs/2026-11-15-vfx-graph-operators-design.md` (phase 2). The follow-ups come from the phase 2 reviews; the small design decisions they need are recorded under "Decisions" below and are binding for this plan.

## Global Constraints

- Branch: create `vfx-operators-followups` from the tip of `polygames` (`8dd62984f7` or later); one commit per task, subject prefix `VFX: `. When every task is done, the `[VFX]` and `[Sequencer]` suites pass and the whole-branch review is resolved, squash-merge into `polygames` as ONE commit with subject `VFX: Polish operator nodes` and a short body. Never push, never delete the branch, never rebase or amend `polygames` commits. If tests fail or the review leaves open problems, stop on the branch and report.
- No file outside `modules/vfx/` is modified (the `docs/` tree excepted). If a task seems to need a core, renderer or editor change, stop and report.
- Phase 1 files keep compiling to byte-identical source (the golden test `"[SceneTree][VFX] Operators: phase 1 source is unchanged"` must pass unchanged). Phase 2 files (operators, links, `_vfx_graph_position` metadata) load and behave the same.
- The compiler stays pure and deterministic; a failed compile keeps the last good shader; operator constant edits never emit `changed`.
- Every editor edit is one `EditorUndoRedoManager` action made through `vfx_begin_action()`.
- Qualities, in order when they conflict: correctness, smoothness, simplicity, efficiency.
- Every source file starts with the standard Godot copyright header; headers use `#pragma once`. Every registered class has `doc_classes/<Class>.xml` and is listed in `config.py`; keep the XML identical to what `--doctool` writes.
- Build only from the PowerShell tool: `scons platform=windows target=editor tests=yes` from the repo root, incremental, never clean, one build at a time; stop the scratch editor first (`Get-Process godot.windows.editor.x86_64* | Stop-Process`), never python/godot-ai processes. Tests: `bin\godot.windows.editor.x86_64.console.exe --test --test-case="*[VFX]*"`. New cases are named `"[VFX] Operators: ..."` / `"[SceneTree][VFX] Operators: ..."` in `modules/vfx/tests/test_vfx_operators.h`.
- Editor checks use the scratch project `%TEMP%\vfx_ops_scratch` (add-on junction to `D:\github\godot-ai\plugin\addons\godot_ai`, local godot-ai server from `D:\github\godot-ai`), the editor launched with `--screen 1` (the second display; confirm with `DisplayServer.window_get_current_screen() != DisplayServer.get_primary_screen()`). Checks are `McpTestSuite` files in `res://tests/` run with `test_run`: synchronous `test_*` methods with at least one assertion, deferred work between suites, state through `Engine.set_meta`; nodes that must survive between runs are parented to `EditorInterface.get_base_control()`, not the edited scene; undo through the history that holds the action (check `get_current_action_name()` first). Anything not checked this way is reported as unverified.

## Decisions

1. **Operators follow their column.** When a column moves (node drag, `set_emitter_position`), the same action moves every operator of that emitter that has a saved `_vfx_graph_position` by the same delta. Positions stay absolute and the saved format does not change (no migration); operators without a saved position already follow through the default layout.
2. **Revert arrow on operator inputs.** `inputs/<port>` can be reverted to the port's default value.
3. **Parameter picker.** `parameter_name` of the Parameter, Sample Curve and Sample Gradient operators is edited in the Inspector with a menu of the dock system's parameters that the operator can read (Parameter: Float, Int, Vector2, Vector3, Color; Sample Curve: Curve; Sample Gradient: Gradient), plus "None". Picking one sets `parameter_name` and, for the Parameter operator, `parameter_type` in one action named "Set VFX Operator Parameter". A name that is not in the system stays shown (it is reported by the compiler, as now).
4. **"Linked: …" is shown in full.** While linked, the block property's read-only text takes the full Inspector width under the property name (as vector properties already do) and its tooltip carries the full text.
5. **Inspector "Unlink" is disabled** for a block that is not part of the dock's system, like binding already is.
6. **One conversion rule.** `VFXOperator::can_convert(from, to)` is the only definition of the type rule (same type, Float to anything, Vector4 ↔ Color); the compiler, the editor's connection checks and the GraphEdit valid connection types all use it.
7. **Menu category on the operator.** `virtual String VFXOperator::get_operator_category() const` returns `"Inputs"`, `"Math"`, `"Vector"` or `"Sampling"` (base: `"Other"`); the "Add Operator" menu groups by it and lists any category it finds, so a new operator class needs no editor change.
8. **Stale instance snapshot.** `VFXInstance3D::_configure_emitter_node` refreshes the node's constant snapshot values from `VFXSystem::get_emitter_constant_snapshot()` before writing constants, so an instance never falls back to a stale value.

Not in this plan, with the reason:

- *Inspector edits of unsaved operators and blocks going to the scene's undo history.* The history is chosen by `EditorUndoRedoManager::get_history_id_for_object()` in the engine; changing it needs an editor change outside `modules/vfx/`. Phase 1 blocks behave the same.
- *Default operator stack under the Output node making wires loop upward.* It only applies to operators without a saved position (loaded or scripted); operators added in the editor are placed where the user clicked or dropped.
- *Cycle messages with repeated names ("Add, Add").* Every operator of the cycle is highlighted with the message on the graph, which disambiguates it.

## Review Focus

1. **A column moved while some of its operators were dragged in the same drag.** Each operator moves exactly once (by its own drag), not twice. Pinned in Task 3.
2. **Undo of a column move.** The column and every operator moved with it go back in one undo. Pinned in Task 3.
3. **A Parameter operator picked to a parameter of another type.** `parameter_type` follows, the operator's output port retypes, and links that no longer fit report a type mismatch, not a crash. Pinned in Task 4.
4. **Revert on a linked or required input.** Neither shows a revert arrow (they show no constant). Pinned in Task 2.
5. **The conversion refactor.** Generated source for every phase 2 test stays byte-identical. Pinned in Task 1 by the existing tests passing unchanged.

## File Structure

```
modules/vfx/
  vfx_operator.h/.cpp              + can_convert(), make_port(), get_operator_category(), revert of inputs/*,
                                     _rename_parameter_name() helper
  vfx_operators_input/math/sampling.*  use the base helpers; categories
  vfx_compiler.cpp                 _convert() uses VFXOperator::can_convert()
  vfx_instance_3d.cpp              snapshot refresh in _configure_emitter_node()
  editor/vfx_operator_menu.h/.cpp  (new) VFXOperatorMenu: the "Add Operator" menu
  editor/vfx_graph_operators.*     menu code moved out; can_convert removed; column-follow helper
  editor/vfx_graph.cpp             _commit_positions() moves operators with their column; valid types from can_convert
  editor/vfx_binding_inspector.*   linked text full width; Unlink disabled outside the system;
                                   VFXOperatorParameterProperty (picker)
  tests/test_vfx_operators.h
```

---

### Task 1: One definition of the operator rules

**Files:** Modify `vfx_operator.h/.cpp`, `vfx_operators_input.cpp`, `vfx_operators_math.cpp`, `vfx_operators_sampling.cpp`, `vfx_compiler.cpp`, `editor/vfx_graph_operators.h/.cpp`, `editor/vfx_graph.cpp`, `doc_classes/VFXOperator.xml`; test in `tests/test_vfx_operators.h`.

**Interfaces — Produces:**

```cpp
// VFXOperator (all static helpers are not bound, except get_operator_category)
static bool can_convert(PortType p_from, PortType p_to);   // same type, Float -> any, Vector4 <-> Color
static Port make_port(const StringName &p_name, PortType p_type, real_t p_default = 0.0, bool p_required = false);
virtual String get_operator_category() const;              // base "Other"; bound
protected: static bool _rename_parameter_name(StringName &r_name, const StringName &p_from, const StringName &p_to);  // true if renamed
```

Categories: Constant, Parameter, Attribute, Collision, Time, Random → `"Inputs"`; Binary, Unary, Mix, Clamp, Smoothstep, Remap → `"Math"`; Vector, Compose, Split → `"Vector"`; SampleCurve, SampleGradient, Noise → `"Sampling"`. The three file-local `make_port` copies are removed (Compose keeps its `(d, 0, 0, 0)` float default by passing the vector explicitly or by an overload — keep its `w` snapshot `(1,0,0,0)`). `VFXCodeBuilder::_convert` keeps writing the expression but asks `can_convert` whether it may; `VFXGraphOperators::can_convert` is deleted (callers use `VFXOperator::can_convert`); `VFXGraph`'s constructor registers a valid connection type for every pair `(a, b)` with `a != b && VFXOperator::can_convert(a, b)`. Parameter, SampleCurve and SampleGradient `rename_parameter` use `_rename_parameter_name`.

- [ ] **Step 1: Branch** `vfx-operators-followups` from `polygames`.
- [ ] **Step 2: Write the failing tests:** `"[VFX] Operators: one conversion rule"` asserts the full 5×5 table of `VFXOperator::can_convert` (true exactly for equal types, Float→any, Vector4↔Color). `"[VFX] Operators: every operator has a menu category"` instantiates every registered `VFXOperator` subclass (ClassDB inheriters, instantiable) and asserts its category is one of the four above, with the mapping listed.
- [ ] **Step 3: Run** `--test-case="*Operators:*"`. Expected: build fails (no `can_convert` / `get_operator_category` on `VFXOperator`).
- [ ] **Step 4: Implement** as above and update the class reference for `get_operator_category`.
- [ ] **Step 5: Run** `*[VFX]*`. Expected: PASS, with every pre-existing test unchanged (golden and exact-expression tests included).
- [ ] **Step 6: Commit** `VFX: Define the operator rules in one place`.

---

### Task 2: Operator Inspector polish

**Files:** Modify `vfx_operator.h/.cpp`, `editor/vfx_binding_inspector.h/.cpp`; test in `tests/test_vfx_operators.h` and scratch suites.

**Interfaces — Produces:** `VFXOperator::_property_can_revert(const StringName &p_name) const` and `_property_get_revert(const StringName &p_name, Variant &r_property) const` for `inputs/<port>`: revertible when the port exists, is not required, is linkable or constant-only, and is not linked; the revert value is `constant_to_variant(port.default_value, port.type)`.

- [ ] **Step 1: Write the failing test** `"[VFX] Operators: inputs revert to the port default"`: on a Binary (Float), `property_can_revert("inputs/b")` is true and `property_get_revert("inputs/b")` is `1.0`; after `set_type(PORT_VECTOR3)` it is `Vector3(1, 1, 1)`; a linked `a` and a required Unary `x` are not revertible; an unknown `inputs/zz` is not; Compose `w` reverts to `1.0`.
- [ ] **Step 2: Run** it. Expected: FAIL.
- [ ] **Step 3: Implement** the revert methods. Then, in `VFXBindingProperty`, Decision 4 (linked text full width under the name, tooltip = full text) and Decision 5 (Unlink disabled when the block is not `is_part_of_system` of the dock's system).
- [ ] **Step 4: Build, run** `*[VFX]*`. Expected: PASS.
- [ ] **Step 5: Editor check** (scratch suites `vfx_fu2_*`): the revert arrow shows on an unlinked `inputs/b` and reverting is one undo action whose undo is live in a playing instance's material; a linked Velocity `speed_max` shows `Linked: Multiply` with the full text (its Control's width equals the Inspector's content width and `tooltip_text` contains the full text); Unlink is disabled for a VFXBlock that is not in the dock's system (inspect a standalone `VFXBlockVelocity.new()` linked by script).
- [ ] **Step 6: Commit** `VFX: Revert operator inputs and show links in full`.

---

### Task 3: Operators follow their column

**Files:** Modify `editor/vfx_graph.cpp`, `editor/vfx_graph_operators.h/.cpp`; test in `tests/test_vfx_operators.h` and scratch suites.

**Interfaces — Produces:** `static void VFXGraphOperators::get_column_follow_moves(const Ref<VFXEmitter> &p_emitter, const Vector2 &p_delta, const HashSet<ObjectID> &p_already_moved, LocalVector<PositionChange> &r_moves)`: for every operator of the emitter with a saved Vector2 `_vfx_graph_position` that is not in `p_already_moved`, one change to `saved + p_delta` (unscaled units). `VFXGraph::_commit_positions()` calls it for every moved column (delta = new origin − saved origin), skipping operators the same drag already moved, and adds the changes to the same action (named as today by what moved).

- [ ] **Step 1: Write the failing test** `"[VFX] Operators: a moved column takes its placed operators along"`: emitter with operators 1 at (100, 400), 2 without a position, 3 at (50, 50) listed as already moved → changes contain exactly operator 1 at (100, 400) + (200, −20); operator 2 has none; operator 3 none.
- [ ] **Step 2: Run** it. Expected: FAIL (no such function).
- [ ] **Step 3: Implement** the helper and the `_commit_positions()` integration (also used by `set_emitter_position`).
- [ ] **Step 4: Build, run** `*[VFX]*`. Expected: PASS.
- [ ] **Step 5: Editor check** (scratch suites `vfx_fu3_*`): place two operators of emitter 0 (`set_operator_position`), then `set_emitter_position(0, origin + (200, 50))` → both operators' saved positions moved by (200, 50), emitter 1's operators unchanged, one action "Move VFX Emitter"; undo puts the column and both operators back; a drag (emit the node's position change + end of move as the Task 9 suites did) of the Spawn node together with one of the operators selected moves that operator once (Review Focus 1); positions survive save and reload.
- [ ] **Step 6: Commit** `VFX: Move placed operators with their column`.

---

### Task 4: Parameter picker on operators

**Files:** Modify `editor/vfx_binding_inspector.h/.cpp` (new class `VFXOperatorParameterProperty : EditorProperty`, and the inspector plugin handling `parameter_name` of operators), `register_types.cpp` (`GDREGISTER_INTERNAL_CLASS`); test with scratch suites.

**Interfaces — Produces:** `VFXOperatorParameterProperty` shows the current name (or "None") on a button; its menu lists the dock system's parameters the operator can read (Decision 3), in parameter order, each with its type; choosing one makes one action "Set VFX Operator Parameter" doing `parameter_name` (and `parameter_type` for `VFXOperatorParameter`); "None" clears the name. Bound for scripted checks: `get_menu_items() -> PackedStringArray`, `pick(int p_index)`.

- [ ] **Step 1: Implement.**
- [ ] **Step 2: Build, run** `*[VFX]*`. Expected: PASS.
- [ ] **Step 3: Editor check** (scratch suites `vfx_fu4_*`): with parameters `speed` (Float), `count` (Int), `flag` (Bool), `dir` (Vector3), `fade` (Curve), `tint` (Gradient): the Parameter operator's menu lists None, speed, count, dir; Sample Curve lists None, fade; Sample Gradient lists None, tint. Picking `dir` on a Parameter operator linked to a Float input sets name and type in one action, the output port becomes Vector3, and the compile reports the type mismatch on the consumer (Review Focus 3); undo restores both settings and the error clears. A name that is not a parameter (set by script) is shown as is.
- [ ] **Step 4: Commit** `VFX: Pick operator parameters from a menu`.

---

### Task 5: "Add Operator" menu in its own class

**Files:** Create `editor/vfx_operator_menu.h/.cpp`; modify `editor/vfx_graph_operators.h/.cpp`, `register_types.cpp`; test in `tests/test_vfx_operators.h`.

**Interfaces — Produces:** `class VFXOperatorMenu : public Object` owning the PopupMenu: `void fill()` (submenus from `get_operator_category()`, categories in the order Inputs, Math, Vector, Sampling, then any other alphabetically; Binary/Unary/Vector operations as separate items), `PopupMenu *get_popup()`, signal `operator_chosen(class_name: StringName, operation: int)`. `VFXGraphOperators` keeps the request (column, position, port to connect) and reacts to `operator_chosen`; the menu code and the hard-coded `INPUT_CLASSES` / `VECTOR_CLASSES` / `SAMPLING_CLASSES` lists leave `vfx_graph_operators.cpp`. When a new operator is connected to a dragged port, an output whose type equals the input's type is preferred over one that only converts (Split from a Vector3 input links nothing of Float by broadcast when an exact match exists; if none matches exactly, the first convertible output as today).

- [ ] **Step 1: Write the failing test** `"[SceneTree][VFX] Operators: the add menu groups by category"`: a `VFXOperatorMenu` filled lists the four submenus in order, each containing exactly the operator names of its category (from Task 1's mapping); the test does not depend on other test-registered classes (assert membership, not "last item").
- [ ] **Step 2: Run** it. Expected: FAIL. Replace the old order-dependent assertion `classes[classes.size() - 1] == "VFXOperatorTime"` in the existing menu test with a membership check.
- [ ] **Step 3: Implement** the class and the move; keep every existing editor behaviour.
- [ ] **Step 4: Build, run** `*[VFX]*`. Expected: PASS.
- [ ] **Step 5: Editor check:** re-run the Task 9 suites `vfx_t9_1` … `vfx_t9_7` in a freshly started editor. Expected: all pass (menu adds from canvas and from dragged ports unchanged).
- [ ] **Step 6: Commit** `VFX: Move the Add Operator menu into its own class`.

---

### Task 6: Runtime edge and test gaps

**Files:** Modify `vfx_instance_3d.cpp`; test in `tests/test_vfx_operators.h`.

- [ ] **Step 1: Write the failing test** `"[SceneTree][VFX] Operators: an instance never falls back to a stale constant"`: an instance plays a block linked to operator 1 with constant 4. Remove operator 1 (compile fails; the material keeps 4). Edit the removed operator's constant to 8 (not forwarded: it is not in the emitter). Put it back with `add_operator(op, 1)` and flush (same code, so no `shaders_changed`; the system's snapshot now holds 8; the material reads the live 8). Remove it again and flush. Expected: the existing instance's material reads 8, the same as a new instance (today it falls back to its own older copy, 4).
- [ ] **Step 2: Run** it. Expected: FAIL.
- [ ] **Step 3: Implement** Decision 8.
- [ ] **Step 4: Add the missing tests** (each must fail if its behaviour is broken; show that by reverting the relevant line once): `"... a Texture parameter cannot feed a sampler"` (Sample Curve with a Texture parameter → `"Sample Curve: Parameter <n> is a Texture, not a Curve."`), `"... Noise needs a position"` (unlinked `position` → `"Noise: Input position must be connected."`), `"... toggling Noise vector changes its ports"` (`changed` and `property_list_changed` emitted, output type Float ↔ Vector3), `"... a curve set after compiling is sampled"` (null → curve emits `changed`, the recompiled shader's default texture `t_0` is the operator's CurveTexture).
- [ ] **Step 5: Run** `*[VFX]*`. Expected: PASS.
- [ ] **Step 6: Commit** `VFX: Keep instances on the latest constant and cover the remaining operator cases`.

---

### Task 7: Full suites, docs and hand-check list

- [ ] **Step 1: Docs.** `bin\godot.windows.editor.x86_64.console.exe --doctool .` from the repo root leaves the tree clean (fill any new descriptions); `python doc/tools/make_rst.py --dry-run doc/classes modules platform` reports no warnings or errors.
- [ ] **Step 2: Suites.** `--test-case="*[VFX]*"` and `--test-case="*[Sequencer]*"` pass; record the summary lines.
- [ ] **Step 3: Editor regression.** In a freshly started editor run every scratch suite family in order (`vfx_ops_*`, `vfx_t9_*`, `vfx_fx_*`, `vfx_fu2_*`, `vfx_fu3_*`, `vfx_fu4_*`); all pass.
- [ ] **Step 4: Hand-check list for the user** (report each as unverified unless the user confirms it): drag a link between two emitters (refused); drag a node with the mouse and undo with Ctrl+Z; right-click the canvas and add an operator; drag the Constant's value slider while an effect plays; pick a parameter from the new menu; move a column with placed operators.
- [ ] **Step 5: Commit** only if docs changed: `VFX: Update the operator class reference`.

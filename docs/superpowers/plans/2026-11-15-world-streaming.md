# World Streaming (Phase 1) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add `modules/world_streaming`: a `StreamingWorld3D` node whose child units are edited as one scene, stored as per-cell files, and loaded at runtime around streaming sources under a per-frame time budget.

**Architecture:** `StreamingGrid` is pure maths. `StreamingCellData` is the on-disk cell (one tiny `PackedScene` per unit). `StreamingWorld3D` runs a forward-only state machine per cell using threaded resource loading. In the editor, a plugin writes cells in `apply_changes()` (just before the scene is serialised), hides the units from the level file by clearing their owner, and restores it in a deferred call.

**Tech Stack:** C++17 (Godot module), SCons, doctest, `ResourceLoader` threaded loading, `PackedScene`, `EditorPlugin`, `EditorNode3DGizmoPlugin`.

**Spec:** `docs/superpowers/specs/2026-11-15-world-streaming-design.md`

## Global Constraints

- No file outside `modules/world_streaming/` is modified (plus this `docs/` tree). If a task seems to need a core or editor change, stop and report.
- 3D only: `config.py` `can_build` returns `not env["disable_3d"]`.
- Authored content is never lost: any failure while packing or writing cells leaves the units owned by the scene root and `cells` empty, so they are saved in the level scene.
- Live scene nodes are never reparented or duplicated into the live tree by save logic. Packing works on detached copies.
- Cell states only move forward: `UNLOADED → LOADING → READY → ATTACHING → ACTIVE → DETACHING → UNLOADED` (plus `FAILED`).
- Per frame, at least one unit is processed even if it exceeds `frame_budget_ms`.
- `modules/sequencer` is the reference for module layout, registration, tests and the `apply_changes()` + deferred-restore pattern (`modules/sequencer/editor/sequence_editor_plugin.cpp:237`).
- Every source file starts with the standard Godot copyright header; headers use `#pragma once`. Every publicly registered class has a `doc_classes/<Class>.xml` and is listed in `config.py`.
- Commit messages: `World Streaming: <sentence>`.
- Build: `scons platform=windows target=editor tests=yes`. Tests: `bin\godot.windows.editor.x86_64.console.exe --test --test-case="*[WorldStreaming]*"`. One scons build at a time; never clean the build tree.
- Tests that write files use a fresh directory under `TestUtils::get_temp_path("world_streaming")` (see `tests/test_utils.h`) and never write inside the repository.
- Editor verification (Tasks 6–7): try to set up and use the godot-ai MCP tools (load them with ToolSearch, activate a session against the freshly built editor, then use editor state, screenshots, scene/node tools and project run). If the tools cannot be set up, say so and list every checklist item left unverified; never report an unchecked item as working.

## Review Focus

1. **Save interrupted or failing halfway.** After a failed write of any cell, a reload must show every unit exactly once (from the level scene), never zero times and never twice. Pinned in Task 5.
2. **`apply_changes()` not followed by a save, or called twice in a row.** Owners must be restored exactly once and no unit may end up ownerless (an ownerless node silently disappears from the next save). Pinned in Task 5.
3. **Source teleport.** A source that jumps far away while cells are LOADING or ATTACHING must not leave half-attached cells or leak loaded resources; the old cells finish their current step and then detach. Pinned in Task 4.
4. **Node leaves the tree while cells are loading.** No crash, no error spam, no leaked threaded-load requests; re-entering the tree starts clean. Pinned in Task 4.
5. **Negative coordinates and exact cell borders.** A unit at `x = -0.001` belongs to cell `-1`, one at exactly `x = cell_size` to cell `1`; the same function is used when saving and loading so a unit can never be written to one cell and expected in another. Pinned in Task 1.

## File Structure

```
modules/world_streaming/
  config.py, SCsub, register_types.h/.cpp
  streaming_grid.h/.cpp           StreamingGrid (static, pure)
  streaming_cell_data.h/.cpp      StreamingCellData
  streaming_source_3d.h/.cpp      StreamingSource3D
  streaming_world_3d.h/.cpp       StreamingWorld3D (runtime + editor_populate)
  editor/streaming_cell_packer.h/.cpp     unit -> PackedScene, owner fix-up
  editor/streaming_world_saver.h/.cpp     write cells, hide and restore units
  editor/streaming_world_editor_plugin.h/.cpp   apply_changes hook, gizmo plugin
  icons/StreamingWorld3D.svg, StreamingSource3D.svg
  tests/test_world_streaming.h
  doc_classes/*.xml
```

---

### Task 1: Scaffold and StreamingGrid

**Files:** Create `config.py`, `SCsub`, `register_types.*`, `streaming_grid.*`, `tests/test_world_streaming.h`.

**Interfaces — Produces:**

```cpp
class StreamingGrid {
public:
	struct Source { Vector2 position; real_t radius = 0; };      // position on the world node's local XZ plane
	static Vector2i cell_at(const Vector3 &p_local_position, real_t p_cell_size);   // floor(x / size), floor(z / size)
	static Rect2 cell_rect(const Vector2i &p_cell, real_t p_cell_size);
	static real_t distance_to_cell(const Vector2 &p_point, const Vector2i &p_cell, real_t p_cell_size);   // 0 inside
	static bool is_wanted(const Vector2i &p_cell, const LocalVector<Source> &p_sources, real_t p_cell_size);
	static bool is_released(const Vector2i &p_cell, const LocalVector<Source> &p_sources, real_t p_margin, real_t p_cell_size);
	// Appends the cells of p_existing that are wanted, nearest first (ties broken by x, then z, for determinism).
	static void get_wanted_cells(const PackedVector2iArray &p_existing, const LocalVector<Source> &p_sources, real_t p_cell_size, LocalVector<Vector2i> &r_cells);
};
```

Wanted: distance to any source `<= radius`. Released: distance to every source `> radius + margin`. With no sources, nothing is wanted and everything is released.

- [ ] **Step 1: Write the failing tests**

```cpp
TEST_CASE("[WorldStreaming] Cell of a position") {
	CHECK(StreamingGrid::cell_at(Vector3(0, 0, 0), 64) == Vector2i(0, 0));
	CHECK(StreamingGrid::cell_at(Vector3(63.999, 500, 0), 64) == Vector2i(0, 0));    // height ignored
	CHECK(StreamingGrid::cell_at(Vector3(64, 0, 0), 64) == Vector2i(1, 0));
	CHECK(StreamingGrid::cell_at(Vector3(-0.001, 0, -64), 64) == Vector2i(-1, -1));
	CHECK(StreamingGrid::cell_at(Vector3(-64.001, 0, 130), 64) == Vector2i(-2, 2));
}
TEST_CASE("[WorldStreaming] Distance to a cell") {
	// cell (0,0) size 64: point (32,32) -> 0 ; (74,32) -> 10 ; (-6,-8) -> 10 ; (64,64) -> 0
}
TEST_CASE("[WorldStreaming] Wanted and released") {
	// source at (32,32) radius 100, cell size 64, margin 32:
	// (0,0) wanted ; (2,0) (distance 96) wanted ; (3,0) (distance 160) not wanted and released
	// cell at distance 120: not wanted, not released (inside the margin)
	// two sources: a cell near either is wanted; released only when far from both
	// no sources: is_wanted false, is_released true
	// get_wanted_cells over {(3,0),(0,0),(2,0),(1,0)} -> (0,0),(1,0),(2,0)
}
```

- [ ] **Step 2: Build and run** — expected: compile failure.
- [ ] **Step 3: Implement** the scaffold (follow `modules/sequencer`) and `StreamingGrid`.
- [ ] **Step 4: Build and run tests** — expected: pass.
- [ ] **Step 5: Commit** `World Streaming: Add module scaffold and grid maths`.

---

### Task 2: Cell data and packing round trip

**Files:** Create `streaming_cell_data.*`, `editor/streaming_cell_packer.*`; modify `register_types.cpp`, `SCsub`, tests.

**Interfaces — Produces:**

```cpp
class StreamingCellData : public Resource {          // property: items (TypedArray<PackedScene>)
public:
	int get_item_count() const;
	void add_item(const Ref<PackedScene> &p_item);
	// Instantiates item p_index, detaches the unit from its wrapper, frees the wrapper. Null on failure.
	Node3D *instantiate_item(int p_index, PackedScene::GenEditState p_edit_state = PackedScene::GEN_EDIT_STATE_DISABLED) const;
	static String get_cell_file_name(const Vector2i &p_cell, bool p_text);   // "cell_-3_12.res" / ".tres"
};

class StreamingCellPacker {                          // TOOLS_ENABLED only
public:
	// Duplicates p_unit (Node::duplicate_from_editor), parents the copy to a detached Node3D wrapper,
	// makes the wrapper the owner of the copy and of every copied node whose original is owned by
	// p_scene_root, packs the wrapper, frees it. Null on failure.
	static Ref<PackedScene> pack_unit(const Node3D *p_unit, const Node *p_scene_root);
	static Ref<StreamingCellData> pack_cell(const LocalVector<Node3D *> &p_units, const Node *p_scene_root);
	// After instantiate_item() in the editor: sets p_owner on p_unit and on every descendant whose owner is null.
	static void adopt_unit(Node3D *p_unit, Node *p_owner);
};
```

The ownership mapping in `pack_unit` follows the copy code in `editor/docks/scene_tree_dock.cpp:767-790` (duplimap from original to copy). `adopt_unit` relies on `remove_child()` clearing owners that are no longer ancestors: nodes that were owned by the wrapper come back with a null owner, while the internals of an instanced scene keep their instance root as owner.

- [ ] **Step 1: Write the failing tests** (all `[SceneTree]`; build a "scene root" `Node3D` in the tree with units as owned children; for instances, pack a small prefab `PackedScene` and save it to the temp directory so it has a path)

```cpp
TEST_CASE("[SceneTree][WorldStreaming] File names") {
	CHECK(StreamingCellData::get_cell_file_name(Vector2i(-3, 12), false) == "cell_-3_12.res");
	CHECK(StreamingCellData::get_cell_file_name(Vector2i(0, 0), true) == "cell_0_0.tres");
}
TEST_CASE("[SceneTree][WorldStreaming] Round trip of a plain unit with children") {
	// unit: MeshInstance3D "Rock" at (10, 2, -5) with BoxMesh, child Node3D "Child" (owned by scene root),
	//       and an unowned child "Scratch".
	// pack_cell -> save to temp .res -> load -> instantiate_item(0):
	//   class MeshInstance3D, name "Rock", position Approx (10,2,-5), mesh is BoxMesh,
	//   1 child named "Child" (the unowned child is not saved), get_parent() == nullptr
	// The original unit still has its parent, its owner and both children.
}
TEST_CASE("[SceneTree][WorldStreaming] Round trip of an instanced scene") {
	// prefab: Node3D "Tree" with child MeshInstance3D "Trunk". Unit = instance of the prefab with position (1,0,1)
	// and Trunk not editable.
	// After the round trip with GEN_EDIT_STATE_INSTANCE and adopt_unit(unit, root):
	//   unit->get_scene_file_path() == prefab path ; position kept ; exactly 1 child ;
	//   unit->get_owner() == root ; Trunk->get_owner() == unit
	// Pack the round-tripped unit again and round trip once more: same results (idempotent).
}
TEST_CASE("[SceneTree][WorldStreaming] Instance with editable children keeps overrides") {
	// same prefab, set_editable_instance(unit, true), Trunk position overridden to (0,3,0), extra owned child "Nest" under Trunk.
	// After round trip + adopt_unit: Trunk position Approx (0,3,0); "Nest" exists and is owned by root;
	//   root->is_editable_instance(unit)
}
```

- [ ] **Step 2: Build and run** — expected: compile failure.
- [ ] **Step 3: Implement.** If the editable-children case cannot be made to round-trip with the wrapper approach, stop and report; do not weaken the test.
- [ ] **Step 4: Build and run tests** — expected: pass.
- [ ] **Step 5: Commit** `World Streaming: Add cell data and unit packing`.

---

### Task 3: StreamingWorld3D — loading and attaching

**Files:** Create `streaming_source_3d.*`, `streaming_world_3d.*`; modify `register_types.cpp`, tests.

**Interfaces — Produces:**

```cpp
class StreamingSource3D : public Node3D {            // properties: enabled = true, radius_override = -1.0 (< 0: use the world's)
public:
	static const LocalVector<StreamingSource3D *> &get_sources();   // every source currently in a tree
};

class StreamingWorld3D : public Node3D {
public:
	enum CellState { CELL_UNLOADED, CELL_LOADING, CELL_READY, CELL_ATTACHING, CELL_ACTIVE, CELL_DETACHING, CELL_FAILED };
	enum CellFormat { CELL_FORMAT_BINARY, CELL_FORMAT_TEXT };
	// properties: cell_size = 64.0 (min 1), load_radius = 192.0, unload_margin = 32.0, max_concurrent_loads = 2 (min 1),
	//   frame_budget_ms = 2.0 (min 0), cells_directory, cell_format = BINARY, debug_draw = false,
	//   cells (PackedVector2iArray, PROPERTY_USAGE_STORAGE)
	Vector2i get_cell_at(const Vector3 &p_global_position) const;
	String get_cell_path(const Vector2i &p_cell) const;
	CellState get_cell_state(const Vector2i &p_cell) const;
	bool is_cell_active(const Vector2i &p_cell) const;
	TypedArray<Vector2i> get_active_cells() const;
	bool is_idle() const;
	void update_streaming();          // one step; called from NOTIFICATION_INTERNAL_PROCESS, public for tests
	// signals: cell_activated(cell: Vector2i), cell_deactivated(cell: Vector2i), idle
	// load_around(): Task 4
};
```

Sources: enabled `StreamingSource3D`s sharing this node's `World3D`; if none, the viewport's current `Camera3D`; positions are converted to the node's local space. The wanted list is recomputed when any source moved more than `cell_size / 8` (local space) since the last computation, when the set of sources changed, or when `cells` / radius / cell size changed. `update_streaming()` order: refresh wanted list → poll LOADING cells (`load_threaded_get_status`) → start loads for wanted UNLOADED cells, nearest first, up to `max_concurrent_loads` → attach units of READY/ATTACHING cells, nearest first, until the budget is used (time measured with `OS::get_ticks_usec()`; at least one unit per call). Attaching = `instantiate_item(i)` then `add_child(unit, false, INTERNAL_MODE_DISABLED)`; the unit's `ObjectID` is recorded in the cell. A cell becomes ACTIVE and emits `cell_activated` when its last unit is attached; `idle` is emitted on the transition to `is_idle()`. Streaming does not run in the editor. Internal processing is enabled only while not idle or while a source can move (i.e. always in game; keep it simple: always on in game).

Test helper (in the test file): `write_test_cells(dir, cell -> unit count)` builds cells with `StreamingCellPacker` and saves them; `pump(world, predicate, timeout_ms = 5000)` calls `update_streaming()` and `OS::delay_usec(1000)` until the predicate holds, failing the test on timeout.

- [ ] **Step 1: Write the failing tests**

```cpp
TEST_CASE("[SceneTree][WorldStreaming] Cells around a source become active") {
	// cells (0,0), (1,0), (5,0), 3 units each; cell_size 64, load_radius 100; source at (32, 0, 32).
	// pump until is_idle(): (0,0) and (1,0) ACTIVE, (5,0) UNLOADED; world child count == 6;
	// "cell_activated" emitted twice; "idle" emitted once.
}
TEST_CASE("[SceneTree][WorldStreaming] Frame budget bounds attaching") {
	// one cell with 10 units, frame_budget_ms = 0. pump until state is READY or ATTACHING,
	// then each update_streaming() adds exactly 1 child; after 10 more calls the cell is ACTIVE.
}
TEST_CASE("[SceneTree][WorldStreaming] Nearest cell loads first") {
	// cells (0,0) and (2,0), max_concurrent_loads 1, source in (0,0): (0,0) leaves UNLOADED before (2,0) does.
}
TEST_CASE("[SceneTree][WorldStreaming] Missing cell file") {
	// cells lists (0,0) with no file: ERR_PRINT_OFF/ON around pump; state FAILED; a second pump prints nothing more
	// (count errors with the test error handler); is_idle() true.
}
TEST_CASE("[SceneTree][WorldStreaming] Camera fallback and source override") {
	// no StreamingSource3D, current Camera3D at cell (1,0) -> that cell activates.
	// source with radius_override 10 in the middle of (0,0), load_radius 500 -> only (0,0) wanted.
}
```

- [ ] **Step 2: Build and run** — expected: compile failure.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Build and run tests** — expected: pass.
- [ ] **Step 5: Commit** `World Streaming: Add StreamingWorld3D loading and attaching`.

---

### Task 4: Detaching, margin, load_around and teardown

**Files:** Modify `streaming_world_3d.*`, tests.

**Interfaces — Produces:**

```cpp
void load_around(const Vector3 &p_global_position, real_t p_radius = -1.0);   // < 0: load_radius
```

Behaviour:

- An ACTIVE cell that `is_released` becomes DETACHING: its units are `queue_free()`d under the remaining budget after attaching (at least one per call when nothing was attached); freed or reparented units (`ObjectID` gone, or parent no longer this node) are skipped. When empty: UNLOADED, emit `cell_deactivated`, drop the `StreamingCellData` reference.
- A cell released while LOADING, READY or ATTACHING completes its current forward step and then proceeds to DETACHING (ATTACHING finishes attaching first). A cell wanted again while DETACHING finishes, then loads again.
- `load_around` adds a temporary source at the position, then loops `update_streaming()` with an unlimited budget, waiting on threaded loads with `ResourceLoader::load_threaded_get()` (which blocks), until every existing cell wanted by that temporary source is ACTIVE or FAILED; then removes the temporary source.
- `NOTIFICATION_EXIT_TREE`: every in-flight threaded load is collected with `load_threaded_get()` and dropped, managed units are freed, all cells become UNLOADED without emitting signals. Re-entering the tree starts from scratch (FAILED is forgotten).
- `debug_draw`: an internal `MeshInstance3D` with an `ImmediateMesh`, one square per existing cell coloured by state, rebuilt only when a cell changes state.

- [ ] **Step 1: Write the failing tests**

```cpp
TEST_CASE("[SceneTree][WorldStreaming] Moving the source swaps cells") {
	// cells (0,0) and (10,0); load_radius 50, unload_margin 20. Source in (0,0): pump to idle -> (0,0) ACTIVE.
	// Move source into (10,0): pump to idle -> (10,0) ACTIVE, (0,0) UNLOADED, its units freed
	// (world child count == units of (10,0)); "cell_deactivated" emitted with (0,0).
}
TEST_CASE("[SceneTree][WorldStreaming] Margin prevents flicker") {
	// cell (0,0); load_radius 50, margin 20. Source 40 from the cell: ACTIVE. Move to 60 away: stays ACTIVE
	// after pump to idle. Move to 71 away: becomes UNLOADED.
}
TEST_CASE("[SceneTree][WorldStreaming] Teleport while loading") {
	// 6 cells of 20 units around the origin, frame_budget_ms 0. Start streaming, run 5 updates,
	// teleport the source 10000 m away, pump to idle: every cell UNLOADED, world has 0 children,
	// no cell is ATTACHING or DETACHING; "cell_activated" count == "cell_deactivated" count.
}
TEST_CASE("[SceneTree][WorldStreaming] Units freed or moved by the game") {
	// cell ACTIVE with 3 units: memdelete one, reparent another to the scene root; move the source away;
	// pump to idle without errors: cell UNLOADED, the reparented node still exists.
}
TEST_CASE("[SceneTree][WorldStreaming] load_around blocks until active") {
	// no source; load_around(center of (3,3)) returns with (3,3) ACTIVE and its units present, in one call.
}
TEST_CASE("[SceneTree][WorldStreaming] Leaving the tree mid-load") {
	// start streaming, run 2 updates, remove the world from the tree: no errors, 0 children, all UNLOADED.
	// Add it back and pump to idle: cells activate normally.
}
```

- [ ] **Step 2: Build and run** — expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Build and run the whole `[WorldStreaming]` suite** — expected: pass.
- [ ] **Step 5: Commit** `World Streaming: Add detaching, load_around and teardown`.

---

### Task 5: Editor population and save logic

**Files:** Create `editor/streaming_world_saver.*`; modify `streaming_world_3d.*` (`TOOLS_ENABLED` parts), tests.

**Interfaces — Produces:**

```cpp
// StreamingWorld3D (TOOLS_ENABLED)
void editor_populate(Node *p_scene_root);     // once per node: loads every cell in `cells` synchronously, adds the units
                                              // as children and calls StreamingCellPacker::adopt_unit(unit, p_scene_root)
bool is_editor_populated() const;
void get_units(LocalVector<Node3D *> &r_units) const;   // direct Node3D children owned by the scene root (or with no owner while hidden)

class StreamingWorldSaver {                   // TOOLS_ENABLED
public:
	// Steps 1-3 of the spec. Resolves an empty cells_directory from p_scene_path
	// ("<dir>/<basename>_cells/<node name>/"). On success `cells` lists the written cells.
	// On any failure, or when p_scene_path is empty: `cells` is cleared and an error is returned
	// (ERR_UNCONFIGURED for the empty path, which is not reported to the user).
	static Error write_cells(StreamingWorld3D *p_world, Node *p_scene_root, const String &p_scene_path);
	// Step 4: set_owner(nullptr) on every unit of p_world; records them.
	static void hide_units(StreamingWorld3D *p_world, LocalVector<ObjectID> &r_hidden);
	// Step 5: set_owner(p_scene_root) on every recorded node that still exists and has no owner. Clears the list.
	static void restore_units(LocalVector<ObjectID> &p_hidden, Node *p_scene_root);
#ifdef TESTS_ENABLED
	static bool fail_next_write;              // makes the next cell file write fail
#endif
};
```

`write_cells` details: units are grouped with `StreamingGrid::cell_at(unit->get_position(), cell_size)`; cells are written in sorted order; each file is written to `<name>.tmp` in the same directory and renamed over the final name, so a crash never leaves a truncated cell; after all cells are written, `cell_*.res` / `cell_*.tres` files in the directory that are not in the new list are deleted; nothing is deleted if any write failed.

- [ ] **Step 1: Write the failing tests** (the "level" is a `Node3D` scene root in the tree with a `StreamingWorld3D` child owned by it; the scene path is a file name in the temp directory)

```cpp
TEST_CASE("[SceneTree][WorldStreaming] Save splits units into cells and out of the level") {
	// units at (10,0,10), (20,0,20) -> cell (0,0); (70,0,10) -> (1,0); (-5,0,-5) -> (-1,-1); plus a plain Node child "Logic".
	// write_cells == OK: cells == {(-1,-1),(0,0),(1,0)} (sorted); the three files exist; no ".tmp" files remain.
	// hide_units; PackedScene level; level.pack(root); restore_units.
	// Instantiate the packed level: the world has exactly 1 child, "Logic"; `cells` has 3 entries.
	// In the live scene every unit is owned by root again and still a child of the world.
}
TEST_CASE("[SceneTree][WorldStreaming] Reload restores every unit exactly once") {
	// continue: fresh instance of the packed level added to the tree, editor_populate(new_root):
	// 4 Node3D units with the original names and positions, each owned by new_root; "Logic" present once.
	// write_cells again on the reloaded level: same `cells` list, and each cell file has the same item count as before.
}
TEST_CASE("[SceneTree][WorldStreaming] Stale cell files are removed") {
	// after the first save, free the unit in (1,0), write_cells: cell_1_0.res no longer exists; cells has 2 entries.
}
TEST_CASE("[SceneTree][WorldStreaming] A failed write loses nothing") {
	// first save OK. Move a unit, set fail_next_write, write_cells != OK (ERR_PRINT_OFF/ON): cells is empty.
	// Do NOT hide units; pack the level; instantiate it; editor_populate(new_root):
	// each of the 4 units exists exactly once (from the level scene), none duplicated from old cell files.
	// A following successful write_cells on that level restores cells and the files.
}
TEST_CASE("[SceneTree][WorldStreaming] Unsaved level and repeated hide/restore") {
	// write_cells with an empty scene path -> ERR_UNCONFIGURED, cells empty, no directory created, no error printed.
	// hide_units twice then restore_units once: every unit owned by root, none ownerless.
	// restore_units after a unit was freed: no crash.
}
```

- [ ] **Step 2: Build and run** — expected: compile failure.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Build and run tests** — expected: pass.
- [ ] **Step 5: Commit** `World Streaming: Add editor population and cell saving`.

---

### Task 6: Editor plugin, gizmo and warnings

**Files:** Create `editor/streaming_world_editor_plugin.*`, `icons/*.svg`; modify `streaming_world_3d.*`, `register_types.cpp`.

**Behaviour:**

- `StreamingWorld3D` keeps a static list of instances that are editable in the editor: `Engine::is_editor_hint()`, `is_part_of_edited_scene()`, and its owner is the edited scene root (or it is the root). On its first `NOTIFICATION_ENTER_TREE` in that state it calls `editor_populate(scene_root)`. An instance in the editor that is *not* editable (inside an instanced sub-scene) loads its cells as unowned children with `GEN_EDIT_STATE_DISABLED` so they are visible but not saved or selectable in the Scene dock.
- `StreamingWorldEditorPlugin::apply_changes()`: for each editable world, find its scene root and that root's `get_scene_file_path()`; call `write_cells` unless the scene's undo history version (`EditorUndoRedoManager::get_singleton()->get_history_undo_redo(get_history_id_for_object(root))->get_version()`) equals the version of the last successful write and `cells` is not empty; if writing succeeded or was skipped, `hide_units`. Then queue one deferred `restore_units` for everything hidden. A real write failure is reported with `EditorToaster` and `ERR_PRINT`, naming the cell and reason.
- Populating must not mark the scene as modified, and the hide/restore pair must not either.
- Gizmo (`EditorNode3DGizmoPlugin`, registered by the plugin): for the selected world, lines around every cell that has units, and a circle of `load_radius` around the node's origin.
- Configuration warnings from `get_configuration_warnings()`: non-uniform scale; local up axis not aligned with Y of its parent space (rotation about X or Z).

- [ ] **Step 1: Implement.**
- [ ] **Step 2: Build** — expected: success, no new warnings.
- [ ] **Step 3: Verify in the editor** (godot-ai tools if available), in a scratch project outside the repository:
  1. New 3D scene with a `StreamingWorld3D` and 30 mesh units spread over several cells, plus two instances of a small prefab scene, one with editable children and an override. Save: a `<scene>_cells/` directory appears with cell files; the saved `.tscn` contains none of the units (open it as text).
  2. The scene tab shows no unsaved marker after saving; the units are still in the Scene dock, selectable and editable; undo/redo still works across the save.
  3. Close and reopen the scene: all units are back exactly once, the prefab instances are still instances, the override survived.
  4. Move a unit across a cell border, save, reopen: it is in the new cell's file only.
  5. Delete all units of one cell, save: that cell file is gone.
  6. Save an unrelated resource (e.g. a material): cell files' modification times do not change.
  7. With two scenes open that each contain a world, "Save All Scenes" writes both correctly.
  8. The gizmo shows cell borders and the radius; the warning appears for a non-uniform scale.
  9. Instance the level inside another scene: its content is visible but not listed as editable nodes, and saving the outer scene does not write the inner world's units into it.
- [ ] **Step 4: Run the `[WorldStreaming]` suite** — expected: still passes.
- [ ] **Step 5: Commit** `World Streaming: Add editor plugin, grid gizmo and warnings`.

---

### Task 7: End-to-end check and class reference

**Files:** Create `doc_classes/*.xml` (`StreamingWorld3D`, `StreamingSource3D`, `StreamingCellData`); modify `config.py`.

- [ ] **Step 1: Build a sample level** in the scratch project with a script (EditorScript or a `@tool` script run once): about 2,000 units (mixed meshes with `StaticBody3D` children) over a 1 km square, `cell_size` 64, `load_radius` 192. Save it.
- [ ] **Step 2: Run it** with a free-fly camera carrying a `StreamingSource3D` and `debug_draw` on. Confirm: only cells near the camera are active; flying across the world loads ahead and unloads behind; no errors in the log. Record frame times while flying (print the worst frame of each second): compare `frame_budget_ms` 2 against 100 and report both numbers. The run with budget 2 should show clearly smaller spikes; report honestly if it does not.
- [ ] **Step 3: Check `load_around`:** teleport the camera 800 m and call `load_around` first; the destination is fully present on the next frame.
- [ ] **Step 4: Export check:** export the scratch project for Windows with the default "export all resources" mode and run it; streaming works from the PCK. Then note in the docs (Step 6) the include-filter requirement for selective export modes.
- [ ] **Step 5: Generate doc stubs** — `bin\godot.windows.editor.x86_64.console.exe --doctool .` from the repository root; keep only files under `modules/world_streaming/doc_classes/`, revert anything else it touched.
- [ ] **Step 6: Fill in** every description, member, method and signal. State: units are direct `Node3D` children; height is ignored; runtime changes to streamed nodes are not persisted; the export note; that the editor loads all cells in this version.
- [ ] **Step 7: Validate** — `python doc/tools/make_rst.py --dry-run doc/classes modules` — expected: no errors for these classes.
- [ ] **Step 8: Run the full `[WorldStreaming]`, `[Sequencer]` and (if present) `[VFX]` suites** — expected: pass.
- [ ] **Step 9: Commit** `World Streaming: Add class reference`.

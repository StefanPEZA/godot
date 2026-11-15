# World Streaming (Phase 1) — Design

Date: 2026-11-15
Status: awaiting review
Scope: sub-project 3 of 4 (sequencer — done, VFX graph — planned, world streaming, motion matching)

## Goal

Let a large 3D level be authored as one scene in the editor, stored on disk as many
small cell files, and loaded at runtime only around the player, without frame hitches.
This is the core of Unreal's World Partition and of Unity's scene streaming.

## Constraints

- Mergeable with upstream: everything lives in `modules/world_streaming`. **No file
  outside that directory is modified.** (The roadmap expected a few core hooks; none
  turned out to be necessary.)
- 3D only (`can_build` returns false with `disable_3d`).
- Guiding qualities, in order when they conflict: correctness, smoothness, simplicity,
  efficiency. For this feature correctness first means: **authored content is never
  lost**, even when a save fails halfway.

## Non-goals (Phase 1)

- Loading only part of the world in the editor (Phase 2). In Phase 1 the editor loads
  every cell, so the practical world size is what the editor can hold in one scene.
- Low-detail proxies for distant cells (HLOD) and feeding priorities to texture
  streaming (Phase 3).
- Persisting runtime changes to streamed objects: an object that is unloaded and
  loaded again comes back as authored. Games that need persistence save their own state.
- 2D, height-based (3D) grids, multiplayer-specific logic.

## Concepts

- **`StreamingWorld3D`** — a node placed in the level scene. Its direct `Node3D`
  children are the *units* of streaming: each belongs to exactly one cell, chosen by
  its position on the node's local XZ plane.
- **Cell** — a square of `cell_size` metres, identified by integer coordinates
  `(x, z) = floor(local_position.xz / cell_size)`. Height is ignored.
- **`StreamingSource3D`** — a node whose position cells are loaded around (attach it
  to the player or camera). With no source in the scene, the viewport's current
  `Camera3D` is used.
- **Persistent content** — anything outside the `StreamingWorld3D` node, and any
  direct child of it that is not a `Node3D`. It is saved in the level scene as usual
  and is always loaded.

Different object classes can stream at different distances by using several
`StreamingWorld3D` nodes (for example small props with a 32 m grid and a short radius,
buildings with a 128 m grid and a long one).

## Architecture

```
modules/world_streaming/
  streaming_cell_data.h/.cpp    StreamingCellData resource (one file per cell)
  streaming_grid.h/.cpp         pure maths: cell coordinates, distances, wanted sets
  streaming_world_3d.h/.cpp     StreamingWorld3D: runtime state machine + editor population
  streaming_source_3d.h/.cpp    StreamingSource3D
  editor/                       cell packing, save hook, grid gizmo
  tests/, doc_classes/, icons/, config.py, SCsub, register_types.*
```

| Unit | Job | Depends on |
|---|---|---|
| `StreamingGrid` | Pure functions: position → cell, cell → bounds, distance from a point to a cell, which cells to load and unload. No scene access. | core maths |
| `StreamingCellData` | The on-disk form of one cell: a list of packed units. | scene resources |
| `StreamingWorld3D` (runtime) | Tracks sources, runs each cell's state machine, spends a per-frame time budget. | grid, cell data, `ResourceLoader` |
| Editor part | Loads all cells for editing, writes them back on save, keeps them out of the level file. | all, editor |

## On-disk format

- One file per non-empty cell: `<cells_directory>/cell_<x>_<z>.res` (binary by
  default; `.tres` selectable for diff-friendly version control).
- `StreamingCellData` holds `items: Array[PackedScene]`, one per unit. Each item is a
  tiny scene whose root is a plain `Node3D` wrapper with the unit as its only child.
  The wrapper exists so that a unit which is an instance of another scene stays a
  normal instance (packing an instance as a scene *root* would turn it into an
  inherited scene). The wrapper is discarded on load.
- Packing one unit per item is what makes loading smooth: units can be instantiated
  and added one at a time under a time budget, not a whole cell in one call.
- The level scene stores, on the `StreamingWorld3D` node, the list of existing cell
  coordinates (`cells`) and the directory. File names are derived from coordinates.
- `cells_directory` defaults to `<level scene dir>/<level scene name>_cells/<node name>/`,
  filled in on first save.

Export: cell files are not dependencies of the level scene (referencing them would
load them with it). They are exported under the default "export all resources" mode;
with a selective export mode the cells directory must be added to the include filter.
At runtime a cell listed in `cells` whose file is missing is reported once as an error.

## Runtime

### Properties

`cell_size = 64.0`, `load_radius = 192.0`, `unload_margin = 32.0`,
`max_concurrent_loads = 2`, `frame_budget_ms = 2.0`, `cells_directory`,
`cell_format` (binary / text), `debug_draw = false`, `cells` (stored, hidden).

### Which cells are wanted

Distance is measured on the XZ plane from a source to the nearest point of the cell's
square (0 inside it). A cell is **wanted** when its distance to any source is
`<= load_radius`, and **released** when its distance to every source is
`> load_radius + unload_margin`. The margin prevents load/unload flicker when a source
moves back and forth across a boundary. A `StreamingSource3D` may override the radius.
The wanted set is recomputed only when a source has moved more than `cell_size / 8`
since the last computation, or sources were added or removed.

### Cell state machine

```
UNLOADED -> LOADING -> READY -> ATTACHING -> ACTIVE -> DETACHING -> UNLOADED
```

- **LOADING**: `ResourceLoader::load_threaded_request()`; at most
  `max_concurrent_loads` at once, nearest cell first.
- **READY → ATTACHING**: each frame, units are instantiated and added as children of
  the `StreamingWorld3D`, nearest cell first, until `frame_budget_ms` is used up.
- **DETACHING**: units are freed a few per frame under the same budget. Attaching has
  priority; whatever budget remains goes to detaching.
- At least one unit is processed per frame even if it alone exceeds the budget, so
  progress never stalls.
- A cell released while LOADING finishes loading and is then dropped. A cell wanted
  again while DETACHING finishes detaching and then loads again; states never run
  backwards, which keeps the machine simple and free of half-attached cells.
- A file that fails to load puts the cell in a FAILED state with one error; it is not
  retried until the node re-enters the tree.

Units are tracked by `ObjectID`. A unit the game has freed or reparented is simply
skipped when its cell detaches. Nodes the game adds under the `StreamingWorld3D` at
runtime are not managed and are left alone.

### API

- `get_cell_at(global_position) -> Vector2i`, `is_cell_active(cell) -> bool`,
  `get_active_cells() -> Array[Vector2i]`, `is_idle() -> bool` (nothing loading,
  attaching or detaching).
- `load_around(global_position, radius := -1.0)`: blocks until every cell within the
  radius is ACTIVE. For spawn points, teleports and loading screens.
- Signals: `cell_activated(cell)`, `cell_deactivated(cell)`, `idle`.

## Editor

The level is edited as one ordinary scene. Units are normal nodes in the Scene dock:
select, move, duplicate, undo and inspect them exactly as today.

### Loading a level

When a `StreamingWorld3D` that belongs to the edited scene enters the tree in the
editor for the first time, it loads every cell listed in `cells` and adds the units as
its children, owned by the edited scene root. This does not mark the scene as modified.
A `StreamingWorld3D` inside an instanced sub-scene is not editable there; its cells are
shown as non-selectable preview content.

### Saving a level

The editor calls every plugin's `apply_changes()` immediately before it serialises a
scene (`EditorNode::_save_scene`). The module's plugin uses that moment:

1. Group the units of each editable `StreamingWorld3D` by cell.
2. For each cell, duplicate each unit with the editor's own duplication
   (`Node::duplicate_from_editor`, the code behind copy/paste), put the copy under a
   detached wrapper, and pack it. Live nodes are never reparented.
3. Write the cell files, delete files of cells that no longer exist, update `cells`.
4. Clear the `owner` of every unit. The scene packer skips a node without the right
   owner together with its whole subtree, so the level file is written without them.
5. Restore the owners in a deferred call, which runs right after the synchronous save.

Steps 1–3 are skipped when the scene's undo history version has not changed since the
last successful write, so saving an unrelated resource does not rewrite the world.
Steps 4–5 always run.

A level that has never been saved has no path to derive `cells_directory` from: on that
first save the units are written into the level scene as ordinary nodes and `cells`
stays empty. The cells are split out on the next save.

**If any cell fails to pack or write**, the world falls back to that same state: step 4
is skipped, its units stay owned and are saved inside the level scene, and `cells` is
saved empty. Nothing is lost; the level file is merely large. On the next load the units
come from the level scene and the outdated cell files are ignored; the next successful
save splits the units out again and deletes leftover files. "Units in the level scene,
`cells` empty" is therefore the single, always-valid fallback state.

### Tools

- A gizmo on the selected `StreamingWorld3D` draws the borders of existing cells and
  the load radius in the 3D viewport.
- Configuration warning: a transform whose scale is non-uniform or whose up axis is not
  its local Y, which would make the XZ grid misleading.
- `debug_draw` (default off) draws each cell's square in a running game, coloured by
  state.

## Error handling

- Missing or corrupt cell file at runtime: one error naming the file; the cell is
  FAILED; everything else keeps streaming.
- Save failure: described above; the user sees an error naming the cell and the reason.
- A unit moved across a cell border in the editor simply lands in the new cell's file
  on the next save.
- Renaming the node or moving the level scene does not move `cells_directory`; the
  stored path keeps working. Changing `cells_directory` writes all cells to the new
  location on the next save; files in the old directory are left for the user to delete.

## Testing

Unit tests in `modules/world_streaming/tests/` (`--test --test-case="*[WorldStreaming]*"`):

- `StreamingGrid`: cell of a position (including negative coordinates and exact
  borders), distance to a cell, wanted and released sets with the margin, the
  recompute threshold.
- Packing round trip: plain nodes, a unit with children, a unit that is an instance of
  another scene with an overridden property, and an instance with editable children —
  each comes back with the same type, transform, properties, child count and
  instance-ness.
- Runtime in a `SceneTree` with real cell files in a temporary directory: cells within
  the radius become ACTIVE and others stay UNLOADED; moving the source activates and
  deactivates the right cells; the margin prevents flicker; the frame budget bounds the
  units attached per frame and still progresses with a budget of 0; `load_around`
  blocks until done; a missing file yields FAILED and one error; a unit freed by the
  game does not crash detaching; removing the node from the tree mid-load is clean.
- Save logic (the plugin's functions called directly): cells are written and stale
  files deleted; units are absent from the packed level scene and owned again
  afterwards; an injected write failure leaves units owned and `cells` empty, and a
  reload uses the units in the scene without duplicating them.

The editor workflow is verified manually on a sample level of about 2,000 units: open,
edit, save, reopen, run, and walk across cell borders while watching frame times.

## Later phases (separate specs)

2. Editor region loading (edit a huge world without loading all of it), per-cell dirty
   tracking, an export plugin that includes cell files automatically.
3. HLOD proxies for distant cells; streaming priorities passed to texture streaming.

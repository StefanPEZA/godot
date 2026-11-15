# VFX Graph (Phase 1) — Design

Date: 2026-11-15
Status: awaiting review
Scope: sub-project 2 of 4 (sequencer — done, VFX graph, world streaming, motion matching)

## Goal

Let an artist build a complete effect (several emitters, timing, events between them,
exposed parameters) as one asset in a node-based editor, the way Unreal's Niagara and
Unity's VFX Graph do, and play it with one node.

## What already exists, and what is actually missing

This tree already has a node graph for a *single* particle shader: `VisualShader` in
particles mode, with emitter-shape, velocity and sub-emit nodes
(`modules/visual_shader/vs_nodes/visual_shader_particle_nodes.h`). A second graph that
compiles to one particle shader would duplicate it.

What Godot lacks is the level above the shader:

| Missing | Today in Godot |
|---|---|
| One asset containing several emitters | One `GPUParticles3D` node per emitter, wired by hand |
| High-level blocks ("spawn in sphere", "colour over life", "drag") | `ParticleProcessMaterial` (fixed set) or raw maths nodes |
| Effect timeline: delays, durations, bursts, looping | Scripts or `AnimationPlayer` |
| Events between emitters (on death, on collision) | One sub-emitter path set per node |
| Named custom per-particle attributes | Anonymous `USERDATA1..6` slots |
| Parameters exposed on the effect instance | Shader uniforms set per material |

Phase 1 delivers exactly this level.

## Constraints

- Mergeable with upstream: everything lives in `modules/vfx`. **No file outside that
  directory is modified.** The renderer's particle backend is used as it is.
- 3D only (`can_build` returns false with `disable_3d`).
- Guiding qualities, in order when they conflict: correctness, smoothness, simplicity,
  efficiency.

## Non-goals (Phase 1)

- Operator nodes (maths wired into block inputs). Phase 1 blocks take constants, random
  ranges, curves, gradients and parameter bindings; a "Custom Code" block is the escape
  hatch. Operators are Phase 2.
- Renderer extensions: more than one event target per emitter, custom attributes
  readable by the draw shader, mesh / skinned mesh / SDF / depth sampling. Phase 2–3.
- 2D effects, a sequencer track, deterministic scrubbing of an effect to an arbitrary
  time.

## Architecture

```
modules/vfx/
  vfx_system.h/.cpp         VFXSystem (emitters, parameters, timeline settings)
  vfx_emitter.h/.cpp        VFXEmitter (spawn settings, block lists, output)
  vfx_block.h/.cpp          VFXBlock base + built-in blocks
  vfx_output.h/.cpp         VFXOutput + billboard / mesh / ribbon outputs
  vfx_compiler.h/.cpp       VFXEmitter -> particle shader source + attribute layout
  vfx_instance_3d.h/.cpp    VFXInstance3D node (runtime)
  editor/                   VFXEditorPlugin, graph view, block inspector
  tests/, doc_classes/, icons/, config.py, SCsub, register_types.*
```

| Unit | Job | Depends on |
|---|---|---|
| Resources (`VFXSystem`, `VFXEmitter`, `VFXBlock`, `VFXOutput`) | Pure data and validation | core, scene resources |
| `VFXCompiler` | Turns one emitter into shader source. Pure function of the emitter and the system's parameter list; no scene or renderer access | resources |
| `VFXInstance3D` | Owns one internal `GPUParticles3D` per emitter, runs the timeline, applies parameters | all of the above |
| Editor | Edits the resources through undo/redo; previews with a `VFXInstance3D` | all, editor |

Driving internal `GPUParticles3D` nodes (not `RenderingServer` directly) is deliberate:
visibility AABBs, trails, draw passes, interpolation, collision and layers then behave
exactly as users already know them, with no duplicated code.

## Data model

All `Resource`s; a system saves as one `.tres`.

`VFXSystem`
- `emitters: Array[VFXEmitter]`
- `parameters`: ordered list of `{ name: StringName, type, default }`. Types: float,
  int, bool, Vector2, Vector3, Color, Texture2D, Curve, Gradient.
- `duration: float` (0 = infinite), `loop: bool`.

`VFXEmitter`
- `emitter_name`, `enabled`, `capacity: int`, `lifetime: float`,
  `local_coords: bool`, `start_delay: float`, `duration: float` (0 = system duration).
- `spawn_mode`: **Rate** (`rate` particles per second), **Burst** (list of
  `{ time, count }`), or **Event** (spawned only by another emitter).
- `init_blocks`, `update_blocks: Array[VFXBlock]`, executed in order.
- `output: VFXOutput`.
- `event_target: int` (emitter index, -1 = none), `event_trigger`: on death, on
  collision, or every N seconds; `event_count: int`.

One spawn mode per emitter is an engine fact, not a simplification of taste: the
renderer stops continuous emission on a particle system as soon as particles are
injected into it (`ParticlesStorage::particles_emit`). An effect that needs a steady
stream and a burst uses two emitters, which is also how it reads best in the graph.

`VFXBlock` (abstract): `enabled`, plus typed properties. Each block declares which
attributes it reads and writes, and emits a code snippet for `start()` or `process()`.
Any numeric, colour or texture property can be **bound** to a system parameter by name
instead of holding a constant.

Built-in blocks in Phase 1:

| Init | Update |
|---|---|
| Position: point, sphere, box, ring, cone | Gravity / constant force |
| Velocity: direction, cone, radial | Drag |
| Lifetime (random range) | Turbulence (noise) |
| Size (random range) | Attract to point |
| Colour (constant or random from gradient) | Colour over life (gradient) |
| Rotation and angular velocity | Size over life (curve) |
| Set custom attribute | Orient along velocity |
| Custom Code | Collide: bounce, slide or kill |
| | Set custom attribute, Custom Code |

Collision and attractors use the existing `GPUParticlesCollision3D` /
`GPUParticlesAttractor3D` nodes in the scene.

`VFXOutput`: **Billboard** (texture, flipbook columns/rows/fps, blend mode, lit or
unshaded, soft-particle distance, emission multiplier), **Mesh** (mesh, material) and
**Ribbon** (trail length, sections, material). Billboard builds its own draw material;
the others take one.

### Attributes

Built-in attributes are position, velocity, colour, age, lifetime, size and rotation.
Custom attributes are named and typed (float, Vector2, Vector3, Vector4) and are packed
by the compiler into the engine's `USERDATA1..6` slots (24 floats). Exceeding 24 floats
is a compile error naming the emitter. Only colour and the four `CUSTOM` floats are
visible to the draw shader (an engine limit); the compiler reserves `CUSTOM` for age
fraction, flipbook frame and rotation.

## Compilation

`VFXCompiler::compile(emitter, parameters) -> { shader_code, errors, uniforms }`

- Output is ordinary Godot particle-shader source, kept viewable in the editor ("Show
  Generated Shader") so problems can be debugged like any other shader.
- Curves and gradients become `CurveTexture` / `GradientTexture1D` uniforms. Parameters
  become uniforms named `p_<name>`.
- Events compile to `emit_subparticle()` calls.
- Compilation is deferred and coalesced: any number of edits in a frame cause one
  recompile of the affected emitter. One `Shader` per emitter is cached on the
  `VFXSystem` and shared by every instance, so the cost of an effect is paid once per
  asset, not per instance.
- A system that fails validation or compilation keeps its last good shaders and
  reports the errors; it never produces a broken material.

Validation errors (reported per emitter, shown on the graph node): event target out of
range or itself; event target whose spawn mode is not Event; an emitter targeted by
more than one emitter; more than 24 floats of custom attributes; binding to a missing
parameter or one of the wrong type; `capacity` < 1.

## Runtime

### `VFXInstance3D : Node3D`

Properties: `system`, `autoplay`, `seed` (0 = random), `speed_scale`, `visibility_aabb`
(applies to all emitters), plus one inspector property per system parameter
(`parameters/<name>`, shown only when overridden).

Methods: `play()`, `stop(kill_particles := false)`, `restart()`, `is_playing()`,
`set_parameter(name, value)`, `get_parameter(name)`.

Signals: `finished` (all emitters past their duration and no particle alive).

Behaviour:

- On assigning a system, one internal `GPUParticles3D` is created per emitter, with a
  per-instance `ShaderMaterial` that shares the cached `Shader`. Children are rebuilt
  only when the emitter list changes; property edits update them in place.
- **Rate** emitters use `emitting` with `amount = capacity` and `amount_ratio =
  rate * lifetime / capacity`, so the rate can change (and be parameter-bound) without
  reallocating buffers. A rate that needs more than `capacity` is clamped and warned
  about once.
- **Burst** emitters call `emit_particle()` at the scheduled times.
- **Event** emitters are wired as the source's sub-emitter.
- The timeline (start delays, durations, loop, bursts) is advanced in `_process`; when
  nothing is scheduled and all emitters are steady, processing is switched off.
- `stop()` lets live particles finish; `stop(true)` clears them.
- Parameter changes write shader uniforms directly; nothing is recompiled.

Shaders are compiled when the `VFXSystem` resource is loaded, not on first play, so a
first spawn does not hitch on shader compilation.

## Editor

`VFXEditorPlugin` opens a bottom dock when a `VFXSystem` (or a `VFXInstance3D`) is
selected, built on `GraphEdit`.

- Each emitter is a column of four graph nodes — **Spawn → Initialize → Update →
  Output** — and the blocks of a context are listed inside its node, reorderable by
  drag. Event links are drawn as connections from one emitter's Update node to another
  emitter's Spawn node; dragging that connection is how an event is created.
- Selecting a block, context or emitter shows its properties in the Inspector. A
  property bound to a parameter shows the parameter name with an unbind button.
- A side panel lists system parameters (add, rename, retype, remove, reorder).
- Errors appear on the node they belong to; "Show Generated Shader" opens the source.
- Every edit is an undo/redo action.
- Preview: when a `VFXInstance3D` in the edited scene is selected it plays live in the
  3D viewport and restarts on recompile. When only the resource is open, the dock shows
  its own small preview viewport.

## Testing

Unit tests in `modules/vfx/tests/` (`--test --test-case="*[VFX]*"`):

- Validation: each error listed above is produced, and a valid system has none.
- Attribute packing: slot and component assignment for mixed types; the 24-float limit.
- Compilation: generated source for each built-in block parses as a particle shader
  with the engine's shader language; the expected uniforms exist; a bound property
  produces a `p_<name>` uniform; a disabled block emits nothing; compilation is
  deterministic (same input, same source).
- Failure keeps the last good shader.
- `VFXInstance3D` in a `SceneTree`: one child per emitter; `amount_ratio` matches the
  rate formula; sub-emitter wiring for events; burst scheduling (which bursts fire for
  a given time step, including a long frame and a loop wrap); `set_parameter` reaches
  the material; children are not rebuilt on a property edit.

Visual results are verified in the editor with three sample effects: a looping fire
(rate, colour and size over life, turbulence), an explosion (burst, drag, an event
emitter spawning sparks on death) and rain with collision splashes.

## Later phases (separate specs)

2. Operator nodes wired into block inputs.
3. Renderer extensions: multiple event targets, draw-shader attributes, mesh / SDF /
   depth sampling, GPU events.
4. Sequencer track with deterministic scrubbing; 2D.

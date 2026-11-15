# VFX Graph Operators (Phase 2) — Design

Date: 2026-11-15
Status: awaiting review
Scope: phase 2 of the VFX graph (`docs/superpowers/specs/2026-11-15-vfx-graph-design.md`)

## Goal

Let an artist drive any numeric, vector or colour block property from a small graph of
operator nodes instead of a constant or a parameter binding, as Unity's VFX Graph and
Unreal's Niagara do: "speed = 2 + noise(position) × parameter", "size = curve(age fraction) ×
random(0.5, 1.5)", "colour = gradient(length(velocity) / 10)".

## What phase 1 gives us

- Every built-in block reads its properties through one call,
  `VFXCodeBuilder::value(block, property)`, which returns a GLSL expression: a literal, or
  `p_<name>` when the property is bound to a system parameter. No block reads a numeric,
  vector or colour property any other way (textures go through `texture()`). That call is the one place where an operator graph has to plug in, and
  every block gains operator inputs without being changed.
- The compiler is a pure function of the emitter and the system's parameter list, and it is
  deterministic. A system recompiles (deferred, coalesced) on every `changed`, and a failed
  compile keeps the last good shader.
- `changed` always means a recompile. Even a parameter's default value goes through it today
  (the source comes out identical, so the `Shader` is left alone, but the compiler runs). So
  "a constant edit is only a uniform update" needs a new path. It does not come for free.

## Constraints

- Nothing outside `modules/vfx/` changes (the `docs/` tree excepted). The design needs no
  core, renderer or editor change.
- Phase 1 `.tres` files load and compile to the same behaviour. Stronger: an emitter
  without operators compiles to **byte-identical** source, pinned by a golden test
  recorded from the phase 1 compiler before any change.
- The compiler stays a pure function of the emitter and the parameter list, with
  deterministic output.
- Qualities, in order when they conflict: correctness, smoothness, simplicity, efficiency.

## Non-goals

- Renderer extensions (several event targets, draw-shader attributes, mesh/SDF/depth
  sampling), a sequencer track, 2D (phase 3–4).
- Driving the spawn settings (rate, capacity, lifetime, bursts) or output properties from
  operators. They are CPU-side or belong to the draw material, not to the particle shader.
- Operators shared between emitters, copy/paste or duplication of operator nodes, sub-graphs
  or user-defined operator functions, a texture-sampling operator, an "effect time" input.
- Turning phase 1 block constants into uniforms. They stay literals: changing them would
  change the generated source of every phase 1 file.

## Approaches considered

1. **Operators per emitter, expanded inside `value()` (chosen).** Each emitter owns a set of
   operator resources. A block property may be linked to an operator output. When a block
   asks for the property, the compiler walks the linked operators and emits their code in
   front of the block's own. Pure, deterministic, no block changes, and `duplicate_emitter`
   copies the operators with the emitter.
2. **Built on `VisualShader`.** Rejected. A `VisualShader` generates a whole shader, and
   there is no API that turns a sub-graph into an expression inside someone else's
   `start()`/`process()`. Reusing only the `VisualShaderNode` classes for their
   `generate_code()` would give us one-line maths at the price of a dependency on the
   `visual_shader` module and its port model (samplers, transforms, booleans, `INPUT` names
   that know nothing of our packed custom attributes). Its port defaults are inlined as
   literals, so every constant edit would recompile. Its node UI belongs to
   `VisualShaderEditor`, a second editor that cannot be hosted in our `GraphEdit`. The
   operators are the cheap part; everything we need around them would have to be written
   anyway.
3. **One operator graph per system, feeding any emitter.** Rejected. The compiler would
   depend on more than the emitter, operator identities would have to survive emitters
   being duplicated and removed, and a constant edit would touch several shaders. Sharing
   is rare in practice, and a parameter covers it.
4. **A text expression per property** ("`2.0 + noise(position)`"). Rejected: it is not the
   node graph that was asked for, and it would need a parser.

## Architecture

```
modules/vfx/
  vfx_operator.h/.cpp            VFXOperator base: ports, constants, input links, signals
  vfx_operators.h/.cpp           built-in operators (inputs, maths, vectors, sampling)
  vfx_block.h/.cpp               + links (property -> operator output)
  vfx_block_utils.h/.cpp         + shared noise source; hide_unless_bound() honours links
  vfx_emitter.h/.cpp             + operator map with stable ids, signal forwarding
  vfx_compiler.h/.cpp            + operator expansion inside value(), operator errors
  vfx_system.h/.cpp              + constant snapshot, operator_constant_changed, renames
  vfx_instance_3d.h/.cpp         + operator constants written as uniforms
  editor/vfx_graph_operators.h/.cpp   operator nodes and block input ports (helper)
  editor/vfx_graph.h/.cpp        + delegates to the helper, new edit operations
  editor/vfx_binding_inspector.* + "linked" state and Unlink
  tests/test_vfx_operators.h     new test file (test_vfx.h is already 6000+ lines)
  doc_classes/VFXOperator*.xml
```

| Unit | Job | Depends on |
|---|---|---|
| `VFXOperator` + built-ins | Pure data: ports, constants, links; emit their code snippet | core |
| `VFXEmitter` | Owns the operators by id; forwards their signals | operators, blocks |
| `VFXCodeBuilder` | Expands linked operators inside `value()`; checks the graph | resources |
| `VFXSystem` | Caches the constants each last-good shader reads; forwards constant edits | compiler |
| `VFXInstance3D` | Writes operator constants as material uniforms | system |
| Editor helper | Operator nodes, block input ports, their edit actions | `VFXGraph` |

## Data model

### `VFXOperator` (abstract `Resource`)

Port types: `PORT_FLOAT`, `PORT_VECTOR2`, `PORT_VECTOR3`, `PORT_VECTOR4`, `PORT_COLOR`.
Colour and Vector4 are the same GLSL `vec4`. They differ in how a constant is shown
(colour picker) and stored: a colour constant is entered in sRGB and reaches the shader
linear, through a `source_color` uniform. Values flowing through the graph are linear.

Each subclass describes its ports from its current settings:

```
struct Port {
	StringName name;
	PortType type;
	bool required = false; // No constant: must be linked.
	bool linkable = true;  // False only for the Constant operator's value: a constant, no port.
	Vector4 default_value;
};
virtual String get_operator_name() const = 0;
virtual void get_input_ports(LocalVector<Port> &r_ports) const = 0;
virtual void get_output_ports(LocalVector<Port> &r_ports) const = 0;
virtual uint32_t get_supported_stages() const;       // VFXBlock::Stage mask; both by default
virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs,
		LocalVector<String> &r_outputs) const = 0;
```

`generate()` gets one GLSL expression per input, already of the port's type (the compiler
has resolved links, conversions and constants), and returns one expression per output. It
declares locals with `VFXBlockUtils::declare()` like the blocks do.

State held by the base class:

- **Input constants**: `set_input_constant(port, Vector4)` / `get_input_constant(port)`.
  Four components are always kept, so changing the operator's type and back (an undo) loses
  nothing. They are saved as the storage-only Dictionary `constants` (port name → `Vector4`),
  and shown in the Inspector as `inputs/<port>`, typed by the port (float, vectors, colour).
  A **required** port has no constant and is not shown. An edit emits only
  `constant_changed(port)`, **never `changed`**: nothing recompiles.
- **Input links**: `set_input_link(port, operator_id, output_port)`, `clear_input_link(port)`,
  `get_input_link(port, r_id, r_output) -> bool`. Saved as the storage-only Dictionary
  `links` (port name → `[id, output port name]`). An edit emits `changed`. A linked input
  hides its constant in the Inspector; the constant stays saved.
- Any other setting (type, operation, attribute, parameter name) emits `changed`.

A port is addressed by name everywhere (links, constants, uniforms). A link to a port that
the operator's current settings do not have is an error, never a crash.

### Built-in operators

The generic ones have a `type` setting (`Float`, `Vector2`, `Vector3`, `Vector4`, `Color`)
that types their value ports; it defaults to `Float`.

| Class | Settings | Inputs (constant default) | Outputs |
|---|---|---|---|
| `VFXOperatorConstant` | type | value (0; a constant only, not linkable) | value |
| `VFXOperatorParameter` | parameter_name, parameter_type | — | value |
| `VFXOperatorAttribute` | attribute: Position, Velocity, Color, Size, Angle, Age (s), Age Fraction, Lifetime, Custom (+ custom_name, custom_type) | — | value |
| `VFXOperatorCollision` | — | — | collided (0/1), normal, depth. **Update only.** |
| `VFXOperatorTime` | — | — | time (`TIME`), delta (`DELTA`) |
| `VFXOperatorRandom` | type | min (0), max (1) | value |
| `VFXOperatorBinary` | operation: Add, Subtract, Multiply, Divide, Min, Max, Power, Modulo, Step; type | a (0), b (1) | result |
| `VFXOperatorUnary` | operation: Negate, Abs, One Minus, Saturate, Floor, Ceil, Round, Fract, Sign, Sqrt, Exp, Log, Sin, Cos, Tan; type | x (required) | result |
| `VFXOperatorMix` | type | a (0), b (1), t (0.5) | result |
| `VFXOperatorClamp` | type | x (required), min (0), max (1) | result |
| `VFXOperatorSmoothstep` | type | edge0 (0), edge1 (1), x (required) | result |
| `VFXOperatorRemap` | type | x (required), in_min (0), in_max (1), out_min (0), out_max (1) | result |
| `VFXOperatorVector` | operation: Length, Distance, Dot, Cross, Normalize; size: 2, 3, 4 (Cross is 3) | a (required), b (0) where used | result |
| `VFXOperatorCompose` | type (vectors and colour) | x, y, z, w (0; w 1) as the type has them | vector |
| `VFXOperatorSplit` | type (vectors and colour) | vector (required) | x, y, z, w as the type has them |
| `VFXOperatorSampleCurve` | curve, or parameter_name of a Curve parameter | t (0) | value |
| `VFXOperatorSampleGradient` | gradient, or parameter_name of a Gradient parameter | t (0) | color |
| `VFXOperatorNoise` | vector (bool: one value or three) | position (Vector3, required), frequency (Float, 1), offset (Vector3, 0) | value (Float or Vector3, in [-1, 1]) |

Exact semantics (pinned by tests):

- Attribute: Age is `age × lifetime` in seconds, Age Fraction the stored 0–1 age, Color the
  linear `COLOR`, Size the `size` attribute. In Initialize every value is the one the
  blocks before have written (an age of 0). A Custom attribute is declared with its type
  when read (packing as in phase 1). Reading `base_color`, `base_size` or `was_colliding` is
  an error: they belong to the over-life blocks and the compiler.
- Parameter: Float, Int (as `float()`), Vector2, Vector3 and Color parameters can be read.
  `parameter_type` (a `VFXSystem::ParameterType`) records the type the operator was set up
  with, so its output port has a type without asking the system (Int gives a Float output,
  Color a Color one). A parameter that is missing, of a type an operator cannot read, or of
  another type than `parameter_type` is an error on the operator. Curve and Gradient
  parameters are read by the sampling operators.
- Random: one value per particle, the same in Initialize and Update and wherever the
  operator is read, independent of the blocks' random sequence:
  `vfx_hash(vfx_hash(NUMBER + RANDOM_SEED) ^ salt)`, with `salt` a murmur3 hash of the
  operator's id (one more hash round per vector component). `NUMBER` is unique per spawned
  particle and the same in `start()` and `process()`.
- Divide, Log, Sqrt and Power behave as GLSL does. Normalize of a zero vector is zero.
  Remap with `in_min == in_max` gives `out_min`.
- Sample Curve/Gradient: `t` in [0, 1] spans the resource, as the over-life blocks do. The
  operator owns a `CurveTexture`/`GradientTexture1D` (HDR, as in phase 1) that follows the
  resource by itself, so editing curve points, or replacing the resource, recompiles
  nothing. `changed` is emitted only when the operator goes from having a source to having
  none or back. Gradient samples are converted from sRGB to linear (`sample_gradient()`).
  Without a curve/gradient and without a parameter: an error.
- Noise: the value noise of the Turbulence block, read at `position × frequency + offset`.
  The noise source moves from `vfx_blocks_update.cpp` to `vfx_block_utils.cpp` so both use
  one `vfx_noise` function.

### `VFXBlock`

- `links`: storage-only Dictionary property → `[operator id, output port name]`, kept in
  insertion order like `bindings`. API: `link_property(property, id, output)`,
  `unlink_property(property)`, `get_link(property, r_id, r_output) -> bool`,
  `get_links()`, `set_links()`. Each edit emits `changed` and
  `notify_property_list_changed()`.
- Linkable properties: `FLOAT`, `VECTOR2`, `VECTOR3`, `VECTOR4` and `COLOR` properties
  that are not enums. These are the numeric/vector/colour subset of what can be bound;
  textures, curves and gradients are sampled by operators instead.
- A property that is both linked and bound (only a hand-edited file can do that) reads the
  link; the binding is ignored and not validated. The editor never makes both: linking
  removes the binding, and binding removes the link, in the same undo action.
- `VFXBlockUtils::hide_unless_bound()` keeps a linked property visible too.

### `VFXEmitter`

- `operators`: Dictionary `int id → VFXOperator`, plus the storage-only `next_operator_id`.
  Ids are never reused, so a stale link can never attach to a later operator.
- `add_operator(operator, id = -1) -> int` (an explicit id is how undo puts one back; it
  must be unused), `remove_operator(id)`, `get_operator(id)`, `has_operator(id)`,
  `get_operator_ids()` (sorted). Removing an operator does not touch the links that point
  at it. The editor clears them in the same action; anywhere else they become "missing
  operator" errors.
- Forwards each operator's `changed` as its own `changed`, and its `constant_changed(port)`
  as `operator_constant_changed(id, port)`.

### `VFXSystem`

- Forwards `operator_constant_changed(emitter, id, port)` from every emitter. It does not
  emit `changed` or mark anything dirty.
- `rename_parameter()` also renames the parameter in Parameter and sampling operators,
  within the same single `changed`.
- The shader cache keeps, next to the used parameters of the last good compile, the
  **constant snapshot**: one `UsedConstant { uniform, operator id, port, PortType,
  Vector4 value }` per operator-constant uniform that shader reads, from
  `VFXCompileResult::constants`. Getter: `get_emitter_constant_snapshot(index)`.
- Validation (`validate_emitter_entries`) skips the bindings of linked properties.
  Everything about operators is checked while compiling (below), because it depends on
  the stage that reads them.

## Compilation

### Expansion

`value(block, property)` first looks for a link. If there is one, it expands the linked
operator and its inputs, depth first in port order, into locals of the current block's
scope, and returns the output expression converted to the property's type. Otherwise it
behaves exactly as in phase 1.

- An input with a link is the source operator's output, converted. An unlinked input with
  a constant is a uniform `o<id>_<port>` (`float`/`vec2`/`vec3`/`vec4`, colour with
  `source_color`), declared once per shader, in order of first use, after the parameter and
  texture uniforms. A required input without a link is an error.
- Within one `value()` call each operator is generated once, however many of its consumers
  read it (the graph is a DAG). Across calls it is generated again. Each call's code sits in
  the scope the block was writing to, which may be an inner `{ }` of the block, so sharing
  locals between calls would not be safe. The GLSL compiler removes the repetition.
- Conversions: same type, Float to any vector or colour (`vec3(x)`), and Vector4 ↔ Color.
  Anything else is a type mismatch.
- Determinism: the walk follows block order, the order of the block's `value()` calls and
  port order. Locals and uniforms are numbered and declared in that order, and map
  iteration order is never used.
- An emitter whose blocks have no links produces exactly the phase 1 source.

`VFXCodeBuilder` gains what operators need: `parameter(name, r_type)` (the `p_<name>` uniform,
marking it used), `texture_uniform(texture, hint)` (the existing `t_N` path, without a block
property), `particle_random(id, components)`, and `error()` prefixed with the operator's name.

### Errors, on the node they belong to

`VFXCompileError` gains `SOURCE_OPERATORS` with `LocalVector<int> operators` (ids in the
emitter). Each error is reported once (the same message about the same sources is not
repeated when a second consumer reaches the operator), in walk order:

| Error | Reported on |
|---|---|
| Link to an operator id the emitter does not have, or to an output port it does not have | the consumer: the block (block input) or the operator (operator input) |
| Cycle: an operator reached again while its own inputs are being expanded | every operator of the cycle (one error) |
| Type mismatch on a link | the consumer |
| Required input without a link | the operator |
| Operator not available in the stage reading it ("Collision is only available in Update; read by Velocity.speed_min in Initialize.") | the operator |
| Missing / wrong-type parameter, missing curve or gradient, reserved or conflicting custom attribute | the operator |

Only operators reachable from an enabled block are compiled and checked. A half-built chain
that nothing reads yet never blocks the shader. Any error keeps the last good shader, as in
phase 1. The compiler's last-resort shader-language check stays in place.

### Constant edits are uniform updates

`VFXCompileResult::constants` lists the operator-constant uniforms in declaration order. A
constant edit emits no `changed`, so nothing is marked dirty and nothing recompiles.
`VFXInstance3D` keeps each node's constant snapshot (taken whenever it takes the parameter
snapshot) and, on `operator_constant_changed`, writes the new value to the uniforms of the
matching emitter, operator and port, converted to the uniform's compiled type. The values
come from the live operator, or from the snapshot when the operator is gone (the last good
shader may still read it). Nothing in that path asks the system to compile, so the handler
cannot re-enter a compile. Structural edits keep the phase 1 deferred, coalesced recompile.

## Runtime

`VFXInstance3D` writes the operator constants next to the parameters: on node creation, on
shader refresh and on `operator_constant_changed`. Only values that differ are set. Two
instances share the `Shader` and hold their own `ShaderMaterial`, as before. Operator
constants are asset data, not per-instance overrides; per-instance values remain the job of
parameters (Parameter operator).

## Editor

Everything stays in the `VFXGraph` dock. The operator-specific building and edit logic
lives in a helper class (`editor/vfx_graph_operators.*`) owned by `VFXGraph`, so
`vfx_graph.cpp` (1600 lines already) does not double.

- **Block input ports.** Each block row in an Initialize/Update node gets an expand arrow.
  Below the row, one sub-row per linkable property that the Inspector shows, with an input
  port on the left: all of them while expanded, only the linked ones while collapsed. A
  link therefore always has a visible end. The expanded state is view state (kept per block
  while the dock lives) and not an undoable edit.
- **Operator nodes.** One `GraphNode` per operator, titled with its name (plus the emitter's
  name when the system has more than one emitter). The left side has the inputs, labelled
  `a = 1.5` while unlinked, `a` while linked and `x (required)` when a required input is
  missing. The right side has the outputs. Port colours follow the type. The constant
  labels update in place on `operator_constant_changed`, without a rebuild. Positions are
  saved as the operator's `_vfx_graph_position` metadata, through undo/redo when a drag
  ends, like the columns.
- **Adding.** Right-clicking the canvas opens an "Add Operator" menu grouped as Inputs, Math,
  Vector and Sampling; the operator goes to the emitter whose column is nearest the click.
  Dropping a connection dragged from an operator or block-input port onto empty canvas
  opens the same menu. The new operator belongs to that port's emitter and is connected in
  the same action.
- **Connecting.** An operator output to an operator input or a block input port sets that
  input's link, replacing any earlier one. On a block it also removes the property's
  binding. `is_node_hover_valid()` refuses a connection between emitters, one with a type
  mismatch, and one that would close a cycle, so the editor cannot make those errors. Only
  a loaded file can contain them. Dragging a link off an input disconnects it (the
  phase 1 pending-disconnect pattern).
- **Removing.** Selected operator nodes are deleted with the Delete key. One action removes
  them and every link to them, and undo puts the operators back under their ids along with
  the links.
- **Inspector.** Selecting an operator node inspects the operator: settings and `inputs/*`.
  A linked block property shows "Linked: <operator>" read-only in the Inspector, and its
  bind menu gets "Unlink" (one action).
- **Errors** of `SOURCE_OPERATORS` turn the operator node's title red, with the messages
  in a red label and tooltip; block-sourced ones show on the block row as before.
- **Every edit is one `EditorUndoRedoManager` action** through `vfx_begin_action()`: add,
  remove, connect, disconnect, link, unlink, move, setting edits and constant edits (the
  Inspector's own actions).
- The graph's rebuild signature includes operators (ids, classes, port layout, links,
  positions, errors), but not their constants.
- Bound methods for scripted checks: `add_operator(emitter, class, position) -> id`,
  `remove_operators(emitter, ids)`, `connect_operators(emitter, from, from_port, to, to_port)`,
  `disconnect_operator_input(emitter, id, port)`,
  `link_block_property(emitter, stage, block, property, from, from_port)`,
  `unlink_block_property(emitter, stage, block, property)`, `select_operator(emitter, id)`,
  `get_operator_node(emitter, id)`, `get_operator_error_text(emitter, id)`,
  `set_block_expanded(emitter, stage, block, expanded)`.

## Testing

New file `modules/vfx/tests/test_vfx_operators.h`, run by `--test-case="*[VFX]*"`.
Data, validation and compiler work is test-first.

- **Golden phase 1 source**: before anything changes, the source of a phase 1 emitter that
  uses every built-in block, a binding, an event and custom attributes is recorded into the
  test. It must stay byte-identical. A phase 1 `.tres` (no `links`, no `operators`) loads
  and compiles to it.
- **Data model**: operator ids are unique and never reused, and survive a `.tres` round trip.
  Links and constants are saved. Constants keep four components across type changes. A
  constant edit emits `constant_changed` and no `changed`; a link or setting edit emits
  `changed`. `duplicate_emitter` copies operators as new objects with their ids and links.
  `rename_parameter` renames inside operators.
- **Every operator, every operation and type, in each stage it supports**: its generated
  source parses as a particle shader with the engine's shader language
  (`VFXCompiler::validate_source`, as the phase 1 block tests do), and the expected
  expression or uniform is present.
- **Expansion**: a uniform per unlinked constant, named `o<id>_<port>`; float→vector and
  vec4↔colour conversions; a DAG node generated once per `value()` call; output is
  deterministic; Random is the same expression in Initialize and Update; a linked property
  overrides a binding.
- **Errors**, each on the right source (`SOURCE_OPERATORS` ids or the block): cycle, type
  mismatch at an operator input and at a block input, required input unconnected, missing
  operator and missing port, Collision in Initialize, missing/wrong parameter, missing
  curve, reserved attribute. An unreachable broken operator causes no error. A failing
  graph keeps the last good shader.
- **Runtime** (`VFXInstance3D` in a `SceneTree`): material uniforms get the operator
  constants. A constant edit updates every instance's material with no `changed` and no
  recompile (the `Shader` code is untouched and `shaders_changed` is not emitted). A
  removed operator's uniform keeps its snapshot value until the next good compile.
- The full `[VFX]` and `[Sequencer]` suites still pass.

Editor behaviour is checked with the godot-ai MCP tools in a scratch project outside the
repository, through the bound methods above, screenshots and undo/redo. Two sample graphs
are built there: sparks whose speed is `random × parameter` and whose colour is a gradient
of the speed, and smoke whose size follows a curve of the age fraction plus noise. Anything
that cannot be checked that way is reported as unverified.

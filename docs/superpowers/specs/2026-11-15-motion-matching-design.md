# Motion Matching (Phase 1) — Design

Date: 2026-11-15
Status: awaiting review
Scope: sub-project 4 of 4 (sequencer — done, VFX graph — phase 1 done, world streaming —
dropped, motion matching)

## Goal

Let a character's locomotion be driven by a set of animation clips and a desired
movement, with no hand-built state machine: every fraction of a second the system picks
the clip frame that best continues the current pose and best follows the desired path,
and blends to it. This is the core of Unreal's Pose Search and of the motion matching
used in most recent third-person games.

## What already exists, and what is missing

`AnimationTree` already blends clips, extracts root motion and lets a node keep
per-character state (`AnimationNodeStateMachinePlayback`). What is missing is the node
that chooses *which* frame to play, and the pre-computed data that makes the choice
cheap. Phase 1 adds exactly those two things as an ordinary animation node, so motion
matching can be mixed with everything the tree already does (upper-body layers, one-shots,
state machines).

## Constraints

- Mergeable with upstream: everything lives in `modules/motion_matching`. **No file
  outside that directory is modified.** The node subclasses `AnimationRootNode` and
  overrides the C++ virtual `_process`, the same one the built-in nodes use.
- 3D only (`can_build` returns false with `disable_3d`).
- Guiding qualities, in order when they conflict: correctness, smoothness, simplicity,
  efficiency.

## Non-goals (Phase 1)

- Inertial blending. Phase 1 cross-fades between clips with a blend stack, which is what
  Unreal's motion matching node also does by default. Inertialization is Phase 2.
- Tags and filters ("only crouch clips"), mirrored clips, per-bone weights, a search
  acceleration structure, an in-editor cost debugger. Phase 2.
- Foot locking and a control rig. The tree already has the IK modifiers
  (`TwoBoneIK3D` and others); wiring them to motion matching is Phase 3.
- Backward playback, 2D.

## Architecture

```
modules/motion_matching/
  motion_matching_database.h/.cpp      MotionMatchingDatabase: settings, baked features, search
  motion_matching_baker.h/.cpp         samples animations on a skeleton into features
  motion_matching_trajectory.h/.cpp    pure maths: predicted path from a desired velocity
  motion_matching_playback.h/.cpp      AnimationNodeMotionMatchingPlayback: blend stack, per character
  animation_node_motion_matching.h/.cpp  the node
  editor/                              Bake button and statistics in the inspector
  tests/, doc_classes/, icons/, config.py, SCsub, register_types.*
```

| Unit | Job | Depends on |
|---|---|---|
| `MotionMatchingDatabase` | Settings, the baked feature table, and the search over it. No scene access. | core |
| Baker | Turns the clips of an `AnimationMixer` and its skeleton into the feature table. | database, `Animation`, `Skeleton3D` |
| Trajectory | Pure functions: where the character will be at a future time, given its velocity now and the desired velocity. | core maths |
| Playback | The clips currently playing for one character and their blend weights. No scene access. | database |
| `AnimationNodeMotionMatching` | Each frame: advance, search when due, blend the stack into the tree. | all of the above |

## Data

### `MotionMatchingDatabase : Resource`

Settings:

- `animations: Array[StringName]` — clip names as the `AnimationTree` knows them
  (`library/name`).
- `feature_bones: PackedStringArray` — typically both feet and the hips. Each bone
  contributes a position and a velocity.
- `trajectory_times: PackedFloat32Array = [0.33, 0.67, 1.0]` — future times, in seconds.
  Each contributes a position and a facing direction on the ground plane.
- `sample_rate = 30.0` frames per second.
- `bone_position_weight = 0.5`, `bone_velocity_weight = 0.5`,
  `trajectory_position_weight = 1.0`, `trajectory_facing_weight = 1.5`.

A frame's feature vector has `6 * bones + 4 * trajectory_times` floats, bone columns
first: with two feet, hips and three trajectory times that is 30 floats.

**The character frame.** Every feature is expressed relative to the root bone's
transform at that frame; the root bone is the one named by the mixer's
`root_motion_track`. This is the same transform `AnimationMixer` removes from the pose
when it extracts root motion, so features, the visible pose and the root motion the game
receives all agree. Facing is the root's +Z axis (Godot's model front). Trajectory
features use only X and Z, so the root bone must be a ground-level bone with +Y up and
+Z forward; a rig whose root motion bone is the hips (often +X up) loses sideways travel.
The bake prints a warning, and still succeeds, when the root bone's up axis is more than
45° from the skeleton's up.

Baked data (stored, hidden):

- The feature table, one row per frame, already normalised: each column has its mean
  subtracted and is multiplied by `weight / group standard deviation`, where a group is
  one feature kind of one bone or one trajectory time. The search is then a plain
  squared distance. A facing group's deviation is at least 0.15: facing is a unit
  vector, and in a database where no clip turns its spread is tiny, which would turn a
  few degrees of sway into a large cost.
- Per clip: first row, row count, length, whether it loops, and how many leading rows
  may be searched.
- Per frame: the root's ground velocity, used to start the trajectory prediction.
- A fingerprint of everything the bake depended on that is cheap to re-check: the
  settings, the root motion track, and each clip's name, length and loop mode.

A clip loops when its loop mode is `LOOP_LINEAR`; any other mode is treated as not
looping. In a looping clip every frame may be searched and future positions wrap,
carrying the root's displacement across the loop. In a non-looping clip the frames in
the last `max(trajectory_times)` seconds are not searched, because they have no real
future.

### Baking

`bake(mixer: AnimationMixer) -> Error` reads the clips by name from the mixer, finds
the `Skeleton3D` and root bone through `root_motion_track`, and computes model-space
bone transforms from the animation tracks and the skeleton's rest pose and hierarchy.
Velocities are finite differences one sample apart.

Bake errors (each names what is wrong; the previous baked data is kept): no
`root_motion_track`; the track does not point at a bone of a `Skeleton3D`; an animation
name the mixer does not have; a feature bone the skeleton does not have; no animations,
no feature bones or no trajectory times; a trajectory time or sample rate that is not
positive; a clip shorter than two samples; no searchable frame in the whole database.

**Baking is always explicit**: the Bake button in the editor, or `bake()` from a script.
The node never bakes while the tree is processing, for two reasons: animation trees may
be processed on worker threads while databases are shared between characters, and a
bake in the middle of gameplay is a hitch. A database that is not baked, or whose
fingerprint does not match the tree it is used in, makes the node report an error in the
`AnimationTree` (as a missing animation does) and play nothing.

Known limit: the fingerprint does not cover key values. After editing keys without
changing a clip's length, press Bake.

### Search

`find_best(query, first_column, r_cost) -> frame`: a linear scan over searchable rows,
comparing columns from `first_column` on and abandoning a row as soon as its partial
distance exceeds the best so far. A database of ten minutes at 30 Hz is 18,000 rows of
30 floats; one scan is well under a tenth of a millisecond, and it runs about ten times
a second per character. An acceleration structure is left to Phase 2 on purpose.

## Runtime

### `AnimationNodeMotionMatching : AnimationRootNode`

Being a root node, it can be the tree's root, a state of a state machine, a blend space
point, or a node in a blend tree.

Properties (on the node resource): `database`, `blend_time = 0.3`,
`search_interval = 0.1`, `velocity_halflife = 0.25`, `facing_halflife = 0.15`.

Parameters (per `AnimationTree`, set by the game):

- `desired_velocity: Vector3` — where the character wants to go, in the character frame
  (`global_basis.inverse() * world_velocity` on the character node), in skeleton units
  per second. Y is ignored.
- `desired_facing: Vector3` — the direction to face, in the same frame. Zero (the
  default) means: face along `desired_velocity` when it is not zero, otherwise keep the
  current facing.
- `playback: AnimationNodeMotionMatchingPlayback` (read-only object, one per tree):
  `get_current_animation()`, `get_current_time()`, `get_last_cost()`,
  `get_desired_trajectory()` (the predicted positions, for debug drawing) and
  `request_search()` (search on the next frame, for example right after a teleport).

A non-finite `desired_velocity` or `desired_facing` is treated as zero.

### Each frame

1. **Advance** every clip in the blend stack by the frame's delta. Looping clips wrap;
   others stop at their end.
2. **Search** when `search_interval` has elapsed, when one was requested, when the stack
   is empty, or when the newest clip is within `blend_time` of its end.
   - The pose half of the query is the bone columns of the frame now playing, read
     straight from the table. With an empty stack only the trajectory columns are
     compared.
   - The trajectory half is predicted with a critically damped spring from the root
     velocity of the frame now playing towards `desired_velocity`
     (`velocity_halflife`), and from the current facing towards the desired facing
     (`facing_halflife`). The spring is what makes the search prefer a "start walking"
     clip over one already at full speed.
   - The result is ignored when it is in the clip now playing and within 0.2 s of the
     current time, so playback continues undisturbed. This rule is skipped when the
     search was forced by the end of a clip.
3. **Jump**: push the found clip and time on the blend stack.
4. **Blend** every clip of the stack into the tree with its weight.

### Blend stack

Each entry has a clip, a time and a fade that rises from 0 to 1 over `blend_time`. The
weight of an entry is its fade multiplied by `(1 - fade)` of every newer entry; the
oldest entry's fade counts as 1. The weights therefore always sum to exactly 1. Entries
hidden under a fully faded newer entry are removed. The stack holds at most four
entries; when a fifth arrives the oldest is dropped.

Root motion needs no special handling: the mixer blends the root motion of every clip
by the same weights.

### Restart and time

A seek that is not an external seek (the tree starting, or a state machine entering the
node) clears the stack and searches immediately. A change of the database's bake clears
it too. A negative delta is treated as zero. The node reports itself to the tree as
never ending.

## Editor

- The inspector of a `MotionMatchingDatabase` shows a **Bake** button and, below it,
  the state: not baked, or the number of clips, frames, features and the memory used,
  and a warning when the fingerprint does not match the tree. The button bakes against
  the `AnimationTree` open in the AnimationTree editor and reports errors in a dialog;
  it saves the database when it is a file and marks the scene unsaved when it is built
  in.
- The node appears automatically in the "add" menus of the state machine and blend
  space editors, which list every root node class. The blend tree editor's menu is a
  fixed list in engine code: there the node is added with Load or Paste, or placed in a
  state machine. Adding it to that list is a one-line engine change, left out to keep
  the fork mergeable.
- Errors of the node (no database, not baked for this tree, a clip the tree no longer
  has) appear where the tree shows a missing animation.

## Testing

Unit tests in `modules/motion_matching/tests/`
(`--test --test-case="*[MotionMatching]*"`):

- Search on a hand-made table: the nearest row wins; rows outside the searchable range
  are never returned; `first_column` restricts the comparison; the early exit returns
  the same row as a full scan.
- Trajectory: at time 0 the position is zero; for a long time it approaches
  `desired_velocity * t`; with the current velocity equal to the desired one it is
  exactly `desired_velocity * t`; the facing angle goes from 0 to the goal.
- Baking on a small skeleton with clips whose motion is known in closed form: the
  trajectory features of a straight walk equal `speed * t`; a looping clip's features
  near its end wrap; a non-looping clip's tail is not searchable; bone features are
  relative to the root; each bake error is produced; a failed bake keeps the old data;
  the fingerprint changes with each setting and matches after a re-bake.
- Blend stack: weights sum to 1 in every state; a fade completes in `blend_time`;
  hidden entries are removed; a fifth entry drops the oldest; wrap and clamp at the end.
- The node in an `AnimationTree`: with idle, walk-forward, walk-right, stop,
  start-forward and start-right clips, the desired velocity selects the matching clip
  (the start clips take the character from rest to walking speed; without them no clip
  continues the idle pose towards walking); the root motion delivered by the tree
  approaches the desired velocity; the search runs at `search_interval`, not every
  frame; a clip ending forces a jump; two trees sharing one database stay independent;
  an unbaked or mismatched database reports an error and does not crash; a restart
  clears the stack.

The feel is verified in the editor on a character with a root-motion locomotion set:
walk, run, stop, turn and strafe driven from a `CharacterBody3D` script.

## Later phases (separate specs)

2. Inertial blending, tags and filters, mirrored clips, per-bone weights, search
   acceleration, an editor view of the chosen frame and its cost.
3. Foot locking and a control rig on top of the existing IK modifiers.

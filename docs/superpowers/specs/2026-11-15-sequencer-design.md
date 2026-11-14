# Cinematic Sequencer — Design

Date: 2026-11-15
Status: awaiting review
Scope: sub-project 1 of 4 (sequencer, VFX graph, world streaming, motion matching)

## Goal

Give this fork a multi-track cinematic timeline comparable to Unreal's Sequencer and
Unity's Timeline: arrange camera cuts, animation clips, audio and events on one
timeline, scrub it in the editor, and play it at runtime or render it with Movie Maker.

## Constraints

- The fork must stay mergeable with upstream Godot. Everything lives in
  `modules/sequencer`. **No file outside that directory is modified.**
- Builds with `disable_3d=yes` (Camera3D support is compiled out, Camera2D remains).
- Guiding qualities, in this order when they conflict: correctness, smoothness,
  simplicity, efficiency.

## Non-goals (v1)

Blended camera cuts, recording gameplay into a sequence, takes, a VFX track (arrives
with the VFX graph sub-project), and editing keyframes inside the sequencer dock
(the standard Animation dock is used for that, see "Keyframed properties").

## Architecture

```
modules/sequencer/
  sequence.h/.cpp            Sequence, SequenceTrack + 5 subclasses, SequenceClip types
  sequence_player.h/.cpp     SequencePlayer node (transport + evaluation)
  sequence_mixer.h/.cpp      SequenceMixer : AnimationMixer (internal, not user-facing)
  editor/                    SequenceEditorPlugin, timeline controls, cut preview
  tests/test_sequencer.h     doctest unit tests
  doc_classes/               class reference XML
  config.py, SCsub, register_types.*
```

Three units with one job each:

| Unit | Job | Depends on |
|---|---|---|
| `Sequence` (resources) | Pure data plus time math. No scene access. | core only |
| `SequencePlayer` | Owns the clock, resolves node paths, applies an evaluated time to the scene. | `Sequence`, `SequenceMixer` |
| Editor plugin | Edits a `Sequence` through undo/redo and drives the player's `seek()`. | both, editor |

## Data model

All types are `Resource`s, so a sequence saves as one `.tres` and every clip is
inspectable in the standard Inspector.

`Sequence`
- `length: float` (seconds), `frame_rate: float` (snapping and display only; time is
  always stored in seconds as `double`).
- `tracks: Array[SequenceTrack]`, evaluated in order.

`SequenceTrack` (abstract): `name`, `enabled`, `clips`. Clips are kept sorted by start
time; this invariant is restored on every edit, never at evaluation time.

`SequenceClip` (base): `start`, `duration`.

| Track | Track properties | Clip properties |
|---|---|---|
| `SequenceCameraCutTrack` | — | `camera: NodePath` |
| `SequenceAnimationTrack` | `mixer: NodePath` (an `AnimationMixer`, normally an `AnimationPlayer`) | `animation: StringName`, `offset`, `speed`, `blend_in`, `blend_out` |
| `SequenceAudioTrack` | `player: NodePath` (`AudioStreamPlayer`, `2D` or `3D`) | `stream: AudioStream`, `offset`, `volume_db` |
| `SequenceSubSequenceTrack` | — | `sequence: Sequence`, `offset`, `speed` |
| `SequenceEventTrack` | — | keys instead of clips: `time`, `name: StringName`, `args: Array` |

All `NodePath`s are relative to the player's `root_node`, the same convention as
`AnimationPlayer`.

### Time math (pure, unit-tested)

- Clip local time: `local = offset + (t - start) * speed`.
- If the source animation loops, `local` wraps with `fposmod`; otherwise it clamps to
  the source length (holds the last frame).
- Clip weight: `min(ramp_in, ramp_out, 1)` where `ramp_in = (t - start) / blend_in`
  and `ramp_out = (start + duration - t) / blend_out`; a zero blend time means 1.
- Two overlapping clips on one animation track crossfade linearly over the overlap,
  and their weights sum to exactly 1. The overlap overrides `blend_in`/`blend_out`.
- When the total weight on a track is below 1 (a lone clip blending in or out), the
  mixer blends toward the default value (rest pose or `RESET`), exactly as
  `AnimationTree` does. No extra code is needed for this.
- More than two clips overlapping at one time is invalid; the editor prevents it and
  the resource reports a configuration warning.
- Active clip lookup is a binary search on the sorted clip array.

### Keyframed properties

There is no separate property track. Keyframes live in an ordinary `Animation` owned by
an ordinary `AnimationPlayer`, and a `SequenceAnimationTrack` plays it as a clip. The
dock's "Add Keyframe Track" action creates an `AnimationPlayer` child of the
`SequencePlayer` with one animation as long as the sequence, plus a track and a
full-length clip pointing at it. "Edit Keys" selects that `AnimationPlayer` so the
standard Animation dock opens on it.

Reason: `AnimationTrackEditor` is tied to the `AnimationPlayerEditor` singleton and
cannot be instantiated a second time without core changes. Reusing it through its normal
entry point costs nothing and keeps one keyframe editor in the engine.

## Runtime

### `SequencePlayer : Node`

Properties: `sequence`, `root_node` (default `..`), `autoplay`, `loop`, `speed_scale`,
`process_callback` (idle, physics, manual), `current_time`, `quit_on_finish`.

Methods: `play(from := -1.0)`, `pause()`, `stop()`, `seek(time, fire_events := false)`,
`advance(delta)`, `is_playing()`.

Signals: `started`, `finished`, `cut_changed(camera: Node)`,
`event(name: StringName, args: Array)`.

### Evaluation

`_evaluate(prev_time, time, seeked)` is the single code path for playback, scrubbing and
seeking. Per frame, in this fixed order:

1. **Animation tracks.** For each track, push one weighted instance per active clip into
   that track's `SequenceMixer`, then advance the mixer. Bone and property values are
   therefore final before step 2.
2. **Camera cuts.** Find the active cut clip and call `make_current()` on its camera if
   it differs from the current cut. Because step 1 already ran, the new camera is in its
   animated pose on the very frame of the cut (no one-frame pop).
3. **Audio.** Start a clip's stream at its local time when the clip becomes active, stop
   it when it ends. During continuous playback the stream is left alone; it is re-seeked
   only when `seeked` is true or drift exceeds 50 ms. This avoids audible crackle.
4. **Sub-sequences.** Recurse with the mapped time and the same root node.
5. **Events.** Emit `event` for keys in `(prev_time, time]`. On a seek, events fire only
   if `fire_events` is true. On loop wrap, the two ranges are processed in order.

`current_time` accumulates in `double`. At the end: clamp to `length`, evaluate the last
frame, emit `finished` (or wrap when `loop` is set).

### `SequenceMixer : AnimationMixer` (internal)

One instance per distinct `mixer` path used by animation tracks, added as an internal
child of the player with manual callback mode. It mirrors the source mixer's
`root_node` and animation libraries (shared references, re-mirrored on the source's
`animation_list_changed`). It overrides `_blend_pre_process()` to call the public
`make_animation_instance()` with the time and weight computed by the track, which is the
same mechanism `AnimationPlayer` and `AnimationTree` use.

While the sequence is playing, each source mixer has `active` set to false so it does
not fight the sequence; the previous value is restored on `stop()` and on `finished`.

### State restoration

`stop()` restores the camera that was current before playback, stops the sequence's
audio and re-activates source mixers. Animated property values are left as they are at
runtime (same as `AnimationPlayer`). In the editor they are restored, see below.

### Sub-sequences

A cut track in the parent wins over cut tracks in sub-sequences when both have an
active clip. Assigning a sequence that would create a cycle is rejected with an error
at assignment time; evaluation additionally stops at depth 8.

### Caching

Node paths are resolved once into `ObjectID`s and re-resolved when the sequence emits
`changed`, when `root_node` changes, or when a cached object is gone. Evaluation
allocates nothing per frame.

## Error handling

- Unresolved node path, missing animation name, wrong node type: the clip is skipped,
  one warning is printed per clip per bind (not per frame), and the node shows a
  configuration warning in the editor.
- Null `sequence`: `play()` is a no-op with an error.
- Invalid values (negative duration, zero speed) are clamped in the setters.

## Editor

`SequenceEditorPlugin` adds a "Sequencer" bottom-panel dock that edits the selected
`SequencePlayer`.

- Left: track list (add, remove, reorder, rename, enable).
- Right: time ruler, clip lanes and playhead. Clips can be created, moved, trimmed,
  split and deleted, snapping to `frame_rate` and to neighbouring clip edges.
- Selecting a clip shows it in the Inspector (clips are resources).
- Every edit goes through `EditorUndoRedoManager`.
- Transport: play, pause, stop, loop; dragging the playhead calls `seek()`.
- Scrubbing evaluates in the edited scene. A values backup
  (`AnimationMixer::make_backup()` / `restore()`) is taken when preview starts and
  restored when the dock is closed, another node is selected, or the scene is saved, so
  previewing never dirties the scene. Audio plays only during playback, not while
  dragging. Events do not fire in the editor.
- Cut preview: a small panel in the dock containing a `SubViewport` that shares the
  edited scene's world and a camera that copies the active cut camera's transform and
  projection each frame. This needs no changes to the 3D editor viewport.

## Movie Maker

No special support is required: Movie Maker already fixes the frame step, and the player
is deterministic for a given time. `quit_on_finish` ends the run when the sequence ends.

## Testing

Unit tests in `modules/sequencer/tests/test_sequencer.h`, run with
`--test --test-case="[Sequencer]*"`:

- Clip local time: offset, speed, clamping, looping source.
- Weights: blend-in, blend-out, crossfade sums to 1, zero blend times.
- Active clip lookup at boundaries (start inclusive, end exclusive).
- Sorted-clip invariant after insert, move and trim.
- Sub-sequence time mapping and cycle rejection.
- Events: fire once on forward play, across a loop wrap, not on a plain seek, and on a
  seek with `fire_events`.
- `SequencePlayer` in a `SceneTree`: an animated property reaches the expected value at
  a given time; the cut camera becomes current on the right frame; `stop()` restores the
  previous camera and mixer `active` state.

Editor behaviour is verified manually with a sample scene (two cameras, one animated
character, one audio clip, one nested sequence).

## Follow-ups (not in this spec)

1. Blended camera cuts.
2. VFX track, once the VFX graph exists.
3. Recording and takes.

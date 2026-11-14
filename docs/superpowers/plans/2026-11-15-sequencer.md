# Cinematic Sequencer Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a multi-track cinematic timeline (camera cuts, animation clips, audio, sub-sequences, events) as the self-contained engine module `modules/sequencer`.

**Architecture:** `Sequence` resources hold pure data and time math. A `SequencePlayer` node owns the clock and applies an evaluated time to the scene; animation blending is delegated to an internal `AnimationMixer` subclass that feeds weighted instances through the engine's existing `make_animation_instance()`. An editor dock edits the resource through undo/redo and drives the player's `seek()`.

**Tech Stack:** C++17 (Godot module), SCons, doctest (`tests/test_macros.h`), Godot editor APIs (`EditorPlugin`, `EditorDock`, `EditorUndoRedoManager`).

**Spec:** `docs/superpowers/specs/2026-11-15-sequencer-design.md`

## Global Constraints

- No file outside `modules/sequencer/` is modified (plus this `docs/` tree). If a task seems to need a core change, stop and report instead.
- Must build with `disable_3d=yes`: every `Camera3D` / `AudioStreamPlayer3D` / `SubViewport`-with-`World3D` use is inside `#ifndef _3D_DISABLED`.
- Time is stored in seconds as `double`. `frame_rate` is used for snapping and display only.
- All `NodePath`s in a sequence are relative to `SequencePlayer.root_node` (default `..`).
- Evaluation allocates nothing per frame; clip arrays stay sorted by `start` (restored on edit, never at evaluation).
- Every source file starts with the standard Godot copyright header (copy from `modules/gridmap/grid_map.h`); headers use `#pragma once`.
- Every class registered with `GDREGISTER_CLASS` has a `doc_classes/<Class>.xml` and is listed in `config.py` `get_doc_classes()`.
- Commit messages: `Sequencer: <sentence>`.
- Build: `scons platform=windows target=editor tests=yes`. Tests: `bin\godot.windows.editor.x86_64.console.exe --test --test-case="*[Sequencer]*"`.

- Editor verification (Tasks 7 and 8): try to set up and use the godot-ai MCP tools (load them with ToolSearch, activate a session against the freshly built editor, then use editor state, screenshots, scene/node tools and project run) to carry out the manual checklists. If the tools cannot be set up, say so and list every checklist item left unverified; never report an unchecked item as working.

## Review Focus

1. **Last frame.** A clip that ends exactly at `Sequence.length` must still be evaluated on the final frame (end-exclusive lookup would drop it). Pinned in Task 5.
2. **Player leaves the tree mid-playback.** Source mixers' `active` flag and the previous camera must be restored, as if `stop()` was called. Pinned in Task 6.
3. **Target node freed or sequence edited while playing.** A stale cached `ObjectID` or a removed clip must be skipped and re-bound, never dereferenced. Pinned in Task 6.
4. **Long frame.** One `advance()` that jumps over a whole short clip and several event keys must fire every crossed event once, in time order. Pinned in Task 5.
5. **One `Sequence` resource played by two `SequencePlayer`s at once.** No playback state may live in the resource. Pinned in Task 5.

## File Structure

```
modules/sequencer/
  config.py, SCsub, register_types.h/.cpp
  sequence_clip.h/.cpp        SequenceClip + 4 clip subclasses, clip time math
  sequence_track.h/.cpp       SequenceTrack + 5 track subclasses, lookup, weights, edit ops
  sequence.h/.cpp             Sequence (track list, snapping, cycle check)
  sequence_mixer.h/.cpp       SequenceMixer (internal)
  sequence_player.h/.cpp      SequencePlayer
  editor/sequence_editor_plugin.h/.cpp   plugin + SequenceEditor dock
  editor/sequence_timeline.h/.cpp        ruler, lanes, playhead, clip drag/trim/split
  editor/sequence_cut_preview.h/.cpp     cut preview panel
  icons/Sequence.svg, SequencePlayer.svg
  tests/test_sequencer.h
  doc_classes/*.xml
```

---

### Task 1: Module scaffold and data model

**Files:**
- Create: `config.py`, `SCsub`, `register_types.h/.cpp`, `sequence_clip.h/.cpp`, `sequence_track.h/.cpp`, `sequence.h/.cpp`, `tests/test_sequencer.h` (all under `modules/sequencer/`)

**Interfaces — Produces:**

```cpp
class SequenceClip : public Resource {            // properties: start (>=0), duration (>=0.001)
	double get_start() const;  void set_start(double);
	double get_duration() const;  void set_duration(double);
	double get_end() const;                        // start + duration
};
class SequenceCameraCutClip : public SequenceClip { NodePath camera; };
class SequenceAnimationClip : public SequenceClip {
	StringName animation; double offset = 0; double speed = 1 /* min 0.001 */; double blend_in = 0; double blend_out = 0;
};
class SequenceAudioClip : public SequenceClip { Ref<AudioStream> stream; double offset = 0; float volume_db = 0; };
class SequenceSubSequenceClip : public SequenceClip { Ref<Sequence> sequence; double offset = 0; double speed = 1; };

class SequenceTrack : public Resource {           // abstract; properties: track_name, enabled, clips
	int add_clip(const Ref<SequenceClip> &p_clip); // returns sorted index, -1 if rejected by type
	void remove_clip(int p_index);
	int get_clip_count() const;
	Ref<SequenceClip> get_clip(int p_index) const;
protected:
	virtual bool _accepts_clip(const Ref<SequenceClip> &p_clip) const = 0;
};
class SequenceCameraCutTrack, SequenceAnimationTrack /* NodePath mixer */,
      SequenceAudioTrack /* NodePath player */, SequenceSubSequenceTrack : public SequenceTrack;
class SequenceEventTrack : public SequenceTrack { // accepts no clips; stores keys sorted by time
	int add_key(double p_time, const StringName &p_name, const Array &p_args = Array());
	void remove_key(int p_index);
	int get_key_count() const;
	double get_key_time(int) const; StringName get_key_name(int) const; Array get_key_args(int) const;
};
class Sequence : public Resource {                // properties: length = 10.0, frame_rate = 30.0, tracks
	void add_track(const Ref<SequenceTrack> &p_track, int p_position = -1);
	void remove_track(int p_index);  void move_track(int p_from, int p_to);
	int get_track_count() const;  Ref<SequenceTrack> get_track(int p_index) const;
};
```

Change propagation: a clip setter calls `emit_changed()`; the owning track listens, re-sorts its clips, and emits `changed`; `Sequence` forwards track `changed`. Setters clamp invalid values (spec "Error handling"). Register classes at `MODULE_INITIALIZATION_LEVEL_SCENE` (`SequenceTrack` and `SequenceClip` with `GDREGISTER_ABSTRACT_CLASS` / `GDREGISTER_CLASS` respectively); follow `modules/gridmap/register_types.cpp` and `SCsub`. `config.py` `can_build` returns `True`.

- [ ] **Step 1: Write the failing tests** in `tests/test_sequencer.h` (namespace `TestSequencer`, include `tests/test_macros.h`):

```cpp
TEST_CASE("[Sequencer] Clips stay sorted by start") {
	Ref<SequenceCameraCutTrack> track; track.instantiate();
	Ref<SequenceCameraCutClip> a, b; a.instantiate(); b.instantiate();
	a->set_start(5.0); b->set_start(2.0);
	CHECK(track->add_clip(a) == 0);
	CHECK(track->add_clip(b) == 0);
	CHECK(track->get_clip(0) == b);
	b->set_start(9.0);                       // edit re-sorts
	CHECK(track->get_clip(0) == a);
}
TEST_CASE("[Sequencer] Track rejects a clip of the wrong type") {
	Ref<SequenceCameraCutTrack> track; track.instantiate();
	Ref<SequenceAudioClip> clip; clip.instantiate();
	ERR_PRINT_OFF; CHECK(track->add_clip(clip) == -1); ERR_PRINT_ON;
	CHECK(track->get_clip_count() == 0);
}
TEST_CASE("[Sequencer] Setters clamp invalid values") {
	Ref<SequenceAnimationClip> clip; clip.instantiate();
	clip->set_duration(-1.0); CHECK(clip->get_duration() == doctest::Approx(0.001));
	clip->set_speed(0.0);     CHECK(clip->get_speed() == doctest::Approx(0.001));
	clip->set_start(-3.0);    CHECK(clip->get_start() == 0.0);
}
TEST_CASE("[Sequencer] Event keys are sorted and sequence forwards changed") {
	Ref<SequenceEventTrack> track; track.instantiate();
	track->add_key(2.0, "b"); CHECK(track->add_key(1.0, "a") == 0);
	CHECK(track->get_key_name(0) == StringName("a"));
	Ref<Sequence> seq; seq.instantiate(); seq->add_track(track);
	SIGNAL_WATCH(seq.ptr(), "changed");
	track->add_key(3.0, "c");
	SIGNAL_CHECK("changed", { {} });
	SIGNAL_UNWATCH(seq.ptr(), "changed");
}
```

- [ ] **Step 2: Build and run** — expected: compile failure (types undefined).
- [ ] **Step 3: Implement the scaffold and the classes above.**
- [ ] **Step 4: Build and run tests** — expected: the 4 cases pass.
- [ ] **Step 5: Commit** `Sequencer: Add module scaffold and sequence data model`.

---

### Task 2: Time math, lookup and edit operations

**Files:** Modify `sequence_clip.*`, `sequence_track.*`, `sequence.*`, `tests/test_sequencer.h`.

**Interfaces — Produces:**

```cpp
// SequenceAnimationClip
double get_local_time(double p_time, double p_source_length, bool p_source_loops) const;
// SequenceAudioClip, SequenceSubSequenceClip (sub-sequence multiplies by speed, audio does not)
double get_local_time(double p_time) const;
// SequenceTrack
int find_clip_at(double p_time) const;        // binary search; start inclusive, end exclusive; -1 if none.
                                              // With overlap, returns the later-starting clip.
bool can_place_clip(int p_ignore_index, double p_start, double p_duration) const;
Ref<SequenceClip> split_clip(int p_index, double p_time);   // returns the new right half, null if p_time is not strictly inside
// SequenceAnimationTrack
struct ActiveClip { int index = -1; real_t weight = 0; };
int get_active_clips(double p_time, ActiveClip r_active[2]) const;   // returns 0, 1 or 2
// SequenceEventTrack
void get_keys_in_range(double p_from_exclusive, double p_to_inclusive, LocalVector<int> &r_keys) const;
// Sequence
double snap_time(double p_time) const;        // Math::round(t * frame_rate) / frame_rate
bool has_cycle() const;                       // DFS through SequenceSubSequenceClip::sequence
```

Rules (from the spec): `local = offset + (t - start) * speed`; loop wraps with `Math::fposmod`, otherwise clamp to `[0, source_length]`. Lone clip weight = `min(ramp_in, ramp_out, 1)` with a zero blend time meaning 1. Two overlapping clips: later clip weight = `(t - later.start) / overlap`, earlier = `1 - that`. `can_place_clip`: animation tracks allow at most two clips at any instant and no clip fully containing another; every other track type allows no overlap. `split_clip` duplicates the clip, and for clips with `offset`/`speed` sets the right half's `offset` so playback is unchanged.

- [ ] **Step 1: Write the failing tests**

```cpp
TEST_CASE("[Sequencer] Animation clip local time") {
	Ref<SequenceAnimationClip> c; c.instantiate();
	c->set_start(2.0); c->set_duration(4.0); c->set_offset(0.5); c->set_speed(2.0);
	CHECK(c->get_local_time(3.0, 10.0, false) == doctest::Approx(2.5));
	CHECK(c->get_local_time(5.9, 3.0, false) == doctest::Approx(3.0));   // clamped
	CHECK(c->get_local_time(5.0, 3.0, true) == doctest::Approx(0.5));    // 6.5 wrapped by 3
}
TEST_CASE("[Sequencer] Lookup boundaries") {
	// one clip start=1 duration=2
	CHECK(track->find_clip_at(0.999) == -1);
	CHECK(track->find_clip_at(1.0) == 0);
	CHECK(track->find_clip_at(2.999) == 0);
	CHECK(track->find_clip_at(3.0) == -1);
}
TEST_CASE("[Sequencer] Blend weights") {
	// lone clip start=0 duration=4 blend_in=1 blend_out=2
	// t=0.5 -> 0.5 ; t=2 -> 1 ; t=3 -> 0.5
	// clips A[0,4) and B[3,7): at t=3.25 -> A 0.75, B 0.25; sum == 1 at t = 3, 3.5, 3.999
	// zero blend times -> weight 1 at t=start
}
TEST_CASE("[Sequencer] Placement and split") {
	// cut track: clip [0,2); can_place_clip(-1, 1, 2) == false; can_place_clip(-1, 2, 1) == true
	// animation track: [0,4) and [3,7) present; can_place_clip(-1, 3.5, 1) == false (third overlap)
	// split animation clip start=2 duration=4 offset=1 speed=2 at t=3:
	//   left duration 1; right start 3, duration 3, offset 3
	// split at t == start or t == end returns null
}
TEST_CASE("[Sequencer] Event range, snapping, cycles") {
	// keys at 1, 2, 3: range (1, 3] -> indices {1, 2}; range (3, 3] -> {}
	// frame_rate 30: snap_time(0.049) == Approx(1.0 / 30.0)
	// A contains sub-sequence clip -> B, B -> A: A->has_cycle() ; self-reference also true; A -> B only: false
}
```

Write each commented case out as `CHECK`s with the listed values.

- [ ] **Step 2: Build and run** — expected: compile failure.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Build and run tests** — expected: pass.
- [ ] **Step 5: Commit** `Sequencer: Add clip time math, lookup and edit operations`.

---

### Task 3: SequenceMixer

**Files:** Create `sequence_mixer.h/.cpp`; modify `register_types.cpp` (`GDREGISTER_INTERNAL_CLASS(SequenceMixer)`), tests.

**Interfaces**
- Consumes: `AnimationMixer` (`scene/animation/animation_mixer.h`): public `make_animation_instance(name, PlaybackInfo)`, protected virtual `_blend_pre_process()`, `advance()`, `set_callback_mode_process(ANIMATION_CALLBACK_MODE_PROCESS_MANUAL)`. Read `AnimationPlayer::_blend_playback_data` in `scene/animation/animation_player.cpp` for how `PlaybackInfo` is filled.
- Produces:

```cpp
class SequenceMixer : public AnimationMixer {
public:
	void set_source(AnimationMixer *p_source);   // mirror libraries (same names, shared refs) and root node; null clears
	AnimationMixer *get_source() const;
	void clear_instances();
	void push_instance(const StringName &p_animation, double p_time, double p_delta, real_t p_weight, bool p_seeked);
	void apply();                                // advance(0.0); instances are consumed by _blend_pre_process
protected:
	virtual bool _blend_pre_process(double p_delta, int p_track_count, const AHashMap<NodePath, int> &p_track_map) override;
};
```

`set_source` sets this mixer's `root_node` to the path from this mixer to the node the source's `root_node` resolves to, and re-mirrors on the source's `animation_list_changed`. `_blend_pre_process` fills `PlaybackInfo{ time, delta, start = 0, end = animation length, seeked, is_external_seeking = seeked, weight }` per pushed instance and returns false when there are none. Instances live in a `LocalVector` that is cleared, not freed.

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("[SceneTree][Sequencer] Mixer blends two instances by weight") {
	// Node2D "target" under root; AnimationPlayer "ap" under root with root_node "..";
	// library "" with animations "a" and "b", each one value track "target:position:x",
	// length 1, linear, a: 0 -> 100, b: constant 200.
	// SequenceMixer under root, set_source(ap).
	// push_instance("a", 0.5, 0, 1.0, true); apply();            -> position.x == Approx(50)
	// push "a" at 0.5 weight 0.25 and "b" at 0 weight 0.75; apply -> position.x == Approx(162.5)
	// apply() with no instances leaves position.x unchanged.
}
```

- [ ] **Step 2: Build and run** — expected: compile failure.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Build and run tests** — expected: pass.
- [ ] **Step 5: Commit** `Sequencer: Add internal SequenceMixer for weighted clip blending`.

---

### Task 4: SequencePlayer transport

**Files:** Create `sequence_player.h/.cpp`; modify `register_types.cpp`, tests.

**Interfaces — Produces:**

```cpp
class SequencePlayer : public Node {
public:
	enum ProcessCallback { PROCESS_CALLBACK_IDLE, PROCESS_CALLBACK_PHYSICS, PROCESS_CALLBACK_MANUAL };
	// properties: sequence, root_node = NodePath(".."), autoplay = false, loop = false,
	//             speed_scale = 1.0 (clamped >= 0), process_callback = IDLE, current_time, quit_on_finish = false
	void play(double p_from = -1.0);    // -1: resume from current_time; restarts from 0 if at the end
	void pause();
	void stop();                        // current_time = 0, restores state (Task 6)
	void seek(double p_time, bool p_fire_events = false);   // clamped to [0, length]
	void advance(double p_delta);       // the only place time moves; used by IDLE/PHYSICS notifications too
	bool is_playing() const;
	// signals: started, finished, cut_changed(camera: Node), event(name: StringName, args: Array)
protected:
	void _evaluate(double p_prev_time, double p_time, bool p_seeked, bool p_fire_events);  // empty until Task 5
};
```

`set_sequence` rejects a sequence whose `has_cycle()` is true (error, keeps the old value). `play()` with a null sequence is an error and a no-op. On reaching `length`: evaluate the final frame, then wrap if `loop`, else stop the clock, emit `finished`, and call `get_tree()->quit()` if `quit_on_finish`. Events and `finished` are emitted only when `!Engine::get_singleton()->is_editor_hint()`.

- [ ] **Step 1: Write the failing tests**

```cpp
TEST_CASE("[SceneTree][Sequencer] Transport") {
	// sequence length 2, player MANUAL, added to root
	// play(); advance(0.5) -> current_time 0.5, is_playing
	// pause(); advance(0.5) -> still 0.5
	// play(); advance(5.0) -> current_time 2.0, !is_playing, "finished" emitted once
	// loop = true; play(0); advance(2.5) -> current_time Approx(0.5), still playing, no "finished"
	// seek(99) -> 2.0 ; seek(-1) -> 0.0
	// speed_scale = 2; play(0); advance(0.25) -> 0.5
	// stop() -> current_time 0, !is_playing
}
TEST_CASE("[SceneTree][Sequencer] Rejects null and cyclic sequences") {
	// play() without sequence: ERR_PRINT_OFF/ON, !is_playing
	// set_sequence(cyclic): get_sequence() stays null
}
```

- [ ] **Step 2: Build and run** — expected: compile failure.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Build and run tests** — expected: pass.
- [ ] **Step 5: Commit** `Sequencer: Add SequencePlayer transport`.

---

### Task 5: Evaluation — animation, events, sub-sequences

**Files:** Modify `sequence_player.*`, tests.

**Interfaces**
- Consumes: Task 2 lookup functions, Task 3 `SequenceMixer`.
- Produces (private to the player, used by Task 6):

```cpp
struct TrackBinding { ObjectID target; SequenceMixer *mixer = nullptr; int last_clip = -1; bool warned = false; };
void _rebind();   // resolves every NodePath to an ObjectID; one SequenceMixer per distinct source mixer,
                  // added with add_child(mixer, false, INTERNAL_MODE_BACK)
void _evaluate_sequence(const Ref<Sequence> &p_sequence, double p_prev, double p_time, bool p_seeked, bool p_fire_events, int p_depth);
```

`_rebind()` runs lazily when a dirty flag is set by: sequence `changed`, `set_sequence`, `set_root_node`, entering the tree, or a cached `ObjectID` failing to resolve. Bindings are keyed by track `ObjectID` so sub-sequence tracks get their own. Order inside `_evaluate`: clear all mixers' instances → push instances for every animation track (including those in sub-sequences) → `apply()` each mixer → (Task 6: cuts, audio) → events. Evaluation time for lookups is `MIN(p_time, length - CMP_EPSILON)` so the final frame still finds a clip ending at `length`. Sub-sequence recursion stops at depth 8. On loop wrap, call the event pass for `(prev, length]` then `[0, time]` (a key at exactly 0 fires on wrap and on `play(0)`).

- [ ] **Step 1: Write the failing tests**

```cpp
TEST_CASE("[SceneTree][Sequencer] Animation clip drives a property") {
	// scene as in Task 3; sequence length 4; animation track mixer "ap";
	// clip animation "a" start 1 duration 1.  Player MANUAL under root.
	// seek(1.5) -> target.position.x == Approx(50)
	// play(1.0); advance(0.25) -> Approx(25)
}
TEST_CASE("[SceneTree][Sequencer] Clip ending at sequence length is applied on the last frame") {
	// sequence length 2; clip "a" start 1 duration 1; play(0); advance(10) -> position.x == Approx(100)
}
TEST_CASE("[SceneTree][Sequencer] Events fire once, in order") {
	// keys: 0.5 "a", 1.0 "b", 1.5 "c"; length 2. Collect emitted names via SIGNAL_WATCH on "event".
	// play(0); advance(0.6); advance(0.6) -> a, b
	// one long frame: play(0); advance(1.9) -> a, b, c in that order
	// seek(1.9) from 0 -> nothing ; seek(0); seek(1.9, true) -> a, b, c
	// loop = true; play(1.2); advance(1.0) -> c, then nothing until 0.5 is crossed
}
TEST_CASE("[SceneTree][Sequencer] Sub-sequence time mapping") {
	// child sequence: clip "a" start 0 duration 1. parent: sub-sequence clip start 2 duration 1 speed 0.5 offset 0.
	// seek(3.0 - 0.01) on parent -> child time ~0.495 -> position.x == Approx(49.5).epsilon(0.02)
}
TEST_CASE("[SceneTree][Sequencer] Two players share one sequence") {
	// two targets/APs/players using the same Sequence resource; seek(1.25) on one, seek(1.75) on the other
	// -> 25 and 75 respectively
}
```

- [ ] **Step 2: Build and run** — expected: FAIL (property unchanged, no events).
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Build and run tests** — expected: pass.
- [ ] **Step 5: Commit** `Sequencer: Evaluate animation, event and sub-sequence tracks`.

---

### Task 6: Camera cuts, audio, state restoration, warnings

**Files:** Modify `sequence_player.*`, tests.

**Behaviour to implement (spec "Runtime" steps 2–3, "State restoration", "Error handling"):**

- Cuts: after mixers are applied, find the active cut clip (parent sequence's cut track wins over sub-sequences'). If its camera differs from the last cut, call `make_current()` (`Camera2D`, and `Camera3D` under `#ifndef _3D_DISABLED`) and emit `cut_changed`. In a gap, keep the last camera.
- On the first cut after `play()`, remember the viewport's current camera (`Viewport::get_camera_2d()` / `get_camera_3d()`); `stop()` and `finished` make it current again.
- While playing, every source mixer has `set_active(false)`; its previous value is restored on `stop()`, on `finished`, and on `NOTIFICATION_EXIT_TREE` (which calls the same internal `_restore_state()`).
- Audio: when a clip becomes active set `stream`, `volume_db` and `play(local_time)`; when it ends, `stop()`. Re-seek only if `p_seeked` or `|get_playback_position() - local_time| > 0.05`. In the editor, audio starts only while `is_playing()`. `pause()` sets `stream_paused`.
- A target that fails to resolve or has the wrong type: skip the clip, `WARN_PRINT` once per bind (`TrackBinding::warned`), and report through `get_configuration_warnings()`.

- [ ] **Step 1: Write the failing tests**

```cpp
TEST_CASE("[SceneTree][Sequencer] Camera cuts") {
	// Camera2D cam_a, cam_b, cam_prev under root; cam_prev->make_current().
	// cut clips: cam_a [0,1), cam_b [1,2); length 3.
	// play(0); advance(0.1) -> cam_a->is_current(); "cut_changed" emitted once
	// advance(1.0) -> cam_b->is_current()
	// advance(1.0) (gap at 2.1) -> cam_b still current, no extra signal
	// stop() -> cam_prev->is_current()
}
TEST_CASE("[SceneTree][Sequencer] Source mixer is suspended and restored") {
	// ap active = true. play() -> !ap->is_active(); stop() -> ap->is_active()
	// play(); root->remove_child(player) -> ap->is_active()
}
TEST_CASE("[SceneTree][Sequencer] Missing or freed targets are skipped") {
	// animation track with mixer path "does_not_exist": seek(1.5) inside ERR_PRINT_OFF/ON does not crash;
	//   get_configuration_warnings().size() == 1
	// valid setup: play(); memdelete(target); advance(0.1) -> no crash
	// valid setup: play(); track->remove_clip(0); advance(0.1) -> no crash
}
```

- [ ] **Step 2: Build and run** — expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Build and run the whole `[Sequencer]` suite** — expected: pass.
- [ ] **Step 5: Build with `disable_3d=yes`** (`scons platform=windows target=editor disable_3d=yes module_sequencer_enabled=yes`) — expected: links.
- [ ] **Step 6: Commit** `Sequencer: Add camera cuts, audio clips and state restoration`.

---

### Task 7: Editor dock — tracks and timeline

**Files:** Create `editor/sequence_editor_plugin.h/.cpp`, `editor/sequence_timeline.h/.cpp`, `icons/Sequence.svg`, `icons/SequencePlayer.svg`; modify `register_types.cpp`, `SCsub` (add `editor/*.cpp` when `env.editor_build`).

**Interfaces**
- Consumes: Task 2 `can_place_clip`, `split_clip`, `snap_time`; `SequencePlayer::seek/play/pause/stop`.
- Produces:

```cpp
class SequenceTimeline : public Control {      // ruler + lanes + playhead; emits "playhead_moved"(double), "clip_selected"(Ref<SequenceClip>)
	void set_sequence(const Ref<Sequence> &p_sequence);
	void set_playhead(double p_time);
};
class SequenceEditor : public EditorDock {     // follows modules/gridmap/editor/grid_map_editor_plugin.cpp:1732-1734
	void edit(SequencePlayer *p_player);        // null hides the content
};
class SequenceEditorPlugin : public EditorPlugin {   // handles(): Object is SequencePlayer; edit()/make_visible() forward to the dock
};
```

Dock: default slot `EditorDock::DOCK_SLOT_BOTTOM`, title "Sequencer". Left column: track list with add (menu of the 5 track types), remove, move up/down, rename, enable. Right: `SequenceTimeline`. Clip operations: create (double-click empty lane), move, trim either edge, split at playhead (`S`), delete (`Delete`); moves and trims snap with `Sequence::snap_time` and to neighbouring clip edges within 8 px, and are refused when `can_place_clip` is false. Event keys are drawn as diamonds and can be added, moved and deleted. Selecting a clip calls `EditorInterface::get_singleton()->inspect_object()` on it. Every mutation is one `EditorUndoRedoManager` action with do/undo methods on the resource. Transport buttons: play, pause, stop, loop toggle; time shown as seconds and frame number. If the player has no `Sequence`, show a "Create Sequence" button.

- [ ] **Step 1: Implement the plugin, dock and timeline.**
- [ ] **Step 2: Build** — expected: success, no new warnings.
- [ ] **Step 3: Verify in the editor.** Launch `bin\godot.windows.editor.x86_64.exe`, new scene with a `SequencePlayer`, and confirm: dock appears on selection and hides on deselect; each track type can be added; a clip can be created, moved, trimmed, split and deleted; overlapping placement on a cut track is refused; Ctrl+Z / Ctrl+Shift+Z reverse each of those; the clip shows in the Inspector; saving and reopening the scene keeps everything.
- [ ] **Step 4: Run the `[Sequencer]` suite** — expected: still passes.
- [ ] **Step 5: Commit** `Sequencer: Add editor dock with track list and clip timeline`.

---

### Task 8: Editor preview — scrubbing, cut preview, keyframe tracks

**Files:** Create `editor/sequence_cut_preview.h/.cpp`; modify `editor/sequence_editor_plugin.*`.

**Behaviour:**

- Dragging the playhead calls `player->seek(time)`; play/pause/stop drive the player in the edited scene (the dock calls `player->advance(delta)` from its own `NOTIFICATION_PROCESS`, so the scene's player needs no `@tool` processing).
- Preview backup: on the first seek or play, call `make_backup()` on every `SequenceMixer` of the player and store the returned `Ref<AnimatedValuesBackup>`s; restore them and call the player's `_restore_state()` when the dock is hidden, another node is edited, playback is stopped, or on `EditorNode`'s `scene_saved` pre-save (`EditorPlugin::apply_changes()`), so preview never dirties the scene. `make_backup()`/`restore()` are public on `AnimationMixer` (`scene/animation/animation_mixer.h:471-472`).
- `SequenceCutPreview : SubViewportContainer`: a `SubViewport` with `set_world_3d()` / `set_world_2d()` taken from the edited scene root's viewport, plus an internal `Camera3D` (or `Camera2D`) that copies the active cut camera's global transform, projection, fov/size, near and far every frame. Hidden when the sequence has no cut track. The 3D part is inside `#ifndef _3D_DISABLED`.
- "Add Keyframe Track": one undo action that adds an `AnimationPlayer` child named `Keys` to the `SequencePlayer` (owner = edited scene root, `root_node` = path to the player's `root_node` target), with an animation `keys` of the sequence's length in its default library, and a `SequenceAnimationTrack` (`mixer` = path to it) with one clip `keys` spanning the sequence.
- "Edit Keys" on an animation track: `set_assigned_animation()` on the track's `AnimationPlayer` and select it through `EditorInterface::get_singleton()->edit_node()`, which opens the standard Animation dock.

- [ ] **Step 1: Implement.**
- [ ] **Step 2: Build** — expected: success.
- [ ] **Step 3: Verify in the editor** with a scene containing two `Camera3D`s, a character with an `AnimationPlayer`, an `AudioStreamPlayer` and a nested sequence: scrubbing poses the character and the cut preview switches cameras on the cut frame; playing in the dock plays audio, dragging does not; after closing the dock the scene is unmodified (no `(*)` on the tab) and the character is back in its original pose; "Add Keyframe Track" then "Edit Keys" opens the Animation dock on `keys`, and keys added there play back in the sequence; undo removes the keyframe track and its `AnimationPlayer`.
- [ ] **Step 4: Verify at runtime:** run the scene with `autoplay` on — cuts, animation and audio play; `finished` fires; with `quit_on_finish` and `--write-movie out.avi` the run exits by itself and the file plays.
- [ ] **Step 5: Commit** `Sequencer: Add scrub preview, cut preview and keyframe tracks`.

---

### Task 9: Class reference

**Files:** Create `doc_classes/*.xml` for every public class (`Sequence`, `SequenceTrack` and its 5 subclasses, `SequenceClip` and its 4 subclasses, `SequencePlayer`); modify `config.py` `get_doc_classes()`.

- [ ] **Step 1: Generate stubs** — run `bin\godot.windows.editor.x86_64.console.exe --doctool .` from the repository root. Expected: new XML files appear only under `modules/sequencer/doc_classes/`; revert any other file it touches.
- [ ] **Step 2: Fill in** every `brief_description`, `description`, member, method and signal. State the units (seconds), that paths are relative to `root_node`, that source mixers are deactivated during playback, and that events do not fire on `seek()` unless `fire_events` is true.
- [ ] **Step 3: Validate** — `python doc/tools/make_rst.py --dry-run doc/classes modules` — expected: no errors for sequencer classes.
- [ ] **Step 4: Run the full `[Sequencer]` suite once more** — expected: pass.
- [ ] **Step 5: Commit** `Sequencer: Add class reference`.

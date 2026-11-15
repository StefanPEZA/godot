# Motion Matching (Phase 1) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add `modules/motion_matching`: an animation node that, several times a second, picks the clip frame that best continues the current pose and follows a desired velocity, and cross-fades to it.

**Architecture:** `MotionMatchingDatabase` holds settings and a baked, normalised feature table and searches it with a linear scan. A baker fills the table from an `AnimationMixer`'s clips and skeleton. `AnimationNodeMotionMatching` is an ordinary `AnimationRootNode`; its per-character state (a blend stack) lives in an `AnimationNodeMotionMatchingPlayback` tree parameter, exactly as `AnimationNodeStateMachinePlayback` does.

**Tech Stack:** C++17 (Godot module), SCons, doctest, `AnimationTree` / `AnimationMixer`, `Skeleton3D`, `EditorInspectorPlugin`.

**Spec:** `docs/superpowers/specs/2026-11-15-motion-matching-design.md`

## Global Constraints

- No file outside `modules/motion_matching/` is modified (plus this `docs/` tree). If a task seems to need a core, scene or editor change, stop and report.
- 3D only: `config.py` `can_build` returns `not env["disable_3d"]`.
- `modules/sequencer` is the reference for module layout, registration, tests and editor plugin patterns in this fork; copy its conventions. `scene/animation/animation_blend_tree.cpp` (`AnimationNodeAnimation`) and `scene/animation/animation_node_state_machine.cpp` (the `playback` parameter) are the references for animation node code.
- Every source file starts with the standard Godot copyright header; headers use `#pragma once`.
- Every class registered with `GDREGISTER_CLASS` has a `doc_classes/<Class>.xml` and is listed in `config.py`.
- The node never bakes and never writes to the database while the tree is processing. All per-character state lives in the playback object; the node resource and the database are shared between trees and are read-only during `_process`.
- `_process` with `p_test_only == true` changes nothing.
- A failed bake never replaces the previous baked data.
- Commit messages: `Motion Matching: <sentence>`.
- Build: `scons platform=windows target=editor tests=yes`. Tests: `bin\godot.windows.editor.x86_64.console.exe --test --test-case="*[MotionMatching]*"`. One scons build at a time; never clean the build tree.
- Editor verification (Task 6): try to set up and use the godot-ai MCP tools (load them with ToolSearch, activate a session against the freshly built editor, then use editor state, screenshots, scene/node tools and project run). If the tools cannot be set up, say so and list every checklist item left unverified; never report an unchecked item as working.

## Review Focus

1. **Two characters sharing one node resource and one database.** Different desired velocities must give different clips; nothing leaks between trees. Pinned in Task 5.
2. **A long frame and a zero frame.** A delta of 1 s (longer than `blend_time`, `search_interval` and a clip's remaining time) leaves a valid stack with weights summing to 1 and times inside their clips; a delta of 0 changes no time and divides by nothing. Pinned in Tasks 4 and 5.
3. **Re-baking while a tree is playing** (the normal editor workflow). The stack is cleared on the next frame; no entry refers to a clip index that no longer exists. Pinned in Task 5.
4. **A clip removed or renamed in the tree after the bake.** The node reports an error in the tree and blends nothing; it does not crash or blend a missing animation. Pinned in Task 5.
5. **Degenerate input.** A feature that never varies (zero standard deviation), a non-finite `desired_velocity`, and zero desired velocity with no idle clip must all produce finite costs and a valid choice. Pinned in Tasks 2, 3 and 5.

## File Structure

```
modules/motion_matching/
  config.py, SCsub, register_types.h/.cpp
  motion_matching_database.h/.cpp        settings, baked table, layout, search, fingerprint check
  motion_matching_baker.h/.cpp           MotionMatchingBaker: sampling and normalisation
  motion_matching_trajectory.h/.cpp      MotionMatchingTrajectory: spring prediction
  motion_matching_playback.h/.cpp        AnimationNodeMotionMatchingPlayback: blend stack
  animation_node_motion_matching.h/.cpp  AnimationNodeMotionMatching
  editor/motion_matching_editor_plugin.h/.cpp   plugin + database inspector (Bake, statistics)
  icons/AnimationNodeMotionMatching.svg, MotionMatchingDatabase.svg
  tests/test_motion_matching.h
  doc_classes/*.xml
```

---

### Task 1: Scaffold, database settings, layout and search

**Files:** Create `config.py`, `SCsub`, `register_types.*`, `motion_matching_database.*`, `tests/test_motion_matching.h`.

**Interfaces — Produces:**

```cpp
class MotionMatchingDatabase : public Resource {
public:
	struct Clip {
		StringName name;
		int first_frame = 0;
		int frame_count = 0;
		int searchable_count = 0; // Leading frames that find_best() may return.
		double length = 0.0;
		bool loop = false;
	};
	struct BakedData {
		LocalVector<float> features; // frame_count * feature_count, normalised.
		LocalVector<float> offset; // Per column mean.
		LocalVector<float> scale; // Per column weight / group standard deviation.
		LocalVector<Clip> clips;
		LocalVector<Vector2> root_velocities; // Per frame, (x, z) in the character frame.
		uint32_t fingerprint = 0;
	};

	// Settings; each setter emits `changed`. Defaults are the spec's.
	// animations (Array[StringName]), feature_bones, trajectory_times, sample_rate,
	// bone_position_weight, bone_velocity_weight, trajectory_position_weight, trajectory_facing_weight.

	int get_bone_column_count() const; // 6 * feature_bones.size()
	int get_feature_count() const; // bone columns + 4 * trajectory_times.size()

	bool is_baked() const;
	void set_baked(const BakedData &p_data); // Increments the bake version, emits `changed`.
	void clear_baked();
	uint32_t get_bake_version() const;
	uint32_t get_fingerprint() const;

	int get_frame_count() const;
	int get_clip_count() const;
	const Clip &get_clip(int p_clip) const;
	int get_frame_clip(int p_frame) const;
	double get_frame_time(int p_frame) const; // (p_frame - first_frame) / sample_rate
	int get_frame_at(int p_clip, double p_time) const; // Nearest sample; wraps a looping clip, clamps others.
	Vector2 get_frame_root_velocity(int p_frame) const;
	const float *get_frame_row(int p_frame) const; // Normalised.
	PackedFloat32Array get_frame_features(int p_frame) const; // De-normalised (bound to script).
	void normalize_query(float *r_query) const; // In place, get_feature_count() floats.
	int find_best(const float *p_query, int p_first_column, float *r_cost = nullptr) const; // -1 when not baked.
};
```

Column layout: bone `i` position at `6*i .. 6*i+2`, velocity at `6*i+3 .. 6*i+5`; with `B = get_bone_column_count()`, trajectory time `j` position `(x, z)` at `B + 4*j`, facing `(x, z)` at `B + 4*j + 2`.

Baked data is saved through one hidden storage-only property `_baked` (a `Dictionary` of packed arrays); settings are ordinary properties.

- [ ] **Step 1: Scaffold.** `config.py` (`can_build`, `get_doc_classes`, `get_doc_path`), `SCsub` and `register_types.*` modelled on `modules/sequencer`. Register `MotionMatchingDatabase`. Build once to confirm the module compiles and the class exists.

- [ ] **Step 2: Write the failing tests** in `tests/test_motion_matching.h` (namespace `TestMotionMatching`):

```cpp
TEST_CASE("[MotionMatching] Database layout") {
	// 3 feature bones, 3 trajectory times.
	CHECK(db->get_bone_column_count() == 18);
	CHECK(db->get_feature_count() == 30);
	CHECK_FALSE(db->is_baked());
	CHECK(db->find_best(query, 0) == -1);
}

TEST_CASE("[MotionMatching] Search") {
	// make_table(): 1 bone, 1 trajectory time (10 columns); two clips of 4 frames each,
	// clip 0 looping (searchable 4), clip 1 not looping (searchable 2); offset 0, scale 1;
	// row r holds the value r in every column.
	CHECK(db->find_best(row_of(2.2f), 0, &cost) == 2);
	CHECK(cost == doctest::Approx(10 * 0.2f * 0.2f));
	CHECK(db->find_best(row_of(7.0f), 0) == 5); // Rows 6 and 7 are not searchable.
	// first_column: `mixed` is 1 in the 6 bone columns and 3 in the 4 trajectory columns.
	// Full distance to row r is 6 (r - 1)^2 + 4 (r - 3)^2: 16, 10, 24 for rows 1, 2, 3.
	CHECK(db->find_best(mixed, 0) == 2);
	CHECK(db->find_best(mixed, 6) == 3);
	CHECK(db->find_best(row_of(1.5f), 0) == 1); // Rows 1 and 2 are equally far: the lowest frame wins.
	// The early exit must not change the answer.
	// 200 rows of seeded pseudo-random values, 50 random queries: find_best == brute_force_reference.
}

TEST_CASE("[MotionMatching] Frame lookup") {
	CHECK(db->get_frame_clip(5) == 1);
	CHECK(db->get_frame_time(5) == doctest::Approx(1.0 / 30.0));
	CHECK(db->get_frame_at(0, 5.0 / 30.0) == 1); // Looping clip of 4 frames wraps.
	CHECK(db->get_frame_at(1, 99.0) == 7); // Non-looping clamps to the last frame.
	CHECK(db->get_bake_version() == version_before_set_baked + 1);
}

TEST_CASE("[MotionMatching] Baked data survives save and load") {
	// ResourceSaver::save to TestUtils::get_temp_path("mm_db.tres"), load it back:
	// same frame count, clips, fingerprint and get_frame_features(3).
}
```

- [ ] **Step 3: Run the tests; they fail to compile or fail.**
- [ ] **Step 4: Implement** the settings, layout, `set_baked`, lookups, `_baked` storage and `find_best`. `find_best` scans each clip's first `searchable_count` rows, accumulates squared differences from `p_first_column`, abandons a row once the partial sum is not below the best, and keeps the lowest frame on a tie.
- [ ] **Step 5: Run the tests; they pass.**
- [ ] **Step 6: Commit** `Motion Matching: Add the module, the database and its search`.

---

### Task 2: Baking

**Files:** Create `motion_matching_baker.*`. Modify `motion_matching_database.*`, tests.

**Interfaces — Consumes:** `MotionMatchingDatabase::BakedData`, `set_baked`, settings, column layout.

**Produces:**

```cpp
class MotionMatchingBaker {
public:
	// Fills r_data and returns OK, or returns FAILED with one message per problem in r_errors.
	static Error bake(const MotionMatchingDatabase &p_database, AnimationMixer *p_mixer, MotionMatchingDatabase::BakedData &r_data, PackedStringArray &r_errors);
	static uint32_t compute_fingerprint(const MotionMatchingDatabase &p_database, const AnimationMixer *p_mixer);
};

// On MotionMatchingDatabase (bound to script):
Error bake(AnimationMixer *p_mixer); // Calls the baker; on success set_baked(), on failure keeps the old data.
PackedStringArray get_bake_errors() const; // Of the last bake() call.
bool matches(const AnimationMixer *p_mixer) const; // is_baked() && fingerprint == compute_fingerprint().
```

Rules the implementation must follow (from the spec, made exact):

- Skeleton and root bone: `root_motion_track` is `<skeleton path>:<bone>`. The skeleton is `mixer->get_node(mixer->get_root_node())->get_node(<skeleton path>)`. The track path of any bone is `<skeleton path>:<bone name>`, looked up with `Animation::find_track` for position, rotation and scale; a missing track uses that component of the bone's rest.
- Model transform of a bone at a time: the product of local transforms from its topmost ancestor down, sampled with `try_position_track_interpolate` and its rotation and scale siblings.
- Frames: a looping clip (`LOOP_LINEAR`) has `max(1, round(length * sample_rate))` frames; any other clip has `floor(length * sample_rate) + 1`. Frame `i` is at time `i / sample_rate`.
- `R(t)` is the root bone's model transform. Past the end of a looping clip it continues: `R(t) = D^k * R(t - k * length)` with `D = R(length) * R(0)^-1`. Past the end of a non-looping clip it holds `R(length)`.
- Bone position: `p(t) = R(t)^-1 * model_origin(bone, t)`. Bone velocity: `(p(t + dt) - p(t)) / dt`, `dt = 1 / sample_rate`; `p` wraps in a looping clip; the last frame of a non-looping clip uses `(p(t) - p(t - dt)) / dt`.
- Trajectory `j`: `T = R(t)^-1 * R(t + trajectory_times[j])`; position `(T.origin.x, T.origin.z)`; facing is `(T.basis.z.x, T.basis.z.z)` normalised, or `(0, 1)` when shorter than `1e-5`.
- Root velocity: the `(x, z)` origin of `R(t)^-1 * R(t + dt)` divided by `dt`.
- `searchable_count`: all frames of a looping clip; for others the frames with `time <= length - max(trajectory_times)`, compared with a tolerance of `1e-6`.
- A clip is "shorter than two samples" when `length * sample_rate < 1`.
- Normalisation: `offset` is the column mean over all frames. A group is the 3 position columns of one bone, the 3 velocity columns of one bone, the 2 position columns of one trajectory time, or its 2 facing columns. The group's standard deviation is the square root of the mean of its columns' variances; below `1e-5` it counts as 1 (amended 2026-11-16: a facing group's deviation is `max(deviation, 0.15)` instead, see the spec). `scale = group weight / group standard deviation`. Stored value: `(raw - offset) * scale`.
- Fingerprint: a hash of `sample_rate`, the four weights, `feature_bones`, `trajectory_times`, the root motion track as a string, and for each animation its name, length and loop mode, in order.
- Errors: exactly the list in the spec's Baking section, each message naming the offending animation, bone or value.

- [ ] **Step 1: Write a test fixture** `make_character()` in the test file, used by Tasks 2 and 5. It builds, under a `Node3D` added to the test `SceneTree`: a `Skeleton3D` named `Skeleton` with bones `Root`, `Hips` (child of `Root`, rest origin `(0, 1, 0)`), `FootL` and `FootR` (children of `Hips`, rest origins `(0.2, -1, 0)` and `(-0.2, -1, 0)`); and an `AnimationTree` with `root_motion_track = "Skeleton:Root"` and one library holding these clips, keyed at 30 Hz (see `tests/scene/test_animation_blend_tree.cpp` for how a tree gets animations and is advanced in tests):

| Clip | Loop | Length | Root position | Other tracks |
|---|---|---|---|---|
| `idle` | linear | 1.0 | none (stays at rest) | none |
| `walk_fwd` | linear | 1.0 | `(0, 0, 1.5 t)` | `FootL` z = `0.3 sin(2πt)`, `FootR` z = `-0.3 sin(2πt)` (offsets added to rest) |
| `walk_right` | linear | 1.0 | `(1.5 t, 0, 0)` | `FootL` x = rest + `0.3 sin(2πt)`, `FootR` x = rest − `0.3 sin(2πt)` |
| `stop` | none | 1.5 | `(0, 0, 1.5 t − 0.5 t²)` | none |
| `start_fwd` | none | 1.5 | `(0, 0, d(t))` | `FootL` z = `0.3 min(t, 1) sin(2πt)`, `FootR` z = `-0.3 min(t, 1) sin(2πt)` |
| `start_right` | none | 1.5 | `(d(t), 0, 0)` | `FootL` x = rest + `0.3 min(t, 1) sin(2πt)`, `FootR` x = rest − `0.3 min(t, 1) sin(2πt)` |

`d(t) = 0.75 t²` for `t <= 1`, then `0.75 + 1.5 (t − 1)`: the start clips accelerate from rest to the walk speed in one second and walk for half a second more.

The database fixture of this task uses the first four clips, `feature_bones = [FootL, FootR, Hips]` and the default trajectory times. Task 5's database uses all six.

(Amended 2026-11-15 after Task 2's bake measured the normalisation: the original fixture (a hip bob in idle only, no start clip) stays idle when asked to walk and stays in walk_fwd when asked to go right, and no fixture without a start clip passed. The pose weights' defaults were lowered from 1.0 to 0.5 at the same time. A Python model of the bake, search and node, which reproduces the baked rows exactly, showed that this fixture with the default pose weights of 0.5 passes every Task 5 scenario.)

- [ ] **Step 2: Write the failing tests:**

```cpp
TEST_CASE("[MotionMatching][SceneTree] Bake: frames and clips") {
	CHECK(db->bake(tree) == OK);
	CHECK(db->get_clip_count() == 4);
	CHECK(db->get_clip(1).frame_count == 30); // walk_fwd, looping.
	CHECK(db->get_clip(1).searchable_count == 30);
	CHECK(db->get_clip(3).frame_count == 46); // stop: floor(1.5 * 30) + 1.
	CHECK(db->get_clip(3).searchable_count == 16); // Times 0 .. 0.5 s.
	CHECK(db->matches(tree));
}

TEST_CASE("[MotionMatching][SceneTree] Bake: features") {
	// f = get_frame_features(frame of walk_fwd at t = 0.5), B = 18.
	CHECK(f[B + 0] == doctest::Approx(0.0)); // Trajectory 0 x.
	CHECK(f[B + 1] == doctest::Approx(1.5 * 0.33).epsilon(0.01)); // Trajectory 0 z.
	CHECK(f[B + 9] == doctest::Approx(1.5 * 1.0).epsilon(0.01)); // Trajectory 2 z: wraps the loop, keeps moving.
	CHECK(f[B + 2] == doctest::Approx(0.0)); // Facing x.
	CHECK(f[B + 3] == doctest::Approx(1.0)); // Facing z.
	CHECK(db->get_frame_root_velocity(frame).y == doctest::Approx(1.5).epsilon(0.01));
	// Bone features are relative to the root: FootL position z is 0.3 sin(2πt) with no 1.5 t term,
	// and its y is 0 (hips rest 1 + foot rest -1); Hips position is (0, 1, 0).
	// walk_right: trajectory 0 is (1.5 * 0.33, 0), root velocity (1.5, 0).
	// stop at t = 0: trajectory 2 z == 1.5 * 1.0 - 0.5 == 1.0.
	// idle: every trajectory position is 0.
	// A database with only "idle" (every trajectory and foot column constant, so zero standard deviation)
	// bakes OK and every value of every get_frame_row() is finite.
}

TEST_CASE("[MotionMatching][SceneTree] Bake: errors keep the old data") {
	// After a good bake, each of these makes bake() return FAILED with a message containing the quoted text,
	// and leaves get_frame_count(), get_fingerprint() and get_bake_version() unchanged:
	// root_motion_track empty; root_motion_track "Skeleton:Nope"; root_motion_track pointing at a non-skeleton;
	// animations containing "missing"; feature_bones containing "Tail"; empty animations; empty feature_bones;
	// empty trajectory_times; trajectory_times containing 0; sample_rate 0;
	// only the clip "stop" with trajectory_times = [2.0] (no searchable frame);
	// a clip of length 0.01 (shorter than two samples).
}

TEST_CASE("[MotionMatching][SceneTree] Fingerprint") {
	// After a good bake matches(tree) is true. It becomes false after changing, one at a time:
	// sample_rate, each weight, feature_bones, trajectory_times, animations, the tree's root_motion_track,
	// a clip's length, a clip's loop mode. A re-bake makes it true again.
	// A second tree built by make_character() matches too (same names, lengths and track).
}
```

- [ ] **Step 3: Run; fail.**
- [ ] **Step 4: Implement** the baker and the three database methods.
- [ ] **Step 5: Run; pass.**
- [ ] **Step 6: Commit** `Motion Matching: Bake features from an AnimationMixer`.

---

### Task 3: Trajectory prediction

**Files:** Create `motion_matching_trajectory.*`. Modify tests.

**Interfaces — Produces:**

```cpp
class MotionMatchingTrajectory {
public:
	// Displacement after p_time of a point moving at p_velocity whose velocity is pulled to p_desired_velocity.
	static Vector2 predict_position(const Vector2 &p_velocity, const Vector2 &p_desired_velocity, float p_halflife, float p_time);
	// Angle after p_time when turning from 0 towards p_goal_angle.
	static float predict_angle(float p_goal_angle, float p_halflife, float p_time);
	// Writes 4 floats per time (position x, z, facing x, z) in the character frame. Vectors are (x, z).
	static void build(const Vector2 &p_velocity, const Vector2 &p_desired_velocity, const Vector2 &p_desired_facing, float p_velocity_halflife, float p_facing_halflife, const PackedFloat32Array &p_times, float *r_out);
};
```

Maths, with `y = 2 ln 2 / max(halflife, 1e-4)`, `d = velocity - desired`:

- `predict_position = desired * t + d * ((2 / y) * (1 - exp(-y t)) - t * exp(-y t))`
- `predict_angle = goal * (1 - (1 + y t) * exp(-y t))`
- `build`: non-finite inputs are replaced by zero. The goal angle is `atan2(f.x, f.y)` of `p_desired_facing` when its length is above `1e-4`, else of `p_desired_velocity` when its length is above `0.01`, else 0. Facing at a time is `(sin a, cos a)`.

- [ ] **Step 1: Write the failing tests:**

```cpp
TEST_CASE("[MotionMatching] Trajectory prediction") {
	using T = MotionMatchingTrajectory;
	CHECK(T::predict_position(Vector2(0, 2), Vector2(3, 0), 0.25f, 0.0f).is_zero_approx());
	// Already at the desired velocity: a straight line.
	CHECK(T::predict_position(Vector2(0, 1.5), Vector2(0, 1.5), 0.25f, 0.67f).is_equal_approx(Vector2(0, 1.5 * 0.67)));
	// From rest: behind the straight line, never beyond it, and monotonic in time.
	Vector2 p = T::predict_position(Vector2(), Vector2(0, 1.5), 0.25f, 0.33f);
	CHECK(p.y > 0.0f);
	CHECK(p.y < 1.5f * 0.33f);
	// The velocity has converged after many halflives: the lag is the constant 2 d / y.
	// Compare predict_position(t = 20) - predict_position(t = 19) with desired * 1.
	CHECK(T::predict_angle(1.0f, 0.15f, 0.0f) == doctest::Approx(0.0f));
	CHECK(T::predict_angle(1.0f, 0.15f, 10.0f) == doctest::Approx(1.0f));
	CHECK(T::predict_angle(-1.0f, 0.15f, 0.15f) < 0.0f);
	// A halflife of 0 is clamped, not a division by zero: results are finite.
}

TEST_CASE("[MotionMatching] Trajectory build") {
	// times [0.33, 0.67, 1.0]; out has 12 floats, all finite in every case below.
	// Zero velocity, zero desired, zero facing: positions 0, facings (0, 1).
	// Desired velocity (1.5, 0), no facing: last facing x > 0.9 (turns to face the velocity).
	// Desired velocity (1.5, 0), desired facing (0, 1): every facing is (0, 1) (strafing).
	// Desired velocity NaN or INF: same output as zero.
}
```

- [ ] **Step 2: Run; fail.** **Step 3: Implement.** **Step 4: Run; pass.**
- [ ] **Step 5: Commit** `Motion Matching: Add trajectory prediction`.

---

### Task 4: Playback and the blend stack

**Files:** Create `motion_matching_playback.*`. Modify `register_types.cpp`, `config.py`, tests.

**Interfaces — Consumes:** `MotionMatchingDatabase::Clip`, `get_clip`.

**Produces:**

```cpp
class AnimationNodeMotionMatchingPlayback : public Resource { // set_local_to_scene(true), as the state machine playback.
public:
	static constexpr int MAX_ENTRIES = 4;
	struct Entry {
		int clip = 0;
		StringName animation;
		double time = 0.0;
		double fade_elapsed = 0.0;
		double last_delta = 0.0; // What advance() actually moved this entry by.
		bool wrapped = false; // Looped during the last advance().
	};

	void reset(); // Clears the stack, the search timer and the request flag.
	bool is_empty() const;
	void push(int p_clip, const StringName &p_animation, double p_time); // First entry is fully faded in; a fifth drops the oldest.
	void advance(double p_delta, const MotionMatchingDatabase &p_database, double p_blend_time);
	int get_entry_count() const;
	const Entry &get_entry(int p_index) const; // 0 is the oldest.
	float get_entry_weight(int p_index, double p_blend_time) const;

	// Used by the node.
	double time_since_search = 0.0;
	bool search_requested = false;
	uint32_t seen_bake_version = 0;
	bool database_matches = false;
	float last_cost = 0.0f;
	PackedVector3Array desired_trajectory;

	// Bound to script.
	StringName get_current_animation() const; // Newest entry, or empty.
	double get_current_time() const;
	float get_last_cost() const;
	PackedVector3Array get_desired_trajectory() const; // One (x, 0, z) per trajectory time.
	void request_search();
};
```

Rules:

- `advance`: every entry's `time` moves by `p_delta`. A looping clip wraps with `fposmod` and sets `wrapped`; another clip stops at `length` and `last_delta` is the distance actually moved. `fade_elapsed` grows by `p_delta`. `time_since_search` grows by `p_delta`. Afterwards, entries below a fully faded entry are removed.
- Fade of an entry: 1 for the oldest entry and when `p_blend_time <= 0`; otherwise `smoothstep(0, 1, fade_elapsed / p_blend_time)`.
- Weight of entry `i`: `fade(i) * Π (1 - fade(j))` for every newer `j`.
- A pushed entry has `last_delta = 0`, `wrapped = false`, `fade_elapsed = 0`.

- [ ] **Step 1: Write the failing tests** (database from Task 1's `make_table()`, clip 0 looping with length `4/30`, clip 1 not looping with length `3/30`):

```cpp
TEST_CASE("[MotionMatching] Blend stack weights") {
	pb->push(0, "a", 0.0);
	CHECK(pb->get_entry_weight(0, 0.3) == doctest::Approx(1.0f));
	pb->push(1, "b", 0.0);
	CHECK(pb->get_entry_weight(1, 0.3) == doctest::Approx(0.0f));
	pb->advance(0.15, *db, 0.3);
	CHECK(pb->get_entry_weight(1, 0.3) == doctest::Approx(0.5f));
	CHECK(pb->get_entry_weight(0, 0.3) == doctest::Approx(0.5f));
	pb->advance(0.15, *db, 0.3);
	CHECK(pb->get_entry_count() == 1); // The hidden entry is gone.
	CHECK(pb->get_current_animation() == StringName("b"));
	// Push three more at 0.05 s intervals: after every push and every advance the weights sum to 1 (Approx).
	// A fifth push while four are still fading leaves 4 entries, drops the oldest, sum still 1.
	// blend_time 0: the newest entry has weight 1 immediately and the others are removed on advance.
}

TEST_CASE("[MotionMatching] Blend stack time") {
	// Looping clip: advance(5.0 / 30.0) from time 0 ends at 1/30 with wrapped == true, last_delta == 5/30.
	// Non-looping clip: advance(1.0) from time 0 ends at 3/30 with last_delta == 3/30; a second advance has last_delta 0.
	// advance(0.0) changes no time, no fade and removes nothing that advance(0.0) on the previous state did not.
	// advance(1.0) on a four-entry stack: one entry left, weight 1, time inside its clip.
	// reset(): empty, get_current_animation() empty, get_current_time() 0, time_since_search 0.
}
```

- [ ] **Step 2: Run; fail.** **Step 3: Implement and register the class.** **Step 4: Run; pass.**
- [ ] **Step 5: Commit** `Motion Matching: Add the playback blend stack`.

---

### Task 5: AnimationNodeMotionMatching

**Files:** Create `animation_node_motion_matching.*`. Modify `register_types.cpp`, `config.py`, tests.

**Interfaces — Consumes:** everything from Tasks 1–4.

**Produces:** `class AnimationNodeMotionMatching : public AnimationRootNode` with properties `database` (`Ref<MotionMatchingDatabase>`), `blend_time = 0.3`, `search_interval = 0.1`, `velocity_halflife = 0.25`, `facing_halflife = 0.15`; tree parameters `desired_velocity` (`Vector3`, default zero), `desired_facing` (`Vector3`, default zero) and `playback` (declared exactly like the state machine's: object, resource type hint, `PROPERTY_USAGE_EDITOR | PROPERTY_USAGE_ALWAYS_DUPLICATE`, a new instance as default value); overrides of `get_parameter_list`, `get_parameter_default_value`, `get_caption` (`"MotionMatching"`), `validate_node` and `_process`.

`_process`, in order (returning without changing anything when `p_test_only`):

1. No database: `make_invalid` with "No database assigned." and return.
2. Fetch the playback from the instance parameters. When `seen_bake_version` differs from the database's, store it, set `database_matches = database->matches(tree)` and `reset()`.
3. Not matching: `make_invalid` with a message saying the database is not baked for this `AnimationTree` and to press Bake; return.
4. `delta = max(0, p_playback_info.delta)`. A seek that is not an external seek calls `reset()`.
5. `advance(delta, database, blend_time)`.
6. Decide whether to search: the stack is empty, or a search was requested, or `time_since_search >= search_interval`, or (*forced by the end*) the newest clip does not loop and has `length - time <= blend_time` left.
7. Search: the query's bone columns are copied from `get_frame_row(get_frame_at(newest.clip, newest.time))` (already normalised); the trajectory columns come from `MotionMatchingTrajectory::build` with the root velocity of that frame (zero when the stack is empty), then are normalised with the database's offset and scale for those columns. `first_column` is the bone column count when the stack is empty, else 0. Store the trajectory positions in `desired_trajectory` and the cost in `last_cost`; clear the timer and the request.
8. Jump unless the result is in the newest entry's clip and within 0.2 s of its time (measured around the loop for a looping clip). Empty stack and forced-by-end searches always jump. A jump is `push(clip, name, frame time)`.
9. For every entry with a weight above 0: if the tree no longer has the animation, `make_invalid` naming it and stop; otherwise `blend_animation` with a copy of the incoming `PlaybackInfo` whose `time` is the entry's time, `delta` its `last_delta`, `start = 0`, `end` the clip length, `weight` the entry weight, `seeked = false` and `looped_flag = LOOPED_FLAG_END` when `wrapped`.
10. Return a `NodeTimeInfo` with the newest clip's length and time, the delta, and `is_infinity = true`.

`validate_node` adds a validation error for a missing database and for an unbaked one. `get_parameter_list` and `get_parameter_default_value` call the base class first, as the state machine's do.

- [ ] **Step 1: Write the failing tests** (fixture from Task 2; the database holds all six clips with the default settings, except where a test names its own clips; the node is the tree's root; `parameters/desired_facing` is `(0, 0, 1)` because the fixture's clips are strafes; the tree is active with manual process callback and is stepped with `advance(1.0 / 60.0)`; `settle(seconds)` steps that long):

```cpp
TEST_CASE("[MotionMatching][SceneTree] The desired velocity selects the clip") {
	settle(1.0);
	CHECK(playback->get_current_animation() == StringName("idle"));
	tree->set("parameters/desired_velocity", Vector3(0, 0, 1.5));
	settle(1.5);
	CHECK(playback->get_current_animation() == StringName("walk_fwd"));
	tree->set("parameters/desired_velocity", Vector3(1.5, 0, 0));
	settle(1.5);
	CHECK(playback->get_current_animation() == StringName("walk_right"));
	tree->set("parameters/desired_velocity", Vector3());
	settle(2.5);
	CHECK(playback->get_current_animation() == StringName("idle"));
}

TEST_CASE("[MotionMatching][SceneTree] Root motion follows the desired velocity") {
	// Desired (0, 0, 1.5); settle 1.5 s; then sum tree->get_root_motion_position() over 60 steps:
	CHECK(sum.z == doctest::Approx(1.5).epsilon(0.05));
	CHECK(Math::abs(sum.x) < 0.05);
}

TEST_CASE("[MotionMatching][SceneTree] Search cadence and clip end") {
	// search_interval 0.5: over 2 s of steady walking, count the steps after which
	// playback->time_since_search is smaller than before the step: at least 3 and at most 5.
	// request_search() makes the next step search regardless of the timer.
	// With only "stop" and "idle" in the database and playback pushed onto "stop" near its end,
	// the stack's newest entry is "idle" within blend_time of the end and no entry time exceeds its clip length.
}

TEST_CASE("[MotionMatching][SceneTree] Two trees share one node and one database") {
	// Two make_character() scenes using the same AnimationNodeMotionMatching and database.
	// Tree A desires (0, 0, 1.5), tree B (1.5, 0, 0); settle both 1.5 s.
	CHECK(playback_a->get_current_animation() == StringName("walk_fwd"));
	CHECK(playback_b->get_current_animation() == StringName("walk_right"));
	CHECK(playback_a != playback_b);
}

TEST_CASE("[MotionMatching][SceneTree] Errors and restarts") {
	// Unbaked database: stepping produces no crash, an empty stack and zero root motion.
	// Baked, then sample_rate changed and re-baked against a tree whose clips differ: same for the first tree.
	// Re-bake while walking: on the next step the stack was reset (entry count 1, weight 1) and stepping continues.
	// Remove "walk_fwd" from the tree's library while it is playing: no crash and zero root motion on the next step.
	// Deactivate and reactivate the tree: the stack restarts with one entry.
	// A step of 1.0 s and a step of 0.0 s while walking: weights still sum to 1, every entry time is inside its clip.
	// desired_velocity = Vector3(NAN, 0, INF): finite last cost, a valid current animation.
	// Database with only walk_fwd and walk_right, desired velocity zero: a valid current animation, finite cost.
	// A step with a negative delta (TimeScale -1 above the node, or advance(-0.1)) changes no entry time.
}
```

- [ ] **Step 2: Run; fail.** **Step 3: Implement and register the class.** **Step 4: Run; pass, and the whole `[MotionMatching]` suite passes.**
- [ ] **Step 5: Commit** `Motion Matching: Add the motion matching animation node`.

---

### Task 6: Editor, class reference and verification

**Files:** Create `editor/motion_matching_editor_plugin.*`, `icons/*.svg`, `doc_classes/*.xml`. Modify `register_types.cpp`, `SCsub`.

**Interfaces — Consumes:** `MotionMatchingDatabase::bake`, `get_bake_errors`, `matches`, statistics getters.

- [ ] **Step 1: Implement `MotionMatchingEditorPlugin`** (an `EditorPlugin` registered like `SequenceEditorPlugin`) that adds an `EditorInspectorPlugin` for `MotionMatchingDatabase`. In `parse_begin` it adds a **Bake** button and a status label. The label shows "Not baked", or clips, frames, features per frame and table size in KiB, plus a warning line when an `AnimationTree` is open in the AnimationTree editor and `matches()` is false; it refreshes on the database's `changed` signal. The button bakes against `AnimationTreeEditor::get_singleton()->get_animation_tree()`; with no tree open it shows a dialog telling the user to open the `AnimationTree` that uses the database; bake errors are shown in a dialog, one per line. After a successful bake a database saved as its own file is saved with `EditorNode::save_resource`, and a built-in one marks the edited scene unsaved (`EditorUndoRedoManager::set_history_as_unsaved`).
- [ ] **Step 2: Icons** for `AnimationNodeMotionMatching` and `MotionMatchingDatabase` (16×16 SVG in the style of the editor's animation icons).
- [ ] **Step 3: Class reference.** Generate the XML for the three classes the way `modules/sequencer/doc_classes` was produced (`--doctool`), then write every description. `AnimationNodeMotionMatching` must explain the character frame for `desired_velocity` with the one-line conversion from a world velocity, state that baking is explicit and what to do after editing keys, and say how to add the node inside a blend tree (Load or Paste, or inside a state machine).
- [ ] **Step 4: Measure the search.** Add a test case `[MotionMatching] Search time` that fills a table of 18,000 frames × 30 features with seeded pseudo-random values, runs 1,000 searches and prints the mean time per search with `MESSAGE`. It asserts only that the result equals the brute-force reference for the first 10 queries. Report the number.
- [ ] **Step 5: Manual verification** in a scratch project outside the repository. Build the character with a tool script that mirrors `make_character()` (same skeleton and clips, plus a box `MeshInstance3D` on a `BoneAttachment3D` per bone so the pose is visible), under a `CharacterBody3D` whose script sets `desired_velocity` from a scripted path (forward 3 s, right 3 s, stop 3 s) and applies the tree's root motion. Check and report each item:

  1. The node can be created as the tree root from the AnimationTree inspector and as a state in a state machine's add menu.
  2. With an unbaked database the tree editor shows the node's error; the database inspector shows "Not baked".
  3. Bake with the tree open succeeds, the label shows clip and frame counts, and a file database is saved to disk (reopen the project: still baked).
  4. Bake with no tree open shows the dialog; a bad feature bone name shows the error and keeps the old data.
  5. Changing `sample_rate` shows the mismatch warning; Bake clears it.
  6. Running the scene: the character walks forward, then right, then stops; `playback.get_current_animation()` printed once a second names the expected clip.
  7. Re-baking while the tree is active in the editor does not crash and playback continues.
  8. Two instances of the character scene with different paths move independently.
  9. If a real root-motion locomotion set is available, the same setup with it: note what was observed. If not, list this item as unverified.

- [ ] **Step 6: Run the full `[MotionMatching]`, `[Sequencer]` and `[VFX]` suites; all pass.**
- [ ] **Step 7: Commit** `Motion Matching: Add the database inspector, icons and class reference`.

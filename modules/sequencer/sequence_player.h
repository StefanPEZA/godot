/**************************************************************************/
/*  sequence_player.h                                                     */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#pragma once

#include "sequence.h"

#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "scene/main/node.h"
#include "scene/resources/audio/audio_stream.h"

class AnimationMixer;
class SequenceMixer;

// Plays a Sequence: owns the clock and the transport, and applies an evaluated time to the
// scene. `advance()` is the only place time moves.
//
// In the editor the player never processes by itself and never autoplays; the editor dock
// calls `advance()` and `seek()` instead. Events and `finished` are not emitted in the editor,
// and audio starts only during playback (never on a seek).
//
// Besides animated properties, playback changes three kinds of scene state, all undone by
// restore_scene_state() (called by `stop()`, at the end of playback unless `quit_on_finish`
// ends the run, and on leaving the tree): the current camera (camera cuts), the audio players
// (audio clips) and the `active` flag of the source AnimationMixers (suspended while playing so
// they do not fight the sequence). Several players may drive one source mixer or cut on one
// viewport at once: suspensions are counted module-wide (the last release restores `active`),
// and a player gives the camera back only if its own cut is still current.
//
// All playback state lives here, never in the resources, so several players can play one
// Sequence at once.
class SequencePlayer : public Node {
	GDCLASS(SequencePlayer, Node);

public:
	enum ProcessCallback {
		PROCESS_CALLBACK_IDLE,
		PROCESS_CALLBACK_PHYSICS,
		PROCESS_CALLBACK_MANUAL,
	};

private:
	// Sub-sequences are evaluated down to this depth (the player's sequence is depth 0), which
	// also bounds a cycle created by editing a nested sequence after it was assigned.
	static constexpr int MAX_SUB_SEQUENCE_DEPTH = 8;
	// During continuous playback a stream is re-seeked only when it drifts further than this
	// (seconds) from the sequence, so it is not interrupted every frame.
	static constexpr double MAX_AUDIO_DRIFT = 0.05;

	// What one track is bound to in the scene. Built by _rebind(), keyed in `bindings` by the
	// track's ObjectID, so tracks inside sub-sequences get their own entries (a sequence used
	// by several clips shares them: every level resolves paths against the same root node).
	// Every track of every reachable sequence has an entry, even when nothing resolved. A target
	// that does not resolve or has the wrong type is left unset and its clips are skipped (see
	// _collect_warnings()).
	struct TrackBinding {
		// The resolved node. Animation tracks: the source AnimationMixer. Audio tracks: the
		// AudioStreamPlayer, AudioStreamPlayer2D or AudioStreamPlayer3D. Never dereferenced
		// without ObjectDB::get_instance(); a failed lookup marks the bindings dirty.
		ObjectID target;
		// Animation tracks: the internal mixer for `target`, a child of this player. Valid for a
		// whole evaluation: _evaluate() verifies every mixer (rebinding if one is gone) before
		// the walk, and only _rebind() frees mixers.
		SequenceMixer *mixer = nullptr;
		// Camera cut tracks: the Camera2D or Camera3D of each clip, by clip index. Every clip edit
		// rebinds, so the indices match the track during an evaluation's walk.
		LocalVector<ObjectID> clip_targets;
		// Animation and sub-sequence tracks: the (later) clip active on the previous evaluation,
		// or -1 (see _find_ended_clip()). Reset by stop() and by every rebind.
		int last_clip = -1;
	};

	// A source AnimationMixer suspended by one or more players (see _suspend_sources()).
	struct SourceSuspension {
		int count = 0; // How many players hold it.
		bool was_active = true; // Its `active` before the first of them suspended it.
	};

	// An active audio clip found by the walk, acted on once the mixers are applied and the cut
	// is made.
	struct PendingAudio {
		ObjectID player; // The track's target.
		ObjectID clip; // A SequenceAudioClip.
		double local_time = 0.0;
		// How fast the clip's sequence runs against the player's time: the product of the
		// speeds of the enclosing sub-sequence clips.
		double rate = 1.0;
	};

	// An audio player this player has started a stream on since the last restore.
	struct AudioVoice {
		ObjectID player;
		// The SequenceAudioClip whose stream this player started and has not stopped, or unset.
		ObjectID clip;
		// What restore_scene_state() puts back, if the player still holds `assigned_stream`.
		Ref<AudioStream> original_stream;
		Ref<AudioStream> assigned_stream;
		float original_volume_db = 0.0f;
		float original_pitch_scale = 1.0f;
		// The `pitch_scale` last set by this player (starts as the original), so it is only set
		// when the playback rate changes.
		double pitch_scale = 1.0;
		// Paused because the playback rate is 0 (`pitch_scale` cannot be).
		bool rate_paused = false;
		bool seen = false; // Driven by a track during the current evaluation.
	};

	// Module-wide registries, shared by every player. Allocated on first use and freed when they
	// become empty, so nothing outlives the players. Main thread only, as the scene tree.
	// Source mixers suspended by any player, by ObjectID.
	using SourceSuspensionMap = HashMap<ObjectID, SourceSuspension>;
	static SourceSuspensionMap *source_suspensions;
	// Players that saved a camera to restore (`saved_camera_2d` or `saved_camera_3d`), so one
	// that restores can hand its previous camera over (see restore_scene_state()).
	static LocalVector<ObjectID> *camera_holders;

#ifndef _3D_DISABLED
	// A Camera3D this player made current, and whether it was current before. Camera3D keeps a
	// `current` flag of its own (saved with the scene), which restore_scene_state() puts back.
	struct CameraFlag {
		ObjectID camera;
		bool was_current = false;
	};
#endif // _3D_DISABLED

	// Maps a sequence's local time to the player's (top-level) time: `base + scale * local`.
	// Valid only for top-level times in `[window_begin, window_end)`, the intersection of the
	// enclosing sub-sequence clips.
	struct EventMapping {
		double base = 0.0;
		double scale = 1.0;
		double window_begin = -Math::INF;
		double window_end = Math::INF;
	};

	// An event key crossed by the current evaluation. `order` is the depth-first track order
	// (a sub-sequence's tracks rank at its track's position), which breaks ties in `time`.
	struct PendingEvent {
		double time = 0.0; // Top-level time.
		uint32_t order = 0;
		ObjectID track; // A SequenceEventTrack.
		int key = -1;
		// Local time and name, to re-validate `key` after a handler ran.
		double key_time = 0.0;
		StringName name;

		bool operator<(const PendingEvent &p_other) const {
			return time < p_other.time || (time == p_other.time && order < p_other.order);
		}
	};

	Ref<Sequence> sequence;
	NodePath root_node = NodePath("..");
	bool autoplay = false;
	bool loop = false;
	double speed_scale = 1.0;
	ProcessCallback process_callback = PROCESS_CALLBACK_IDLE;
	bool quit_on_finish = false;

	double current_time = 0.0;
	bool playing = false;
	// Whether a play() resuming at 0 is a start (keys at 0 fire): true until playback begins,
	// and again after stop() or a seek that lands at 0. A pause at 0 does not set it, so
	// resuming does not fire them twice.
	bool at_start = true;
	// Bumped by every evaluation and transport change (play, stop, seek, set_sequence; not
	// pause). Code that emits a signal compares it afterwards: if a handler changed it, the
	// handler took over and the caller must return without touching the transport.
	uint64_t generation = 0;

	// Bindings (see TrackBinding). Rebuilt by _rebind(), at the next evaluation or play() inside
	// the tree, when `bindings_dirty` is set by: the `changed` signal of the sequence or of any
	// sequence reachable through its sub-sequence clips, set_sequence(), set_root_node(),
	// entering or leaving the tree, or a cached ObjectID failing to resolve.
	HashMap<ObjectID, TrackBinding> bindings;
	HashMap<ObjectID, ObjectID> mixers; // Source AnimationMixer -> its internal SequenceMixer.
	LocalVector<ObjectID> watched_sequences; // Connected to `changed`, deduplicated.
	bool bindings_dirty = true;

	// Reused by the event pass (cleared, never freed), so evaluation does not allocate.
	LocalVector<PendingEvent> pending_events;
	LocalVector<int> key_indices;

	// Camera cuts. The walk records the shallowest active cut (`cut_candidate`); after the
	// mixers are applied it becomes `cut_camera` if it differs. The camera current before the
	// first cut since the last restore is remembered per kind; another player's restore can
	// replace it (see restore_scene_state()).
	ObjectID cut_camera;
	ObjectID cut_candidate;
	int cut_candidate_depth = 0;
	ObjectID previous_camera_2d;
	ObjectID last_camera_2d; // The last Camera2D made current: the one a restore may give back.
	bool saved_camera_2d = false;
#ifndef _3D_DISABLED
	ObjectID previous_camera_3d;
	bool previous_camera_3d_was_current = false; // Its own `current` flag (see CameraFlag).
	ObjectID last_camera_3d; // The last Camera3D made current.
	bool saved_camera_3d = false;
	LocalVector<CameraFlag> cut_camera_flags;
#endif // _3D_DISABLED
	bool holding_cameras = false; // Listed in `camera_holders`.

	// Audio. `pending_audio` is filled by the walk (cleared, never freed); `audio_voices` holds
	// the players driven since the last restore.
	LocalVector<PendingAudio> pending_audio;
	LocalVector<AudioVoice> audio_voices;

	// The source mixers this player holds a suspension on (see `source_suspensions`) since the
	// last restore.
	LocalVector<ObjectID> suspended_sources;

	// The warnings of the last bind; a change is printed and shown in the editor.
	Vector<String> bind_warnings;

	double _get_length() const;
	void _update_processing();
	// Forgets the per-track clip state (TrackBinding::last_clip), as after a fresh bind.
	void _reset_clip_state();

	void _on_sequence_changed();
	void _unwatch_sequences();
	// Resolves every track's paths against the root node into `bindings`, creates, reuses or
	// frees the internal mixers (one per distinct source), tells each which animations it
	// must mirror, and watches every reachable sequence. Allocates; runs only when dirty.
	// Then prints the warnings that are new since the previous bind (updating the configuration
	// warnings), restores the suspended source mixers no track uses any more, and, while
	// playing, suspends any new one. Those last steps can run user code (signals,
	// notifications): callers re-check `generation` afterwards.
	void _rebind();
	void _bind_sequence(const Ref<Sequence> &p_sequence, Node *p_root, HashSet<ObjectID> &r_visited, HashMap<ObjectID, ObjectID> &r_old_mixers, HashMap<ObjectID, Vector<StringName>> &r_used);
	SequenceMixer *_get_mixer(AnimationMixer *p_source, HashMap<ObjectID, ObjectID> &r_old_mixers);
	// Appends one warning per unresolved or wrong-type target, per animation clip whose
	// animation is missing, per audio clip without a stream, and per track whose clips overlap
	// more than the track allows (two for animation tracks, one otherwise), for the sequence
	// and every sequence reachable through its sub-sequence clips. Allocates; never per frame.
	void _collect_warnings(const Sequence *p_sequence, Node *p_root, HashSet<ObjectID> &r_visited, Vector<String> &r_warnings) const;
	// The warnings for the current sequence and root node: one for a sequence that contains
	// itself (only data built around the mutators' checks can), and, inside the tree only, the
	// binding warnings, including one for a root node that does not resolve.
	Vector<String> _get_binding_warnings() const;
	// Takes a suspension on every bound source mixer this player does not hold one on yet: the
	// first player to suspend a source records its `active` and sets it to false.
	void _suspend_sources();
	// Gives one suspension of a source back; the last one restores the recorded `active`. A
	// freed source is just forgotten. Can run user code.
	static void _release_source(ObjectID p_source);
	// Adds or removes this player in `camera_holders`.
	void _hold_cameras();
	void _release_cameras();
	// Whether `p_camera` is the last cut camera of another player that has not restored yet.
	bool _is_cut_of_other_player(ObjectID p_camera) const;

	// Applies the scene state of one sequence for the step `(p_prev, p_time]` (local times) and
	// recurses into active sub-sequence clips with the same root node: the child's time is
	// the clip's local time, its previous time is mapped the same way after clamping into the
	// clip (at most its end), or -1 if the step enters the clip (everything active in the child
	// is entered too). Two times are used: clip lookups and weights use the lookup time
	// `MIN(p_time, p_lookup_limit, length - CMP_EPSILON)`, so the final frame still finds a clip
	// that ends at the sequence's length, or at the end of the sub-sequence clip that trims it
	// (`p_lookup_limit`, the parent's lookup time mapped into the child), and its weight is not
	// the 0 of its true end; local times of non-looping animations and of sub-sequences use the
	// true time clamped to the clip end, so they land exactly on their last frame.
	// Pushes the animation instances into the mixers, records the shallowest active camera cut
	// (`cut_candidate`) and the active audio clips (`pending_audio`); the caller applies them
	// in that order once the whole tree is walked. `p_rate` is the product of the speeds of the
	// enclosing sub-sequence clips (1 at the top level). With `p_animation_only` (a sub-sequence
	// evaluated at the end of a clip that is no longer active, see _evaluate_sub_sequence_clip())
	// camera cut and audio tracks are skipped: only the poses apply. Does not allocate and runs
	// no user code.
	//
	// An animation or sub-sequence track with no clip active at the lookup time applies one clip
	// once more at its end (see _find_ended_clip()), so a frame that jumps past a clip's end, or
	// a seek past it, still lands on its final pose and keys: the result depends on the time,
	// not on what was evaluated before. Before a track's first clip nothing is applied, so the
	// values are left as they are.
	void _evaluate_sequence(const Ref<Sequence> &p_sequence, double p_prev, double p_time, bool p_seeked, int p_depth, double p_lookup_limit, double p_rate, bool p_animation_only);
	// The clip of a track with no clip active at `p_lookup_time` to apply once more at its end,
	// or -1. On a seek: the last clip starting at or before the lookup time (it has ended, and
	// since clips of one track never contain one another, none ends later). In continuous
	// playback: the clip active on the previous evaluation (`p_previous`, see
	// TrackBinding::last_clip) if its end lies in `(p_prev, p_time]`; a step from "before the
	// start" (a negative `p_prev`: a start, a loop wrap, or entering a sub-sequence clip) comes
	// from elsewhere and leaves nothing.
	static int _find_ended_clip(const SequenceTrack *p_track, int p_previous, double p_prev, double p_lookup_time, double p_time, bool p_seeked);
	// Pushes the active clips of one animation track, or, with none active, the clip
	// _find_ended_clip() returns at its end: lookups and weight just before the end, local time
	// at the true end for a non-looping source.
	void _evaluate_animation_track(const SequenceAnimationTrack *p_track, double p_prev, double p_lookup_time, double p_time, bool p_seeked);
	// Evaluates the child of a sub-sequence clip for the parent step `(p_prev, p_time]` with the
	// parent lookup time `p_lookup_time` (see _evaluate_sequence()). For a clip that ended, the
	// caller passes its end as both times and `p_animation_only`: the child is evaluated at
	// local(end) with lookups just before it, so its own clips that end there or ended during
	// the step apply their end.
	void _evaluate_sub_sequence_clip(const SequenceSubSequenceClip *p_clip, double p_prev, double p_time, double p_lookup_time, bool p_seeked, int p_depth, double p_rate, bool p_animation_only);
	// Pushes one clip: weighted lookups at `p_lookup_time`, local time from `p_time` clamped
	// to the clip end for a non-looping source (`p_lookup_time` for a looping one, whose exact
	// end would wrap to frame 0). The delta is the local advance since `p_prev`, 0 if seeked.
	// A step that enters the clip (`p_prev` before its start) is pushed as a seek, as
	// AnimationPlayer does on its first frame: the key range `(from, to]` of continuous playback
	// would exclude the keys at the clip's first frame; a seek applies the discrete values and
	// the method key at or before the local time.
	void _push_animation_clip(TrackBinding &r_binding, const SequenceAnimationClip *p_clip, real_t p_weight, double p_prev, double p_lookup_time, double p_time, bool p_seeked);

	// Makes `cut_candidate` current if it differs from `cut_camera` and emits `cut_changed`.
	// Returns false if user code took over or freed the player (see `generation`).
	bool _apply_cut(ObjectID p_self, uint64_t p_evaluation);
	// Makes a Camera2D or Camera3D current, remembering the previous camera of its kind on the
	// first cut since the last restore. Returns false for any other node or a camera that
	// cannot be current (outside the tree, or a disabled Camera2D).
	bool _make_camera_current(Node *p_camera);
	// Starts, re-seeks and stops the audio players for `pending_audio`. A stream starts only
	// while playing, and in the editor never on a seek (a seek there stops it instead). During
	// continuous playback a stream is re-seeked only when it drifts more than 50 ms. A stream
	// plays at the rate its sequence time runs (see _get_audio_rate()) through `pitch_scale`,
	// so it does not drift at other speeds; a rate of 0 pauses it. Players no track drove in
	// this evaluation are stopped. Returns false if user code took over or freed the player.
	bool _apply_audio(bool p_seeked, ObjectID p_self, uint64_t p_evaluation);
	int _find_voice(ObjectID p_player) const;
	// How fast sequence time runs against real time for a clip at sub-sequence rate `p_rate`:
	// `speed_scale * p_rate`, times the engine's time scale unless the callback is manual (the
	// process delta is already scaled by it; a manual caller's delta is taken as real time).
	double _get_audio_rate(double p_rate) const;

	// Appends the event keys whose top-level time lies in `(p_from, p_to]` (and inside the
	// mapping's window) to `pending_events`, recursing into every sub-sequence clip that
	// overlaps the range. Does not allocate once the vectors have grown.
	void _collect_events(const Sequence *p_sequence, double p_from, double p_to, const EventMapping &p_map, int p_depth, uint32_t &r_order);
	// Emits the keys crossed in `(p_from, p_to]` in time order. Returns false if a handler
	// took over (see `generation`) or freed the player; nothing else is emitted then.
	bool _fire_events(const Sequence *p_sequence, double p_from, double p_to, ObjectID p_self, uint64_t p_evaluation);
	// Whether the player still exists and no evaluation or transport change happened since
	// `generation` was `p_generation`. Safe to call after a handler may have freed the player.
	static bool _is_unchanged(ObjectID p_self, uint64_t p_generation);
	// Emits a signal without arguments; returns _is_unchanged() for the generation at the emit.
	bool _emit_checked(const StringName &p_signal);

protected:
	static void _bind_methods();
	void _notification(int p_what);

	// Applies the scene state for a time step and emits the event keys it crosses.
	// `advance()` calls it with `p_seeked == false`, `seek()` and an explicit `play(from)` with
	// `p_seeked == true`.
	//
	// The step covers the half-open range `(p_prev_time, p_time]`. A `p_prev_time` below zero
	// (always -1.0) means "before the start of the sequence", so the range includes time 0.
	// It is used when playback begins at 0, and for the second half of a loop wrap, which
	// `advance()` delivers as two calls in order: `(prev, length]`, then `(-1, wrapped]`.
	//
	// Order: clear every mixer's instances, walk the tree (push the instances of every animation
	// track, find the cut and the active audio clips, sub-sequences included), apply each
	// mixer, make the cut (shallowest sequence first: a parent's active cut wins over its
	// sub-sequences'; in a gap the last camera stays), start/stop audio, then events.
	//
	// Events: `p_fire_events` is already false in the editor. Every key crossed by the step
	// is emitted exactly once, in time order across all event tracks, including those inside
	// sub-sequences (a child key at local time `k` is at `start + (k - offset) / speed` in its
	// parent, and counts only if that lies inside the clip's `[start, end)`); ties go by track
	// order, depth first. A seek (`p_seeked`) fires the range only when moving forward
	// (`p_time > p_prev_time`; an empty range fires nothing either); a backward seek fires
	// nothing. If a handler changes the transport (play, stop, seek, set_sequence) or frees
	// the player, the remaining keys are dropped; if it edits the sequence, keys it removed,
	// moved or renamed are skipped.
	//
	// Returns false if a handler (or a script setter run by an animation) took over or freed
	// the player during the call; the caller must then return without touching the transport.
	bool _evaluate(double p_prev_time, double p_time, bool p_seeked, bool p_fire_events);

public:
	virtual PackedStringArray get_configuration_warnings() const override;

	// Undoes the scene changes playback made outside animated properties: if this player's last
	// cut camera is still current, makes the camera that was current before the first cut
	// current again (or, if none was, releases the cut camera); if another player or the game
	// made another camera current since, leaves it. A last cut camera that left the tree or was
	// freed counts as still current (the engine fell back to an arbitrary camera), unless the
	// viewport now shows the cut camera of another player that has not restored yet. Either way, a player that recorded this
	// player's cut camera as its own previous one takes this player's previous camera instead,
	// so the players can stop in any order. Camera3D cameras also get their own `current` flag
	// back. Stops the streams this player started and gives those audio players back their
	// previous stream, volume and pitch (unless something else replaced the stream meanwhile),
	// and gives back this player's suspensions of the source mixers (the last player to give
	// one back restores its `active` flag). Then the next cut is made afresh (and remembers the
	// camera again). Does not change the transport or animated property values. Called by
	// stop(), at the end of playback (unless `quit_on_finish` ends the run), and on leaving the
	// tree; the editor dock calls it when preview ends without stopping (not exposed to
	// scripts). Safe to call at any time; calling it while playing un-suspends the sources
	// until the next play() or rebind.
	void restore_scene_state();

	// Editor preview support (C++ only, not exposed to scripts).
	// Rebinds now if the next evaluation would (bindings dirty or a mixer gone), so that
	// get_mixers() returns the mixers it will apply. Does nothing outside the tree. Like any
	// rebind, it can run user code.
	void ensure_bound();
	// Appends the instance IDs of the internal SequenceMixers of the current bind, one per
	// source AnimationMixer.
	void get_mixers(LocalVector<ObjectID> &r_mixers) const;
	// The Camera2D or Camera3D the last cut made current, or null (no cut since the last
	// restore_scene_state(), or the camera was freed).
	Node *get_cut_camera() const;

	void set_sequence(const Ref<Sequence> &p_sequence);
	Ref<Sequence> get_sequence() const;

	void set_root_node(const NodePath &p_path);
	NodePath get_root_node() const;

	void set_autoplay(bool p_autoplay);
	bool get_autoplay() const;

	void set_loop(bool p_loop);
	bool get_loop() const;

	void set_speed_scale(double p_speed_scale);
	double get_speed_scale() const;

	void set_process_callback(ProcessCallback p_mode);
	ProcessCallback get_process_callback() const;

	// When the end of playback quits the tree, the scene state is not restored first: the frame
	// rendered after it (Movie Maker writes it) still shows the last cut. Leaving the tree during
	// the teardown restores it.
	void set_quit_on_finish(bool p_quit);
	bool get_quit_on_finish() const;

	// Setting `current_time` is a seek without events. It is not saved with the scene.
	void set_current_time(double p_time);
	double get_current_time() const;

	// `-1` resumes from `current_time` (from 0 if that is the end); any other value starts there.
	// Emits `started` if the player was not already playing. Keys at exactly 0 fire when
	// playback starts at 0: from a stopped (or never played) player, from the end, or with an
	// explicit `play(0)`; not when resuming after a pause at 0. Suspends the source mixers and
	// resumes the streams pause() paused.
	void play(double p_from = -1.0);
	// Holds the current frame; the streams this player started are paused (`stream_paused`).
	void pause();
	// Rewinds to 0 and calls restore_scene_state().
	void stop();
	// Clamped to `[0, length]`; does not change the playing state. With `p_fire_events`, a
	// forward seek emits the keys in `(current_time, p_time]`; a backward seek emits nothing.
	// The scene is posed as continuous playback would leave it at that time: an animation
	// track in a gap after a clip applies that clip's end pose (also through sub-sequences).
	// Before a track's first clip, its values are left as they are.
	void seek(double p_time, bool p_fire_events = false);
	void advance(double p_delta);
	bool is_playing() const;
};

VARIANT_ENUM_CAST(SequencePlayer::ProcessCallback);

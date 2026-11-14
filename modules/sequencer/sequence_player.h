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

class AnimationMixer;
class SequenceMixer;

// Plays a Sequence: owns the clock and the transport, and applies an evaluated time to the
// scene. `advance()` is the only place time moves.
//
// In the editor the player never processes by itself and never autoplays; the editor dock
// calls `advance()` and `seek()` instead. Events and `finished` are not emitted in the editor.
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

	// What one track is bound to in the scene. Built by _rebind(), keyed in `bindings` by the
	// track's ObjectID, so tracks inside sub-sequences get their own entries (a sequence used
	// by several clips shares them: every level resolves paths against the same root node).
	// Every track of every reachable sequence has an entry, even when nothing resolved.
	struct TrackBinding {
		// The resolved node. Animation tracks: the source AnimationMixer. Never dereferenced
		// without ObjectDB::get_instance(); a failed lookup marks the bindings dirty.
		ObjectID target;
		// Animation tracks: the internal mixer for `target`, a child of this player. Valid for a
		// whole evaluation: _evaluate() verifies every mixer (rebinding if one is gone) before
		// the walk, and only _rebind() frees mixers.
		SequenceMixer *mixer = nullptr;
		// Per-track playback state. Animation tracks: the later clip active on the previous
		// evaluation, or -1 (see _evaluate_animation_track()). Free for Task 6's audio/cut tracks.
		int last_clip = -1;
		bool warned = false; // Free for "warn once per bind" (Task 6).
	};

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

	// Bindings (see TrackBinding). Rebuilt by _rebind() when `bindings_dirty` is set by: the
	// `changed` signal of the sequence or of any sequence reachable through its sub-sequence
	// clips, set_sequence(), set_root_node(), entering the tree, or a cached ObjectID failing
	// to resolve.
	HashMap<ObjectID, TrackBinding> bindings;
	HashMap<ObjectID, ObjectID> mixers; // Source AnimationMixer -> its internal SequenceMixer.
	LocalVector<ObjectID> watched_sequences; // Connected to `changed`, deduplicated.
	bool bindings_dirty = true;

	// Reused by the event pass (cleared, never freed), so evaluation does not allocate.
	LocalVector<PendingEvent> pending_events;
	LocalVector<int> key_indices;

	double _get_length() const;
	void _update_processing();
	void _restore_state(); // Empty until Task 6 (camera, audio, source mixers).

	void _on_sequence_changed();
	void _unwatch_sequences();
	// Resolves every track's paths against the root node into `bindings`, creates, reuses or
	// frees the internal mixers (one per distinct source), tells each which animations it
	// must mirror, and watches every reachable sequence. Allocates; runs only when dirty.
	void _rebind();
	void _bind_sequence(const Ref<Sequence> &p_sequence, Node *p_root, HashSet<ObjectID> &r_visited, HashMap<ObjectID, ObjectID> &r_old_mixers, HashMap<ObjectID, Vector<StringName>> &r_used);
	SequenceMixer *_get_mixer(AnimationMixer *p_source, HashMap<ObjectID, ObjectID> &r_old_mixers);

	// Applies the scene state of one sequence for the step `(p_prev, p_time]` (local times) and
	// recurses into active sub-sequence clips with the same root node: the child's time is
	// the clip's local time, its previous time is mapped the same way after clamping into the
	// clip (at most its end). Two times are used: clip lookups and weights use the lookup time
	// `MIN(p_time, length - CMP_EPSILON)`, so the final frame still finds a clip that ends at
	// the sequence's length (and its weight is not the 0 of its true end); local times of
	// non-looping animations and of sub-sequences use the true time clamped to the clip end,
	// so they land exactly on their last frame. Currently pushes the animation instances into
	// the mixers (applied by the caller once the whole tree is walked); per-track state such
	// as audio (Task 6) belongs here too. Does not allocate and runs no user code.
	void _evaluate_sequence(const Ref<Sequence> &p_sequence, double p_prev, double p_time, bool p_seeked, int p_depth);
	// Pushes the active clips of one animation track. In continuous playback, a clip left
	// during the step with no clip of the track active now is pushed once at its end, so a
	// frame that jumps past the end still applies the final pose and the keys up to the end.
	// Uses TrackBinding::last_clip (the later active clip of the previous evaluation, or -1).
	void _evaluate_animation_track(const SequenceAnimationTrack *p_track, double p_prev, double p_lookup_time, double p_time, bool p_seeked);
	// Pushes one clip: weighted lookups at `p_lookup_time`, local time from `p_time` clamped
	// to the clip end for a non-looping source (`p_lookup_time` for a looping one, whose exact
	// end would wrap to frame 0). The delta is the local advance since `p_prev`, 0 if seeked.
	void _push_animation_clip(TrackBinding &r_binding, const SequenceAnimationClip *p_clip, real_t p_weight, double p_prev, double p_lookup_time, double p_time, bool p_seeked);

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
	// Order: clear every mixer's instances, push the instances of every animation track
	// (sub-sequences included), apply each mixer, (Task 6: camera cuts, audio), then events.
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

	void set_quit_on_finish(bool p_quit);
	bool get_quit_on_finish() const;

	// Setting `current_time` is a seek without events. It is not saved with the scene.
	void set_current_time(double p_time);
	double get_current_time() const;

	// `-1` resumes from `current_time` (from 0 if that is the end); any other value starts there.
	// Emits `started` if the player was not already playing. Keys at exactly 0 fire when
	// playback starts at 0: from a stopped (or never played) player, from the end, or with an
	// explicit `play(0)`; not when resuming after a pause at 0.
	void play(double p_from = -1.0);
	void pause();
	void stop();
	// Clamped to `[0, length]`; does not change the playing state. With `p_fire_events`, a
	// forward seek emits the keys in `(current_time, p_time]`; a backward seek emits nothing.
	void seek(double p_time, bool p_fire_events = false);
	void advance(double p_delta);
	bool is_playing() const;
};

VARIANT_ENUM_CAST(SequencePlayer::ProcessCallback);

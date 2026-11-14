/**************************************************************************/
/*  sequence_player.cpp                                                   */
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

#include "sequence_player.h"

#include "sequence_mixer.h"

#include "core/config/engine.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/animation.h"

double SequencePlayer::_get_length() const {
	return sequence.is_valid() ? sequence->get_length() : 0.0;
}

void SequencePlayer::_update_processing() {
	// The editor dock drives the clock itself, so the player never self-processes there.
	const bool run = playing && !Engine::get_singleton()->is_editor_hint();
	set_process_internal(run && process_callback == PROCESS_CALLBACK_IDLE);
	set_physics_process_internal(run && process_callback == PROCESS_CALLBACK_PHYSICS);
}

void SequencePlayer::_restore_state() {
	// Task 6: restore the previous camera, stop audio and re-activate source mixers.
}

// Binding

void SequencePlayer::_on_sequence_changed() {
	bindings_dirty = true;
}

void SequencePlayer::_unwatch_sequences() {
	const Callable on_changed = callable_mp(this, &SequencePlayer::_on_sequence_changed);
	for (const ObjectID &id : watched_sequences) {
		Sequence *watched = ObjectDB::get_instance<Sequence>(id);
		if (watched) {
			watched->disconnect_changed(on_changed);
		}
	}
	watched_sequences.clear();
}

SequenceMixer *SequencePlayer::_get_mixer(AnimationMixer *p_source, HashMap<ObjectID, ObjectID> &r_old_mixers) {
	const ObjectID source_id = p_source->get_instance_id();
	if (const ObjectID *existing = mixers.getptr(source_id)) {
		return ObjectDB::get_instance<SequenceMixer>(*existing);
	}

	// Reuse the previous bind's mixer for this source, so its caches survive a rebind.
	SequenceMixer *mixer = nullptr;
	if (const ObjectID *old = r_old_mixers.getptr(source_id)) {
		mixer = ObjectDB::get_instance<SequenceMixer>(*old);
		r_old_mixers.erase(source_id);
	}
	if (!mixer) {
		mixer = memnew(SequenceMixer);
		add_child(mixer, false, INTERNAL_MODE_BACK);
	}
	mixers.insert(source_id, mixer->get_instance_id());
	return mixer;
}

void SequencePlayer::_bind_sequence(const Ref<Sequence> &p_sequence, Node *p_root, HashSet<ObjectID> &r_visited, HashMap<ObjectID, ObjectID> &r_old_mixers, HashMap<ObjectID, Vector<StringName>> &r_used) {
	// Each sequence is bound once even if several clips use it (or a cycle leads back to it):
	// its tracks resolve against the same root node wherever it appears.
	const ObjectID sequence_id = p_sequence->get_instance_id();
	if (r_visited.has(sequence_id)) {
		return;
	}
	r_visited.insert(sequence_id);
	// Watched here rather than forwarded by the clips: a forwarding chain would recurse
	// forever through a cyclic sequence.
	p_sequence->connect_changed(callable_mp(this, &SequencePlayer::_on_sequence_changed));
	watched_sequences.push_back(sequence_id);

	for (int i = 0; i < p_sequence->get_track_count(); i++) {
		const Ref<SequenceTrack> track = p_sequence->get_track(i);
		if (track.is_null()) {
			continue;
		}
		TrackBinding binding;

		if (const SequenceAnimationTrack *animation_track = Object::cast_to<SequenceAnimationTrack>(track.ptr())) {
			Node *node = p_root ? p_root->get_node_or_null(animation_track->get_mixer()) : nullptr;
			AnimationMixer *source = Object::cast_to<AnimationMixer>(node);
			// Unresolved or wrong type: left unbound, the clips are skipped (Task 6 warns). Our own
			// internal mixers are never sources.
			if (source && !Object::cast_to<SequenceMixer>(source)) {
				binding.target = source->get_instance_id();
				binding.mixer = _get_mixer(source, r_old_mixers);
				Vector<StringName> &used = r_used[binding.target];
				for (int j = 0; j < animation_track->get_clip_count(); j++) {
					const Ref<SequenceAnimationClip> clip = animation_track->get_clip(j);
					if (clip.is_valid() && clip->get_animation() != StringName() && !used.has(clip->get_animation())) {
						used.push_back(clip->get_animation());
					}
				}
			}
		} else if (const SequenceSubSequenceTrack *sub_track = Object::cast_to<SequenceSubSequenceTrack>(track.ptr())) {
			for (int j = 0; j < sub_track->get_clip_count(); j++) {
				const Ref<SequenceSubSequenceClip> clip = sub_track->get_clip(j);
				if (clip.is_valid() && clip->get_sequence().is_valid()) {
					_bind_sequence(clip->get_sequence(), p_root, r_visited, r_old_mixers, r_used);
				}
			}
		}

		bindings.insert(track->get_instance_id(), binding);
	}
}

void SequencePlayer::_rebind() {
	bindings_dirty = false;
	_unwatch_sequences();
	bindings.clear();
	HashMap<ObjectID, ObjectID> old_mixers(mixers);
	mixers.clear();

	if (sequence.is_valid()) {
		Node *root = is_inside_tree() ? get_node_or_null(root_node) : nullptr;
		HashSet<ObjectID> visited;
		HashMap<ObjectID, Vector<StringName>> used; // Animation names per source mixer.
		_bind_sequence(sequence, root, visited, old_mixers, used);

		for (const KeyValue<ObjectID, ObjectID> &E : mixers) {
			SequenceMixer *mixer = ObjectDB::get_instance<SequenceMixer>(E.value);
			// set_used_animations() re-mirrors only if the set changed (a new mixer has no source
			// yet, so that mirror is empty); set_source() then always re-mirrors and recomputes the
			// root node, which the mixer does not track. A reused mixer whose set changed is thus
			// mirrored twice per rebind; rebinds are rare, so this is accepted.
			mixer->set_used_animations(used[E.key]);
			mixer->set_source(ObjectDB::get_instance<AnimationMixer>(E.key));
		}
	}

	// Mixers no track uses any more. Deferred: a rebind can run inside a handler while an
	// outer evaluation is still on the stack.
	for (const KeyValue<ObjectID, ObjectID> &E : old_mixers) {
		SequenceMixer *mixer = ObjectDB::get_instance<SequenceMixer>(E.value);
		if (mixer) {
			remove_child(mixer);
			mixer->queue_free();
		}
	}
}

// Evaluation

bool SequencePlayer::_is_unchanged(ObjectID p_self, uint64_t p_generation) {
	const SequencePlayer *player = ObjectDB::get_instance<SequencePlayer>(p_self);
	return player && player->generation == p_generation;
}

bool SequencePlayer::_emit_checked(const StringName &p_signal) {
	const ObjectID self = get_instance_id();
	const uint64_t current = generation;
	emit_signal(p_signal);
	return _is_unchanged(self, current);
}

void SequencePlayer::_push_animation_clip(TrackBinding &r_binding, const SequenceAnimationClip *p_clip, real_t p_weight, double p_prev, double p_lookup_time, double p_time, bool p_seeked) {
	const StringName animation_name = p_clip->get_animation();
	const Ref<Animation> &animation = r_binding.mixer->get_animation_or_null(animation_name);
	if (animation.is_null()) {
		return; // Not in the source.
	}
	const double animation_length = animation->get_length();
	const bool loops = animation->get_loop_mode() != Animation::LOOP_NONE;
	// A non-looping source lands exactly on its last frame at the clip end (as AnimationPlayer
	// does), so the final pose and the keys at the animation end apply. A looping source keeps
	// the lookup time: its exact end would wrap to frame 0.
	const double time = loops ? p_lookup_time : MIN(p_time, p_clip->get_end());
	const double local_time = p_clip->get_local_time(time, animation_length, loops);

	double delta = 0.0;
	if (!p_seeked) {
		// The local-time advance of this step, counted from the clip start if the clip began
		// during it. A held last frame does not advance.
		const double from = CLAMP(p_prev, p_clip->get_start(), time);
		delta = loops ? (time - from) * p_clip->get_speed() : local_time - p_clip->get_local_time(from, animation_length, false);
	}
	r_binding.mixer->push_instance(animation_name, local_time, delta, p_weight, p_seeked);
}

void SequencePlayer::_evaluate_animation_track(const SequenceAnimationTrack *p_track, double p_prev, double p_lookup_time, double p_time, bool p_seeked) {
	TrackBinding *binding = bindings.getptr(p_track->get_instance_id());
	if (!binding || !binding->mixer) {
		return; // Unresolved path.
	}
	if (!ObjectDB::get_instance(binding->target)) {
		bindings_dirty = true; // The source was freed: rebind on the next evaluation.
		return;
	}

	// Clips are looked up (and weighted) at the lookup time: at the true end of a clip its
	// ramp-out would be 0 and a crossfade complete.
	SequenceAnimationTrack::ActiveClip active[2];
	const int count = p_track->get_active_clips(p_lookup_time, active);
	const int previous = binding->last_clip;
	binding->last_clip = count > 0 ? active[count - 1].index : -1;
	for (int i = 0; i < count; i++) {
		const Ref<SequenceClip> clip_ref = p_track->get_clip(active[i].index);
		if (const SequenceAnimationClip *clip = Object::cast_to<SequenceAnimationClip>(clip_ref.ptr())) {
			_push_animation_clip(*binding, clip, active[i].weight, p_prev, p_lookup_time, p_time, p_seeked);
		}
	}

	// Leaving a clip during continuous playback, with no clip of the track active now: apply
	// it once more at its end, so its final pose and the keys between the previous time and
	// its end are not skipped by a frame that jumps past the end.
	if (count > 0 || previous < 0 || p_seeked || previous >= p_track->get_clip_count()) {
		return;
	}
	const Ref<SequenceClip> clip_ref = p_track->get_clip(previous);
	const SequenceAnimationClip *clip = Object::cast_to<SequenceAnimationClip>(clip_ref.ptr());
	if (!clip || clip->get_end() <= p_prev || clip->get_end() > p_time) {
		return;
	}
	const double end_lookup_time = clip->get_end() - CMP_EPSILON;
	const int end_count = p_track->get_active_clips(end_lookup_time, active);
	for (int i = 0; i < end_count; i++) {
		if (active[i].index == previous) {
			_push_animation_clip(*binding, clip, active[i].weight, p_prev, end_lookup_time, clip->get_end(), false);
		}
	}
}

void SequencePlayer::_evaluate_sequence(const Ref<Sequence> &p_sequence, double p_prev, double p_time, bool p_seeked, int p_depth) {
	if (p_depth >= MAX_SUB_SEQUENCE_DEPTH) {
		return;
	}
	const double length = p_sequence->get_length();
	const double lookup_time = MIN(p_time, length - CMP_EPSILON);
	const double time = MIN(p_time, length);
	const double prev = MIN(p_prev, time);

	const int track_count = p_sequence->get_track_count();
	for (int i = 0; i < track_count; i++) {
		const Ref<SequenceTrack> track = p_sequence->get_track(i);
		if (track.is_null() || !track->is_enabled()) {
			continue;
		}

		if (const SequenceAnimationTrack *animation_track = Object::cast_to<SequenceAnimationTrack>(track.ptr())) {
			_evaluate_animation_track(animation_track, prev, lookup_time, time, p_seeked);
		} else if (const SequenceSubSequenceTrack *sub_track = Object::cast_to<SequenceSubSequenceTrack>(track.ptr())) {
			const int index = sub_track->find_clip_at(lookup_time);
			if (index < 0) {
				continue;
			}
			const Ref<SequenceClip> clip_ref = sub_track->get_clip(index);
			const SequenceSubSequenceClip *clip = Object::cast_to<SequenceSubSequenceClip>(clip_ref.ptr());
			if (!clip) {
				continue;
			}
			const Ref<Sequence> child = clip->get_sequence();
			if (child.is_null()) {
				continue;
			}
			// The true time, clamped into the clip: the child applies its own lookup epsilon.
			const double clip_time = MIN(time, clip->get_end());
			const double child_time = clip->get_local_time(clip_time);
			const double child_prev = clip->get_local_time(CLAMP(prev, clip->get_start(), clip_time));
			_evaluate_sequence(child, child_prev, child_time, p_seeked, p_depth + 1);
		}
	}
}

void SequencePlayer::_collect_events(const Sequence *p_sequence, double p_from, double p_to, const EventMapping &p_map, int p_depth, uint32_t &r_order) {
	if (p_depth >= MAX_SUB_SEQUENCE_DEPTH) {
		return;
	}
	const double length = p_sequence->get_length();

	// The part of the range this sequence can contribute, in its local time. Widened against
	// rounding: whether a key fires is decided below on its mapped top-level time, the same
	// value on every evaluation, so consecutive ranges fire it exactly once.
	const double begin = MAX(p_from, p_map.window_begin);
	const double end = MIN(p_to, p_map.window_end);
	if (begin > end) {
		return;
	}
	const double local_from = (begin - p_map.base) / p_map.scale - CMP_EPSILON;
	const double local_to = MIN((end - p_map.base) / p_map.scale + CMP_EPSILON, length);

	const int track_count = p_sequence->get_track_count();
	for (int i = 0; i < track_count; i++) {
		const Ref<SequenceTrack> track = p_sequence->get_track(i);
		if (track.is_null() || !track->is_enabled()) {
			continue;
		}

		if (const SequenceEventTrack *event_track = Object::cast_to<SequenceEventTrack>(track.ptr())) {
			key_indices.clear();
			event_track->get_keys_in_range(local_from, local_to, key_indices);
			for (const int key : key_indices) {
				const double key_time = event_track->get_key_time(key);
				const double time = p_map.base + p_map.scale * key_time;
				if (time <= p_from || time > p_to || time < p_map.window_begin || time >= p_map.window_end) {
					continue;
				}
				PendingEvent pending;
				pending.time = time;
				pending.order = r_order++;
				pending.track = event_track->get_instance_id();
				pending.key = key;
				pending.key_time = key_time;
				pending.name = event_track->get_key_name(key);
				pending_events.push_back(pending);
			}
		} else if (const SequenceSubSequenceTrack *sub_track = Object::cast_to<SequenceSubSequenceTrack>(track.ptr())) {
			// Every clip overlapping the range, not just the active one: a long frame can cross
			// several. Clips do not overlap on this track, so none before the last one starting
			// at or before the range start can reach into it.
			int first = 0;
			int high = sub_track->get_clip_count();
			while (first < high) {
				const int mid = first + (high - first) / 2;
				if (sub_track->get_clip(mid)->get_start() <= local_from) {
					first = mid + 1;
				} else {
					high = mid;
				}
			}
			for (int j = MAX(first - 1, 0); j < sub_track->get_clip_count(); j++) {
				const Ref<SequenceClip> clip_ref = sub_track->get_clip(j);
				const SequenceSubSequenceClip *clip = Object::cast_to<SequenceSubSequenceClip>(clip_ref.ptr());
				if (!clip) {
					continue;
				}
				if (clip->get_start() >= length || p_map.base + p_map.scale * clip->get_start() > p_to) {
					break; // Sorted by start: this clip and the later ones are past the range or never play.
				}
				const Ref<Sequence> child = clip->get_sequence();
				if (child.is_null()) {
					continue;
				}
				EventMapping child_map;
				child_map.window_begin = MAX(p_map.window_begin, p_map.base + p_map.scale * clip->get_start());
				child_map.window_end = MIN(p_map.window_end, p_map.base + p_map.scale * MIN(clip->get_end(), length));
				if (child_map.window_begin >= child_map.window_end || child_map.window_end <= p_from) {
					continue;
				}
				// parent = start + (child - offset) / speed.
				child_map.scale = p_map.scale / clip->get_speed();
				child_map.base = p_map.base + p_map.scale * clip->get_start() - child_map.scale * clip->get_offset();
				_collect_events(child.ptr(), p_from, p_to, child_map, p_depth + 1, r_order);
			}
		}
	}
}

bool SequencePlayer::_fire_events(const Sequence *p_sequence, double p_from, double p_to, ObjectID p_self, uint64_t p_evaluation) {
	pending_events.clear();
	uint32_t order = 0;
	_collect_events(p_sequence, p_from, p_to, EventMapping(), 0, order);
	pending_events.sort(); // In place: by time, then track order.

	for (uint32_t i = 0; i < pending_events.size(); i++) {
		const PendingEvent pending = pending_events[i];
		// A handler may have edited the sequence: skip keys that were removed or moved.
		const SequenceEventTrack *track = ObjectDB::get_instance<SequenceEventTrack>(pending.track);
		if (!track || pending.key >= track->get_key_count() || track->get_key_time(pending.key) != pending.key_time || track->get_key_name(pending.key) != pending.name) {
			continue;
		}
		emit_signal(SNAME("event"), pending.name, track->get_key_args(pending.key));
		if (!_is_unchanged(p_self, p_evaluation)) {
			return false; // A handler took over or freed the player; `pending_events` may be reused.
		}
	}
	return true;
}

bool SequencePlayer::_evaluate(double p_prev_time, double p_time, bool p_seeked, bool p_fire_events) {
	const uint64_t evaluation = ++generation;
	if (sequence.is_null()) {
		return true;
	}
	const ObjectID self = get_instance_id();
	const Ref<Sequence> evaluated = sequence; // Kept alive if a handler replaces it.

	if (is_inside_tree()) {
		// Bindings hold raw mixer pointers: verify the mixers first (someone may have freed one).
		if (!bindings_dirty) {
			for (const KeyValue<ObjectID, ObjectID> &E : mixers) {
				if (!ObjectDB::get_instance(E.value)) {
					bindings_dirty = true;
					break;
				}
			}
		}
		if (bindings_dirty) {
			_rebind();
		}

		for (const KeyValue<ObjectID, ObjectID> &E : mixers) {
			ObjectDB::get_instance<SequenceMixer>(E.value)->clear_instances(); // Verified above.
		}
		_evaluate_sequence(evaluated, p_prev_time, p_time, p_seeked, 0);
		for (const KeyValue<ObjectID, ObjectID> &E : mixers) {
			// Looked up again: a script setter run by an earlier mixer's apply() may free one.
			SequenceMixer *mixer = ObjectDB::get_instance<SequenceMixer>(E.value);
			if (!mixer) {
				bindings_dirty = true;
				continue;
			}
			mixer->apply();
			// Such a setter may also have taken over or freed the player.
			if (!_is_unchanged(self, evaluation)) {
				return false;
			}
		}
	}

	// Task 6: camera cuts, then audio.

	// An empty range fires nothing; so does a backward seek.
	if (p_fire_events && p_time > p_prev_time) {
		return _fire_events(evaluated.ptr(), p_prev_time, p_time, self, evaluation);
	}
	return true;
}

void SequencePlayer::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			bindings_dirty = true;
		} break;

		case NOTIFICATION_EXIT_TREE: {
			// Paths may resolve differently in the next tree; stop listening until then.
			_unwatch_sequences();
			bindings_dirty = true;
		} break;

		case NOTIFICATION_READY: {
			if (autoplay && !Engine::get_singleton()->is_editor_hint() && sequence.is_valid()) {
				play();
			}
		} break;

		case NOTIFICATION_INTERNAL_PROCESS: {
			if (process_callback == PROCESS_CALLBACK_IDLE) {
				advance(get_process_delta_time());
			}
		} break;

		case NOTIFICATION_INTERNAL_PHYSICS_PROCESS: {
			if (process_callback == PROCESS_CALLBACK_PHYSICS) {
				advance(get_physics_process_delta_time());
			}
		} break;
	}
}

void SequencePlayer::set_sequence(const Ref<Sequence> &p_sequence) {
	if (sequence == p_sequence) {
		return;
	}
	if (p_sequence.is_valid()) {
		ERR_FAIL_COND_MSG(p_sequence->has_cycle(), "Cannot assign a sequence that contains itself through its sub-sequence clips.");
	}
	sequence = p_sequence;
	_unwatch_sequences();
	bindings_dirty = true;
	generation++;
	if (sequence.is_null() && playing) {
		playing = false;
		_update_processing();
	}
	current_time = MIN(current_time, _get_length());
}

Ref<Sequence> SequencePlayer::get_sequence() const {
	return sequence;
}

void SequencePlayer::set_root_node(const NodePath &p_path) {
	root_node = p_path;
	bindings_dirty = true;
}

NodePath SequencePlayer::get_root_node() const {
	return root_node;
}

void SequencePlayer::set_autoplay(bool p_autoplay) {
	autoplay = p_autoplay;
}

bool SequencePlayer::get_autoplay() const {
	return autoplay;
}

void SequencePlayer::set_loop(bool p_loop) {
	loop = p_loop;
}

bool SequencePlayer::get_loop() const {
	return loop;
}

void SequencePlayer::set_speed_scale(double p_speed_scale) {
	speed_scale = MAX(0.0, p_speed_scale);
}

double SequencePlayer::get_speed_scale() const {
	return speed_scale;
}

void SequencePlayer::set_process_callback(ProcessCallback p_mode) {
	process_callback = p_mode;
	_update_processing();
}

SequencePlayer::ProcessCallback SequencePlayer::get_process_callback() const {
	return process_callback;
}

void SequencePlayer::set_quit_on_finish(bool p_quit) {
	quit_on_finish = p_quit;
}

bool SequencePlayer::get_quit_on_finish() const {
	return quit_on_finish;
}

void SequencePlayer::set_current_time(double p_time) {
	seek(p_time, false);
}

double SequencePlayer::get_current_time() const {
	return current_time;
}

void SequencePlayer::play(double p_from) {
	ERR_FAIL_COND_MSG(sequence.is_null(), "Cannot play a SequencePlayer without a sequence.");

	const double length = _get_length();
	const double prev_time = MIN(current_time, length);
	const bool fire_events = !Engine::get_singleton()->is_editor_hint();
	const bool was_playing = playing;

	bool explicit_from = false;
	bool from_start = false; // Playback begins at the very start: keys at exactly 0 fire.
	if (p_from >= 0.0) {
		explicit_from = true;
		current_time = MIN(p_from, length);
		from_start = current_time == 0.0;
	} else {
		if (playing) {
			return; // Already resumed.
		}
		from_start = at_start;
		if (current_time >= length) {
			current_time = 0.0;
			from_start = true;
		}
		// Resuming after a pause at 0 is not a start, so keys at 0 do not fire a second time.
		from_start = from_start && current_time == 0.0;
	}

	playing = true;
	at_start = false;
	generation++;
	_update_processing();
	if (!was_playing && !_emit_checked(SNAME("started"))) {
		return; // A handler stopped, sought, restarted or freed the player.
	}

	if (from_start) {
		_evaluate(-1.0, 0.0, false, fire_events);
	} else if (explicit_from) {
		_evaluate(prev_time, current_time, true, false);
	}
}

void SequencePlayer::pause() {
	// Does not bump `generation`: the keys a step already crossed still fire when a handler
	// pauses, and a paused end frame simply holds.
	playing = false;
	_update_processing();
}

void SequencePlayer::stop() {
	playing = false;
	_update_processing();
	current_time = 0.0;
	at_start = true;
	generation++;
	_restore_state();
}

void SequencePlayer::seek(double p_time, bool p_fire_events) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_time), "Cannot seek to NaN.");
	const double length = _get_length();
	const double prev_time = MIN(current_time, length); // The sequence may have been shortened.
	current_time = CLAMP(p_time, 0.0, length);
	if (current_time == 0.0) {
		at_start = true; // Back at the start: a later play() fires the keys at 0.
	}
	_evaluate(prev_time, current_time, true, p_fire_events && !Engine::get_singleton()->is_editor_hint());
}

void SequencePlayer::advance(double p_delta) {
	if (!playing || sequence.is_null()) {
		return;
	}

	const bool editor = Engine::get_singleton()->is_editor_hint();
	const double length = sequence->get_length();
	const double prev_time = MIN(current_time, length); // The sequence may have been shortened.
	double step = MAX(0.0, p_delta) * speed_scale;
	if (Math::is_nan(step)) {
		step = 0.0; // A NaN delta, or an infinite speed_scale times a zero delta.
	}
	const double time = prev_time + step;

	if (time < length) {
		current_time = time;
		_evaluate(prev_time, time, false, !editor);
		return;
	}

	// The final frame is always evaluated at exactly `length`.
	current_time = length;
	if (!_evaluate(prev_time, length, false, !editor)) {
		return; // A handler took over (stop, seek, play) or freed the player: its state stands.
	}
	if (!playing) {
		return; // Paused from a handler: hold the end frame.
	}

	if (loop && length > 0.0) {
		// Keep the overshoot: 2.5 on a 2 s sequence wraps to 0.5. Overshoots of several lengths
		// skip the intermediate laps; an infinite step wraps to 0.
		const double wrapped = Math::is_finite(time) ? Math::fposmod(time, length) : 0.0;
		current_time = wrapped;
		_evaluate(-1.0, wrapped, false, !editor);
		return;
	}

	playing = false;
	_update_processing();
	if (!editor) {
		if (!_emit_checked(SNAME("finished"))) {
			return; // A handler restarted, sought or freed the player: do not quit.
		}
		if (quit_on_finish && !playing && is_inside_tree()) {
			get_tree()->quit();
		}
	}
}

bool SequencePlayer::is_playing() const {
	return playing;
}

void SequencePlayer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_sequence", "sequence"), &SequencePlayer::set_sequence);
	ClassDB::bind_method(D_METHOD("get_sequence"), &SequencePlayer::get_sequence);
	ClassDB::bind_method(D_METHOD("set_root_node", "path"), &SequencePlayer::set_root_node);
	ClassDB::bind_method(D_METHOD("get_root_node"), &SequencePlayer::get_root_node);
	ClassDB::bind_method(D_METHOD("set_autoplay", "autoplay"), &SequencePlayer::set_autoplay);
	ClassDB::bind_method(D_METHOD("get_autoplay"), &SequencePlayer::get_autoplay);
	ClassDB::bind_method(D_METHOD("set_loop", "loop"), &SequencePlayer::set_loop);
	ClassDB::bind_method(D_METHOD("get_loop"), &SequencePlayer::get_loop);
	ClassDB::bind_method(D_METHOD("set_speed_scale", "speed_scale"), &SequencePlayer::set_speed_scale);
	ClassDB::bind_method(D_METHOD("get_speed_scale"), &SequencePlayer::get_speed_scale);
	ClassDB::bind_method(D_METHOD("set_process_callback", "mode"), &SequencePlayer::set_process_callback);
	ClassDB::bind_method(D_METHOD("get_process_callback"), &SequencePlayer::get_process_callback);
	ClassDB::bind_method(D_METHOD("set_quit_on_finish", "quit"), &SequencePlayer::set_quit_on_finish);
	ClassDB::bind_method(D_METHOD("get_quit_on_finish"), &SequencePlayer::get_quit_on_finish);
	ClassDB::bind_method(D_METHOD("set_current_time", "time"), &SequencePlayer::set_current_time);
	ClassDB::bind_method(D_METHOD("get_current_time"), &SequencePlayer::get_current_time);

	ClassDB::bind_method(D_METHOD("play", "from"), &SequencePlayer::play, DEFVAL(-1.0));
	ClassDB::bind_method(D_METHOD("pause"), &SequencePlayer::pause);
	ClassDB::bind_method(D_METHOD("stop"), &SequencePlayer::stop);
	ClassDB::bind_method(D_METHOD("seek", "time", "fire_events"), &SequencePlayer::seek, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("advance", "delta"), &SequencePlayer::advance);
	ClassDB::bind_method(D_METHOD("is_playing"), &SequencePlayer::is_playing);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "sequence", PROPERTY_HINT_RESOURCE_TYPE, "Sequence"), "set_sequence", "get_sequence");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "root_node"), "set_root_node", "get_root_node");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "autoplay"), "set_autoplay", "get_autoplay");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "loop"), "set_loop", "get_loop");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed_scale", PROPERTY_HINT_RANGE, "0,4,0.001,or_greater,suffix:x"), "set_speed_scale", "get_speed_scale");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "process_callback", PROPERTY_HINT_ENUM, "Idle,Physics,Manual"), "set_process_callback", "get_process_callback");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "current_time", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_current_time", "get_current_time");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "quit_on_finish"), "set_quit_on_finish", "get_quit_on_finish");

	ADD_SIGNAL(MethodInfo("started"));
	ADD_SIGNAL(MethodInfo("finished"));
	ADD_SIGNAL(MethodInfo("cut_changed", PropertyInfo(Variant::OBJECT, "camera", PROPERTY_HINT_RESOURCE_TYPE, "Node")));
	ADD_SIGNAL(MethodInfo("event", PropertyInfo(Variant::STRING_NAME, "name"), PropertyInfo(Variant::ARRAY, "args")));

	BIND_ENUM_CONSTANT(PROCESS_CALLBACK_IDLE);
	BIND_ENUM_CONSTANT(PROCESS_CALLBACK_PHYSICS);
	BIND_ENUM_CONSTANT(PROCESS_CALLBACK_MANUAL);
}

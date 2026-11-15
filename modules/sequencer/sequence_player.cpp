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
#include "scene/2d/audio_stream_player_2d.h"
#include "scene/2d/camera_2d.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/resources/animation.h"

#ifndef _3D_DISABLED
#include "scene/3d/audio_stream_player_3d.h"
#include "scene/3d/camera_3d.h"
#endif // _3D_DISABLED

// Calls `p_func` with the node cast to the audio player class it is, and returns whether it
// is one. The three classes share their playback API but no base class.
template <typename F>
static bool _with_audio_player(Node *p_node, F &&p_func) {
	if (AudioStreamPlayer *player = Object::cast_to<AudioStreamPlayer>(p_node)) {
		p_func(player);
		return true;
	}
	if (AudioStreamPlayer2D *player = Object::cast_to<AudioStreamPlayer2D>(p_node)) {
		p_func(player);
		return true;
	}
#ifndef _3D_DISABLED
	if (AudioStreamPlayer3D *player = Object::cast_to<AudioStreamPlayer3D>(p_node)) {
		p_func(player);
		return true;
	}
#endif // _3D_DISABLED
	return false;
}

static bool _is_audio_player(const Node *p_node) {
	return Object::cast_to<AudioStreamPlayer>(p_node) || Object::cast_to<AudioStreamPlayer2D>(p_node)
#ifndef _3D_DISABLED
			|| Object::cast_to<AudioStreamPlayer3D>(p_node)
#endif // _3D_DISABLED
			;
}

static bool _is_camera(const Node *p_node) {
	return Object::cast_to<Camera2D>(p_node)
#ifndef _3D_DISABLED
			|| Object::cast_to<Camera3D>(p_node)
#endif // _3D_DISABLED
			;
}

// (Re)starts the stream at `p_position`. The previous playback is stopped first: with a
// polyphony above 1 the player would otherwise layer the two. Past the end of a stream of
// known length there is nothing left to play.
template <typename T>
static void _play_stream_at(T *p_player, const Ref<AudioStream> &p_stream, double p_position) {
	p_player->stop();
	const double length = p_stream->get_length();
	if (length <= 0.0 || p_position < length) {
		p_player->play(p_position);
	}
}

static String _track_label(const SequenceTrack *p_track) {
	return p_track->get_track_name().is_empty() ? p_track->get_class() : p_track->get_track_name();
}

SequencePlayer::SourceSuspensionMap *SequencePlayer::source_suspensions = nullptr;
LocalVector<ObjectID> *SequencePlayer::camera_holders = nullptr;

double SequencePlayer::_get_length() const {
	return sequence.is_valid() ? sequence->get_length() : 0.0;
}

void SequencePlayer::_update_processing() {
	// The editor dock drives the clock itself, so the player never self-processes there.
	const bool run = playing && !Engine::get_singleton()->is_editor_hint();
	set_process_internal(run && process_callback == PROCESS_CALLBACK_IDLE);
	set_physics_process_internal(run && process_callback == PROCESS_CALLBACK_PHYSICS);
}

void SequencePlayer::_reset_clip_state() {
	for (KeyValue<ObjectID, TrackBinding> &E : bindings) {
		E.value.last_clip = -1;
	}
}

void SequencePlayer::restore_scene_state() {
	// Everything is taken out of the members before acting: restoring runs user code (camera
	// notifications, signals) that may play, stop or restore again. The emptied vectors are put
	// back afterwards, if nothing refilled them, to keep their capacity.
	cut_camera = ObjectID();
	const bool restore_2d = saved_camera_2d;
	const ObjectID previous_2d = previous_camera_2d;
	const ObjectID last_2d = last_camera_2d;
	saved_camera_2d = false;
	previous_camera_2d = ObjectID();
	last_camera_2d = ObjectID();
#ifndef _3D_DISABLED
	const bool restore_3d = saved_camera_3d;
	const ObjectID previous_3d = previous_camera_3d;
	const bool previous_3d_was_current = previous_camera_3d_was_current;
	const ObjectID last_3d = last_camera_3d;
	saved_camera_3d = false;
	previous_camera_3d = ObjectID();
	previous_camera_3d_was_current = false;
	last_camera_3d = ObjectID();
	LocalVector<CameraFlag> flags = std::move(cut_camera_flags);
#endif // _3D_DISABLED
	LocalVector<AudioVoice> voices = std::move(audio_voices);
	LocalVector<ObjectID> sources = std::move(suspended_sources);

	// Players that recorded this player's cut camera as the one to restore take this player's
	// previous camera instead: that cut camera is a cinematic one, and once this player is done
	// the camera from before it is the one to go back to. With several players cutting on one
	// viewport, whichever stops last then puts back the camera from before any cut.
	_release_cameras();
	if (camera_holders) {
		for (const ObjectID &id : *camera_holders) {
			SequencePlayer *other = ObjectDB::get_instance<SequencePlayer>(id);
			if (!other) {
				continue;
			}
			if (restore_2d && last_2d.is_valid() && other->saved_camera_2d && other->previous_camera_2d == last_2d) {
				other->previous_camera_2d = previous_2d;
			}
#ifndef _3D_DISABLED
			if (restore_3d && last_3d.is_valid() && other->saved_camera_3d && other->previous_camera_3d == last_3d) {
				other->previous_camera_3d = previous_3d;
				other->previous_camera_3d_was_current = previous_3d_was_current;
			}
#endif // _3D_DISABLED
		}
	}

	// Audio: stop what this player started; give the players their own stream, volume and pitch
	// back unless something else assigned a stream since.
	for (const AudioVoice &voice : voices) {
		Node *node = ObjectDB::get_instance<Node>(voice.player);
		if (!node) {
			continue;
		}
		_with_audio_player(node, [&](auto *p_player) {
			if (voice.clip.is_valid()) {
				p_player->stop();
			}
			if (p_player->get_stream() == voice.assigned_stream) {
				p_player->set_volume_db(voice.original_volume_db);
				p_player->set_pitch_scale(voice.original_pitch_scale);
				if (voice.original_stream != voice.assigned_stream) {
					p_player->set_stream(voice.original_stream); // Last: it emits a signal.
				}
			}
		});
	}

	// Cameras. The viewport is given back while this player's last cut is still current:
	// otherwise another player (or the game) made a camera current since, and keeps it. A cut
	// camera that left the tree or was freed (e.g. its scene is being freed: the cameras after
	// the player leave first) still counts as this player's: the engine fell back to an arbitrary
	// camera, so the previous one is put back, unless the viewport now shows another running
	// player's cut.
	if (restore_2d) {
		Camera2D *last = ObjectDB::get_instance<Camera2D>(last_2d);
		Camera2D *previous = ObjectDB::get_instance<Camera2D>(previous_2d);
		bool owns_viewport = false;
		if (last && last->is_inside_tree()) {
			owns_viewport = last->is_current();
		} else if (previous && previous->is_inside_tree()) {
			const Camera2D *current = previous->get_viewport()->get_camera_2d();
			owns_viewport = !current || !_is_cut_of_other_player(current->get_instance_id());
		}
		if (owns_viewport) {
			if (previous) {
				if (previous->is_inside_tree() && previous->is_enabled() && !previous->is_current()) {
					previous->make_current();
				}
			} else if (previous_2d.is_null()) {
				// No camera was current: release the cut camera. Camera2D::clear_current() hands
				// the viewport to the next enabled Camera2D, if any (upstream offers no "none").
				last->clear_current();
			}
		}
	}
#ifndef _3D_DISABLED
	if (restore_3d) {
		// Read from the viewport: in the edited scene Camera3D::is_current() reads the flag.
		const auto is_viewport_camera = [](const Camera3D *p_camera) {
			return p_camera && p_camera->is_inside_tree() && p_camera->get_viewport()->get_camera_3d() == p_camera;
		};
		const Camera3D *last = ObjectDB::get_instance<Camera3D>(last_3d);
		// A previous camera whose own `current` flag was false (possible only in the edited
		// scene, where is_current() reads the flag) is not made current: that would set the
		// flag, which is saved with the scene.
		Camera3D *previous = ObjectDB::get_instance<Camera3D>(previous_3d);
		bool owns_viewport = false;
		if (last && last->is_inside_tree()) {
			owns_viewport = is_viewport_camera(last);
		} else if (previous && previous->is_inside_tree()) {
			const Camera3D *current = previous->get_viewport()->get_camera_3d();
			owns_viewport = !current || !_is_cut_of_other_player(current->get_instance_id());
		}
		if (owns_viewport && previous && previous->is_inside_tree() && previous_3d_was_current) {
			previous->make_current();
		}
		// Clear the `current` flag the cuts set on cameras that did not have it. Without the
		// enable_next fallback: with no previous camera, the viewport is left without one, as
		// before playback. A camera someone else made current since keeps its flag.
		for (const CameraFlag &flag : flags) {
			Camera3D *camera = ObjectDB::get_instance<Camera3D>(flag.camera);
			if (camera && !flag.was_current && flag.camera != previous_3d && (owns_viewport || !is_viewport_camera(camera))) {
				camera->clear_current(false);
			}
		}
	}
#endif // _3D_DISABLED

	// Source mixers.
	for (const ObjectID &source : sources) {
		_release_source(source);
	}

#ifndef _3D_DISABLED
	if (cut_camera_flags.is_empty()) {
		flags.clear();
		cut_camera_flags = std::move(flags);
	}
#endif // _3D_DISABLED
	if (audio_voices.is_empty()) {
		voices.clear();
		audio_voices = std::move(voices);
	}
	if (suspended_sources.is_empty()) {
		sources.clear();
		suspended_sources = std::move(sources);
	}
}

void SequencePlayer::_suspend_sources() {
	// Every suspension is counted before any source is deactivated: deactivating emits
	// `caches_cleared`, whose handlers may re-enter (the callers re-check `generation`) and stop
	// this or another player, so the loop below re-reads the size.
	const uint32_t first = suspended_sources.size();
	for (const KeyValue<ObjectID, ObjectID> &E : mixers) {
		const AnimationMixer *source = ObjectDB::get_instance<AnimationMixer>(E.key);
		if (!source || suspended_sources.has(E.key)) {
			continue;
		}
		suspended_sources.push_back(E.key);
		if (!source_suspensions) {
			source_suspensions = memnew(SourceSuspensionMap);
		}
		SourceSuspension *suspension = source_suspensions->getptr(E.key);
		if (!suspension) {
			SourceSuspension first_suspension;
			first_suspension.was_active = source->is_active();
			suspension = &source_suspensions->insert(E.key, first_suspension)->value;
		}
		suspension->count++;
	}
	for (uint32_t i = first; i < suspended_sources.size(); i++) {
		// Still suspended by someone (a handler may have released it meanwhile).
		const ObjectID id = suspended_sources[i];
		AnimationMixer *source = ObjectDB::get_instance<AnimationMixer>(id);
		if (source && source->is_active() && source_suspensions && source_suspensions->has(id)) {
			source->set_active(false);
		}
	}
}

void SequencePlayer::_release_source(ObjectID p_source) {
	SourceSuspension *suspension = source_suspensions ? source_suspensions->getptr(p_source) : nullptr;
	if (!suspension) {
		return;
	}
	suspension->count--;
	if (suspension->count > 0) {
		return; // Another player still drives it.
	}
	const bool was_active = suspension->was_active;
	source_suspensions->erase(p_source);
	if (source_suspensions->is_empty()) {
		memdelete(source_suspensions);
		source_suspensions = nullptr;
	}
	AnimationMixer *source = ObjectDB::get_instance<AnimationMixer>(p_source);
	if (source) {
		source->set_active(was_active); // Last: runs user code.
	}
}

void SequencePlayer::_hold_cameras() {
	if (holding_cameras) {
		return;
	}
	holding_cameras = true;
	if (!camera_holders) {
		camera_holders = memnew(LocalVector<ObjectID>);
	}
	camera_holders->push_back(get_instance_id());
}

bool SequencePlayer::_is_cut_of_other_player(ObjectID p_camera) const {
	if (!camera_holders) {
		return false;
	}
	for (const ObjectID &id : *camera_holders) {
		const SequencePlayer *other = ObjectDB::get_instance<SequencePlayer>(id);
		if (!other || other == this) {
			continue;
		}
		if (other->saved_camera_2d && other->last_camera_2d == p_camera) {
			return true;
		}
#ifndef _3D_DISABLED
		if (other->saved_camera_3d && other->last_camera_3d == p_camera) {
			return true;
		}
#endif // _3D_DISABLED
	}
	return false;
}

void SequencePlayer::_release_cameras() {
	if (!holding_cameras) {
		return;
	}
	holding_cameras = false;
	if (!camera_holders) {
		return;
	}
	camera_holders->erase(get_instance_id());
	if (camera_holders->is_empty()) {
		memdelete(camera_holders);
		camera_holders = nullptr;
	}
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
			// Unresolved or wrong type: left unbound, the clips are skipped (_collect_warnings()
			// reports it). Our own internal mixers are never sources.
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
		} else if (const SequenceAudioTrack *audio_track = Object::cast_to<SequenceAudioTrack>(track.ptr())) {
			Node *node = p_root ? p_root->get_node_or_null(audio_track->get_player()) : nullptr;
			if (_is_audio_player(node)) {
				binding.target = node->get_instance_id();
			}
		} else if (const SequenceCameraCutTrack *cut_track = Object::cast_to<SequenceCameraCutTrack>(track.ptr())) {
			binding.clip_targets.resize(cut_track->get_clip_count());
			for (int j = 0; j < cut_track->get_clip_count(); j++) {
				const Ref<SequenceCameraCutClip> clip = cut_track->get_clip(j);
				Node *node = clip.is_valid() && p_root ? p_root->get_node_or_null(clip->get_camera()) : nullptr;
				binding.clip_targets[j] = _is_camera(node) ? node->get_instance_id() : ObjectID();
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

void SequencePlayer::_collect_warnings(const Sequence *p_sequence, Node *p_root, HashSet<ObjectID> &r_visited, Vector<String> &r_warnings) const {
	const ObjectID sequence_id = p_sequence->get_instance_id();
	if (r_visited.has(sequence_id)) {
		return;
	}
	r_visited.insert(sequence_id);

	for (int i = 0; i < p_sequence->get_track_count(); i++) {
		const Ref<SequenceTrack> track = p_sequence->get_track(i);
		if (track.is_null()) {
			continue;
		}
		const String label = _track_label(track.ptr());

		if (const SequenceAnimationTrack *animation_track = Object::cast_to<SequenceAnimationTrack>(track.ptr())) {
			Node *node = p_root->get_node_or_null(animation_track->get_mixer());
			const AnimationMixer *source = Object::cast_to<AnimationMixer>(node);
			if (!node) {
				r_warnings.push_back(vformat(RTR("Track \"%s\": the mixer \"%s\" was not found."), label, animation_track->get_mixer()));
			} else if (!source || Object::cast_to<SequenceMixer>(node)) {
				r_warnings.push_back(vformat(RTR("Track \"%s\": \"%s\" is not an AnimationMixer (such as an AnimationPlayer)."), label, animation_track->get_mixer()));
			} else {
				for (int j = 0; j < animation_track->get_clip_count(); j++) {
					const Ref<SequenceAnimationClip> clip = animation_track->get_clip(j);
					if (clip.is_null()) {
						continue;
					}
					if (clip->get_animation() == StringName()) {
						r_warnings.push_back(vformat(RTR("Track \"%s\": the clip at %s s has no animation."), label, String::num(clip->get_start(), 3)));
					} else if (!source->has_animation(clip->get_animation())) {
						r_warnings.push_back(vformat(RTR("Track \"%s\": the animation \"%s\" was not found in \"%s\"."), label, clip->get_animation(), animation_track->get_mixer()));
					}
				}
			}
		} else if (const SequenceAudioTrack *audio_track = Object::cast_to<SequenceAudioTrack>(track.ptr())) {
			const Node *node = p_root->get_node_or_null(audio_track->get_player());
			if (!node) {
				r_warnings.push_back(vformat(RTR("Track \"%s\": the audio player \"%s\" was not found."), label, audio_track->get_player()));
			} else if (!_is_audio_player(node)) {
				r_warnings.push_back(vformat(RTR("Track \"%s\": \"%s\" is not an AudioStreamPlayer, AudioStreamPlayer2D or AudioStreamPlayer3D."), label, audio_track->get_player()));
			}
			for (int j = 0; j < audio_track->get_clip_count(); j++) {
				const Ref<SequenceAudioClip> clip = audio_track->get_clip(j);
				if (clip.is_valid() && clip->get_stream().is_null()) {
					r_warnings.push_back(vformat(RTR("Track \"%s\": the clip at %s s has no stream."), label, String::num(clip->get_start(), 3)));
				}
			}
		} else if (const SequenceCameraCutTrack *cut_track = Object::cast_to<SequenceCameraCutTrack>(track.ptr())) {
			for (int j = 0; j < cut_track->get_clip_count(); j++) {
				const Ref<SequenceCameraCutClip> clip = cut_track->get_clip(j);
				if (clip.is_null()) {
					continue;
				}
				const Node *node = p_root->get_node_or_null(clip->get_camera());
				if (!node) {
					r_warnings.push_back(vformat(RTR("Track \"%s\": the camera \"%s\" of the clip at %s s was not found."), label, clip->get_camera(), String::num(clip->get_start(), 3)));
				} else if (!_is_camera(node)) {
#ifndef _3D_DISABLED
					r_warnings.push_back(vformat(RTR("Track \"%s\": \"%s\" (the clip at %s s) is not a Camera2D or Camera3D."), label, clip->get_camera(), String::num(clip->get_start(), 3)));
#else
					r_warnings.push_back(vformat(RTR("Track \"%s\": \"%s\" (the clip at %s s) is not a Camera2D."), label, clip->get_camera(), String::num(clip->get_start(), 3)));
#endif // _3D_DISABLED
				} else if (Object::cast_to<Camera2D>(node) && !Object::cast_to<Camera2D>(node)->is_enabled()) {
					r_warnings.push_back(vformat(RTR("Track \"%s\": the Camera2D \"%s\" (the clip at %s s) is disabled and cannot be made current."), label, clip->get_camera(), String::num(clip->get_start(), 3)));
				}
			}
		} else if (const SequenceSubSequenceTrack *sub_track = Object::cast_to<SequenceSubSequenceTrack>(track.ptr())) {
			for (int j = 0; j < sub_track->get_clip_count(); j++) {
				const Ref<SequenceSubSequenceClip> clip = sub_track->get_clip(j);
				if (clip.is_valid() && clip->get_sequence().is_valid()) {
					_collect_warnings(clip->get_sequence().ptr(), p_root, r_visited, r_warnings);
				}
			}
		}

		// Saved data can hold overlaps the editor would refuse. Clips are sorted by start, so
		// the clips overlapping a clip's start are the earlier ones still running there.
		const int allowed = Object::cast_to<SequenceAnimationTrack>(track.ptr()) ? 2 : 1;
		for (int j = 1; j < track->get_clip_count(); j++) {
			const double start = track->get_clip(j)->get_start();
			int running = 0;
			for (int k = 0; k < j; k++) {
				if (track->get_clip(k)->get_end() > start) {
					running++;
				}
			}
			if (running >= allowed) {
				r_warnings.push_back(allowed == 2
								? vformat(RTR("Track \"%s\": more than two clips overlap at %s s."), label, String::num(start, 3))
								: vformat(RTR("Track \"%s\": clips overlap at %s s."), label, String::num(start, 3)));
				break;
			}
		}
	}
}

Vector<String> SequencePlayer::_get_binding_warnings() const {
	Vector<String> warnings;
	if (sequence.is_null()) {
		return warnings;
	}
	// set_sequence() and the mutators of sequences, tracks and clips refuse cycles; data built
	// around them could still hold one.
	if (sequence->has_cycle()) {
		warnings.push_back(vformat(RTR("The sequence contains itself through its sub-sequence clips: nested sequences are only evaluated down to a depth of %d."), MAX_SUB_SEQUENCE_DEPTH));
	}
	if (!is_inside_tree()) {
		return warnings;
	}
	Node *root = get_node_or_null(root_node);
	if (!root) {
		warnings.push_back(vformat(RTR("The root node \"%s\" was not found: no track can be bound."), root_node));
		return warnings;
	}
	HashSet<ObjectID> visited;
	_collect_warnings(sequence.ptr(), root, visited, warnings);
	return warnings;
}

PackedStringArray SequencePlayer::get_configuration_warnings() const {
	PackedStringArray warnings = Node::get_configuration_warnings();
	for (const String &warning : _get_binding_warnings()) {
		warnings.push_back(warning);
	}
	return warnings;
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

	// The binding data is complete; what follows can run user code.
	const Vector<String> warnings = _get_binding_warnings();
	if (warnings != bind_warnings) {
		// Printed when they appear, not on every bind: in the editor every edit rebinds.
		const Vector<String> previous = bind_warnings;
		bind_warnings = warnings;
		for (const String &warning : warnings) {
			if (!previous.has(warning)) {
				WARN_PRINT(vformat("%s: %s", is_inside_tree() ? String(get_path()) : String(get_name()), warning));
			}
		}
		update_configuration_warnings();
	}

	// Suspended sources no track uses any more are released now, not at the end of playback.
	// Taken out of the list first: restoring can run user code.
	LocalVector<ObjectID> dropped;
	for (uint32_t i = 0; i < suspended_sources.size();) {
		if (mixers.has(suspended_sources[i])) {
			i++;
		} else {
			dropped.push_back(suspended_sources[i]);
			suspended_sources.remove_at_unordered(i);
		}
	}
	for (const ObjectID &source : dropped) {
		_release_source(source);
	}

	if (playing) {
		_suspend_sources(); // A source new to this bind.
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
	// A step that enters the clip is pushed as a seek (see the header): continuous playback
	// would skip the keys at the clip's first frame.
	const bool seeked = p_seeked || p_prev < p_clip->get_start();

	double delta = 0.0;
	if (!seeked) {
		// The local-time advance of this step, counted from the clip start if the clip began
		// during it. A held last frame does not advance.
		const double from = CLAMP(p_prev, p_clip->get_start(), time);
		delta = loops ? (time - from) * p_clip->get_speed() : local_time - p_clip->get_local_time(from, animation_length, false);
	}
	r_binding.mixer->push_instance(animation_name, local_time, delta, p_weight, seeked);
}

int SequencePlayer::_find_ended_clip(const SequenceTrack *p_track, int p_previous, double p_prev, double p_lookup_time, double p_time, bool p_seeked) {
	if (p_seeked) {
		// Nothing is active, so this clip has ended; before the first clip this is -1.
		return p_track->find_last_started_clip(p_lookup_time);
	}
	if (p_previous < 0 || p_prev < 0.0 || p_previous >= p_track->get_clip_count()) {
		return -1;
	}
	const double end = p_track->get_clip(p_previous)->get_end();
	return end > p_prev && end <= p_time ? p_previous : -1;
}

void SequencePlayer::_evaluate_animation_track(const SequenceAnimationTrack *p_track, double p_prev, double p_lookup_time, double p_time, bool p_seeked) {
	TrackBinding *binding = bindings.getptr(p_track->get_instance_id());
	if (!binding || !binding->mixer) {
		return; // Unresolved path.
	}
	const Node *source = ObjectDB::get_instance<Node>(binding->target);
	if (!source || !source->is_inside_tree()) {
		// Freed or removed from the tree: rebind on the next evaluation, which unbinds it.
		bindings_dirty = true;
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
	if (count > 0) {
		return;
	}

	// No clip is active: apply the one that ended once more at its end (see
	// _find_ended_clip()), with the weight it has just before its end.
	const int ended = _find_ended_clip(p_track, previous, p_prev, p_lookup_time, p_time, p_seeked);
	if (ended < 0) {
		return;
	}
	const Ref<SequenceClip> clip_ref = p_track->get_clip(ended);
	const SequenceAnimationClip *clip = Object::cast_to<SequenceAnimationClip>(clip_ref.ptr());
	if (!clip) {
		return;
	}
	const double end_lookup_time = clip->get_end() - CMP_EPSILON;
	const int end_count = p_track->get_active_clips(end_lookup_time, active);
	for (int i = 0; i < end_count; i++) {
		if (active[i].index == ended) {
			_push_animation_clip(*binding, clip, active[i].weight, p_prev, end_lookup_time, clip->get_end(), p_seeked);
		}
	}
}

void SequencePlayer::_evaluate_sub_sequence_clip(const SequenceSubSequenceClip *p_clip, double p_prev, double p_time, double p_lookup_time, bool p_seeked, int p_depth, double p_rate, bool p_animation_only) {
	const Ref<Sequence> child = p_clip->get_sequence();
	if (child.is_null()) {
		return;
	}
	// The true time, clamped into the clip: the child applies its own lookup epsilon. A step
	// that enters the clip enters everything active in the child: "before the start".
	const double clip_time = MIN(p_time, p_clip->get_end());
	const double child_time = p_clip->get_local_time(clip_time);
	const double child_prev = p_prev < p_clip->get_start() ? -1.0 : p_clip->get_local_time(MIN(p_prev, clip_time));
	// The child looks up just before where this clip's lookup lands (at most just before the
	// clip end), so a child clip ending where this clip trims the child is still found.
	const double child_limit = MIN(p_clip->get_local_time(p_lookup_time), p_clip->get_local_time(p_clip->get_end()) - CMP_EPSILON);
	_evaluate_sequence(child, child_prev, child_time, p_seeked, p_depth + 1, child_limit, p_rate * p_clip->get_speed(), p_animation_only);
}

void SequencePlayer::_evaluate_sequence(const Ref<Sequence> &p_sequence, double p_prev, double p_time, bool p_seeked, int p_depth, double p_lookup_limit, double p_rate, bool p_animation_only) {
	if (p_depth >= MAX_SUB_SEQUENCE_DEPTH) {
		return;
	}
	const double length = p_sequence->get_length();
	const double lookup_time = MIN(MIN(p_time, p_lookup_limit), length - CMP_EPSILON);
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
			TrackBinding *binding = bindings.getptr(track->get_instance_id());
			const int index = sub_track->find_clip_at(lookup_time);
			const int previous = binding ? binding->last_clip : -1;
			if (binding) {
				binding->last_clip = index;
			}
			if (index >= 0) {
				const Ref<SequenceClip> clip_ref = sub_track->get_clip(index);
				if (const SequenceSubSequenceClip *clip = Object::cast_to<SequenceSubSequenceClip>(clip_ref.ptr())) {
					_evaluate_sub_sequence_clip(clip, prev, time, lookup_time, p_seeked, p_depth, p_rate, p_animation_only);
				}
				continue;
			}
			// No clip is active: evaluate the child of the one that ended once more at the clip's
			// end (see _find_ended_clip()), poses only.
			const int ended = _find_ended_clip(sub_track, previous, prev, lookup_time, time, p_seeked);
			if (ended >= 0) {
				const Ref<SequenceClip> clip_ref = sub_track->get_clip(ended);
				if (const SequenceSubSequenceClip *clip = Object::cast_to<SequenceSubSequenceClip>(clip_ref.ptr())) {
					_evaluate_sub_sequence_clip(clip, prev, clip->get_end(), clip->get_end(), p_seeked, p_depth, p_rate, true);
				}
			}
		} else if (p_animation_only) {
			continue; // Cuts and audio of a clip that is no longer active do not apply.
		} else if (const SequenceCameraCutTrack *cut_track = Object::cast_to<SequenceCameraCutTrack>(track.ptr())) {
			// The shallowest active cut wins; at equal depth, the first in walk order.
			if (cut_candidate.is_valid() && cut_candidate_depth <= p_depth) {
				continue;
			}
			const int index = cut_track->find_clip_at(lookup_time);
			const TrackBinding *binding = bindings.getptr(track->get_instance_id());
			if (index >= 0 && binding && uint32_t(index) < binding->clip_targets.size() && binding->clip_targets[index].is_valid()) {
				cut_candidate = binding->clip_targets[index];
				cut_candidate_depth = p_depth;
			}
		} else if (const SequenceAudioTrack *audio_track = Object::cast_to<SequenceAudioTrack>(track.ptr())) {
			const TrackBinding *binding = bindings.getptr(track->get_instance_id());
			const int index = audio_track->find_clip_at(lookup_time);
			if (!binding || binding->target.is_null() || index < 0) {
				continue;
			}
			const Ref<SequenceClip> clip_ref = audio_track->get_clip(index);
			const SequenceAudioClip *clip = Object::cast_to<SequenceAudioClip>(clip_ref.ptr());
			if (!clip) {
				continue;
			}
			PendingAudio pending;
			pending.player = binding->target;
			pending.clip = clip->get_instance_id();
			pending.local_time = clip->get_local_time(lookup_time);
			pending.rate = p_rate;
			pending_audio.push_back(pending);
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
			// Suspending a new source or reporting warnings can run user code.
			if (!_is_unchanged(self, evaluation)) {
				return false;
			}
		}

		for (const KeyValue<ObjectID, ObjectID> &E : mixers) {
			SequenceMixer *mixer = ObjectDB::get_instance<SequenceMixer>(E.value);
			if (!mixer) {
				// Only user code run by the rebind above can have freed it: skip this frame.
				bindings_dirty = true;
				return true;
			}
			mixer->clear_instances();
		}
		cut_candidate = ObjectID();
		cut_candidate_depth = MAX_SUB_SEQUENCE_DEPTH;
		pending_audio.clear();
		_evaluate_sequence(evaluated, p_prev_time, p_time, p_seeked, 0, Math::INF, 1.0, false);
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

		// The mixers are applied, so a new cut camera is already in its animated pose.
		if (!_apply_cut(self, evaluation)) {
			return false;
		}
		if (!_apply_audio(p_seeked, self, evaluation)) {
			return false;
		}
	}

	// An empty range fires nothing; so does a backward seek.
	if (p_fire_events && p_time > p_prev_time) {
		return _fire_events(evaluated.ptr(), p_prev_time, p_time, self, evaluation);
	}
	return true;
}

void SequencePlayer::ensure_bound() {
	if (!is_inside_tree() || sequence.is_null()) {
		return;
	}
	if (!bindings_dirty) {
		// As _evaluate(): bindings hold raw mixer pointers.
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
}

void SequencePlayer::get_mixers(LocalVector<ObjectID> &r_mixers) const {
	for (const KeyValue<ObjectID, ObjectID> &E : mixers) {
		r_mixers.push_back(E.value);
	}
}

Node *SequencePlayer::get_cut_camera() const {
	return ObjectDB::get_instance<Node>(cut_camera);
}

bool SequencePlayer::_make_camera_current(Node *p_camera) {
	if (!p_camera->is_inside_tree()) {
		return false;
	}
	if (Camera2D *camera = Object::cast_to<Camera2D>(p_camera)) {
		if (!camera->is_enabled()) {
			return false; // A disabled Camera2D cannot be current.
		}
		if (!saved_camera_2d) {
			// The camera's own viewport: a custom viewport is not tracked (see the report).
			const Camera2D *previous = camera->get_viewport()->get_camera_2d();
			previous_camera_2d = previous ? previous->get_instance_id() : ObjectID();
			saved_camera_2d = true;
			_hold_cameras();
		}
		last_camera_2d = camera->get_instance_id();
		camera->make_current();
		return true;
	}
#ifndef _3D_DISABLED
	if (Camera3D *camera = Object::cast_to<Camera3D>(p_camera)) {
		if (!saved_camera_3d) {
			const Camera3D *previous = camera->get_viewport()->get_camera_3d();
			previous_camera_3d = previous ? previous->get_instance_id() : ObjectID();
			// Outside the edited scene that is true; inside it, is_current() reads the flag.
			previous_camera_3d_was_current = previous && previous->is_current();
			saved_camera_3d = true;
			_hold_cameras();
		}
		const ObjectID id = camera->get_instance_id();
		last_camera_3d = id;
		bool known = false;
		for (const CameraFlag &flag : cut_camera_flags) {
			if (flag.camera == id) {
				known = true;
				break;
			}
		}
		if (!known) {
			CameraFlag flag;
			flag.camera = id;
			flag.was_current = camera->is_current();
			cut_camera_flags.push_back(flag);
		}
		camera->make_current();
		return true;
	}
#endif // _3D_DISABLED
	return false;
}

bool SequencePlayer::_apply_cut(ObjectID p_self, uint64_t p_evaluation) {
	const ObjectID camera_id = cut_candidate;
	if (camera_id.is_null() || camera_id == cut_camera) {
		return true; // No active cut (a gap keeps the last camera), or no change.
	}
	Node *camera = ObjectDB::get_instance<Node>(camera_id);
	if (!camera || !camera->is_inside_tree()) {
		bindings_dirty = true; // Freed or removed from the tree: rebind (and unbind it).
		return true;
	}
	if (!_make_camera_current(camera)) {
		return true;
	}
	cut_camera = camera_id;
	// Becoming current notifies the camera, which can run a script.
	if (!_is_unchanged(p_self, p_evaluation)) {
		return false;
	}
	camera = ObjectDB::get_instance<Node>(camera_id);
	if (!camera) {
		return true;
	}
	emit_signal(SNAME("cut_changed"), camera);
	return _is_unchanged(p_self, p_evaluation);
}

int SequencePlayer::_find_voice(ObjectID p_player) const {
	for (uint32_t i = 0; i < audio_voices.size(); i++) {
		if (audio_voices[i].player == p_player) {
			return i;
		}
	}
	return -1;
}

double SequencePlayer::_get_audio_rate(double p_rate) const {
	const double time_scale = process_callback == PROCESS_CALLBACK_MANUAL ? 1.0 : Engine::get_singleton()->get_time_scale();
	return speed_scale * p_rate * time_scale;
}

bool SequencePlayer::_apply_audio(bool p_seeked, ObjectID p_self, uint64_t p_evaluation) {
	const bool editor = Engine::get_singleton()->is_editor_hint();
	// Audio starts only during playback; in the editor not on a seek either (scrubbing is silent).
	const bool may_start = playing && !(editor && p_seeked);
	for (AudioVoice &voice : audio_voices) {
		voice.seen = false;
	}

	// Plays a started stream at the rate its sequence time runs, so it stays in sync at any
	// speed; pauses it at rate 0 (`pitch_scale` must be positive). Called only while playing;
	// touches the player only when something changed.
	const auto apply_rate = [](auto *p_player, AudioVoice &r_voice, double p_rate) {
		if (p_rate <= CMP_EPSILON) {
			if (!r_voice.rate_paused) {
				p_player->set_stream_paused(true);
				r_voice.rate_paused = true;
			}
			return;
		}
		if (r_voice.rate_paused) {
			p_player->set_stream_paused(false);
			r_voice.rate_paused = false;
		}
		if (r_voice.pitch_scale != p_rate) {
			p_player->set_pitch_scale(p_rate);
			r_voice.pitch_scale = p_rate;
		}
	};

	for (uint32_t i = 0; i < pending_audio.size(); i++) {
		const PendingAudio pending = pending_audio[i];
		Node *node = ObjectDB::get_instance<Node>(pending.player);
		if (!node || !node->is_inside_tree()) {
			bindings_dirty = true; // Freed or removed from the tree: rebind (and unbind it).
			continue;
		}
		// Looked up again: user code since the walk may have edited the sequence.
		const SequenceAudioClip *clip = ObjectDB::get_instance<SequenceAudioClip>(pending.clip);
		const Ref<AudioStream> stream = clip ? clip->get_stream() : Ref<AudioStream>();
		if (stream.is_null()) {
			continue; // A clip without a stream is silent (and reported).
		}
		int index = _find_voice(pending.player);
		if (index >= 0 && audio_voices[index].seen) {
			continue; // Several tracks drive this player: the first in walk order wins.
		}

		const double rate = _get_audio_rate(pending.rate);

		if (index >= 0 && audio_voices[index].clip == pending.clip) {
			// The clip keeps playing.
			AudioVoice &voice = audio_voices[index];
			voice.seen = true;
			if (p_seeked && editor) {
				voice.clip = ObjectID(); // Restarted by the next playback step.
				voice.rate_paused = false;
				_with_audio_player(node, [](auto *p_player) { p_player->stop(); });
			} else if (playing) {
				_with_audio_player(node, [&](auto *p_player) {
					// During continuous playback only a drifting stream is re-seeked (a stream that
					// ended before the clip, or one paused at rate 0, is not playing); a seek always
					// re-seeks. The new playback is not paused.
					if (p_seeked || (p_player->is_playing() && Math::abs(p_player->get_playback_position() - pending.local_time) > MAX_AUDIO_DRIFT)) {
						_play_stream_at(p_player, stream, pending.local_time);
						voice.rate_paused = false;
					}
					apply_rate(p_player, voice, rate);
				});
			}
			continue;
		}

		// Another clip on this player, or none yet.
		if (index >= 0) {
			AudioVoice &voice = audio_voices[index];
			voice.seen = true;
			if (voice.clip.is_valid()) {
				voice.clip = ObjectID();
				voice.rate_paused = false;
				_with_audio_player(node, [](auto *p_player) { p_player->stop(); });
			}
		}
		if (!may_start) {
			continue; // Started by the first playback step that finds it.
		}
		if (index < 0) {
			AudioVoice voice;
			voice.player = pending.player;
			_with_audio_player(node, [&](auto *p_player) {
				voice.original_stream = p_player->get_stream();
				voice.original_volume_db = p_player->get_volume_db();
				voice.original_pitch_scale = p_player->get_pitch_scale();
				voice.pitch_scale = voice.original_pitch_scale;
			});
			audio_voices.push_back(voice);
			index = audio_voices.size() - 1;
		}
		AudioVoice &voice = audio_voices[index];
		voice.seen = true;
		voice.clip = pending.clip;
		voice.assigned_stream = stream;

		bool assigned = false;
		_with_audio_player(node, [&](auto *p_player) {
			p_player->set_volume_db(clip->get_volume_db());
			if (p_player->get_stream() != stream) {
				p_player->set_stream(stream);
				assigned = true;
			}
		});
		if (assigned) {
			// Assigning a stream emits `property_list_changed`, which can run user code.
			if (!_is_unchanged(p_self, p_evaluation)) {
				return false;
			}
			node = ObjectDB::get_instance<Node>(pending.player);
			index = _find_voice(pending.player);
			if (!node || !node->is_inside_tree() || index < 0) {
				continue;
			}
		}
		AudioVoice &started = audio_voices[index];
		_with_audio_player(node, [&](auto *p_player) {
			_play_stream_at(p_player, stream, pending.local_time);
			started.rate_paused = false;
			apply_rate(p_player, started, rate);
		});
	}

	// Players no track drove in this evaluation: their clip ended, or its track was disabled or
	// left with its sub-sequence clip.
	for (AudioVoice &voice : audio_voices) {
		if (voice.seen || voice.clip.is_null()) {
			continue;
		}
		voice.clip = ObjectID();
		voice.rate_paused = false;
		Node *node = ObjectDB::get_instance<Node>(voice.player);
		if (node) {
			_with_audio_player(node, [](auto *p_player) { p_player->stop(); });
		}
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
			// The scene this player drove must not keep its camera, audio or suspended mixers.
			// Still playing: re-entering the tree rebinds and suspends the sources again.
			// Bumping `generation` stops an evaluation in progress (this can happen from user
			// code it ran) from cutting or starting audio after the restore.
			generation++;
			restore_scene_state();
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
	current_time = MIN(current_time, _get_length());
	if (sequence.is_null()) {
		playing = false;
		_update_processing();
		restore_scene_state(); // Playback ends with the sequence.
	}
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
	const uint64_t transport = ++generation;
	_update_processing();

	if (!was_playing) {
		// Resume the streams pause() paused (one paused for a rate of 0 resumes with the rate).
		for (const AudioVoice &voice : audio_voices) {
			Node *node = voice.clip.is_valid() && !voice.rate_paused ? ObjectDB::get_instance<Node>(voice.player) : nullptr;
			if (node) {
				_with_audio_player(node, [](auto *p_player) { p_player->set_stream_paused(false); });
			}
		}
	}
	if (is_inside_tree()) {
		// Suspend the source mixers now (the rebind does it while playing): a resume does not
		// evaluate before the next advance().
		const ObjectID self = get_instance_id();
		if (bindings_dirty) {
			_rebind();
		} else {
			_suspend_sources();
		}
		if (!_is_unchanged(self, transport)) {
			return; // Deactivating a source ran user code that took over.
		}
	}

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
	for (const AudioVoice &voice : audio_voices) {
		Node *node = voice.clip.is_valid() ? ObjectDB::get_instance<Node>(voice.player) : nullptr;
		if (node) {
			_with_audio_player(node, [](auto *p_player) { p_player->set_stream_paused(true); });
		}
	}
}

void SequencePlayer::stop() {
	playing = false;
	_update_processing();
	current_time = 0.0;
	at_start = true;
	generation++;
	_reset_clip_state();
	restore_scene_state();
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
	const ObjectID self = get_instance_id();
	const uint64_t transport = generation;
	// When the run ends here, the scene state is kept: the main loop still renders this frame
	// (and Movie Maker writes it) after the quit request, and it must show the last cut, not the
	// restored camera. Leaving the tree during the teardown restores it.
	const bool quitting = quit_on_finish && !editor && is_inside_tree();
	if (!quitting) {
		restore_scene_state();
		if (!_is_unchanged(self, transport)) {
			return; // Restoring ran user code that took over.
		}
	}
	if (!editor) {
		// A handler that restarted, sought or freed the player cancels the quit.
		const bool unchanged = _emit_checked(SNAME("finished"));
		if (!ObjectDB::get_instance(self)) {
			return;
		}
		if (unchanged && quit_on_finish && !playing && is_inside_tree()) {
			get_tree()->quit();
		} else if (quitting && !playing) {
			// The run goes on after all (a handler sought, stopped or turned quit_on_finish off):
			// a normal end, so the state is restored. A handler that played again keeps it.
			restore_scene_state();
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

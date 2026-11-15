/**************************************************************************/
/*  sequence_mixer.cpp                                                    */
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

#include "sequence_mixer.h"

#include "core/object/callable_mp.h"
#include "core/templates/hash_map.h"
#include "scene/resources/animation.h"
#include "scene/resources/animation_library.h"
#include "scene/scene_string_names.h"

// Rebuilds the mirror. Allocates; runs only on bind and on source library changes.
void SequenceMixer::_mirror_source() {
	_unwatch_animations();
	filtered_reset.unref();
	reset_dirty = false;

	LocalVector<StringName> names;
	get_animation_library_list(&names);
	for (const StringName &name : names) {
		remove_animation_library(name);
	}

	AnimationMixer *source = get_source();
	if (!source) {
		return;
	}

	// Own libraries under the source's library names, so full names resolve identically.
	HashMap<StringName, Ref<AnimationLibrary>> libraries;
	for (const StringName &name : used_animations) {
		const Ref<Animation> &animation = source->get_animation_or_null(name);
		if (animation.is_null()) {
			continue; // Absent here too; push_instance() skips it.
		}
		const String full_name = name;
		const int slash = full_name.find_char('/'); // Library and animation names cannot contain '/'.
		const StringName library_name = slash < 0 ? StringName() : StringName(full_name.substr(0, slash));
		const StringName animation_name = slash < 0 ? name : StringName(full_name.substr(slash + 1));
		Ref<AnimationLibrary> &library = libraries[library_name];
		if (library.is_null()) {
			library.instantiate();
		}
		library->add_animation(animation_name, animation);
		_watch_animation(animation);
	}

	const StringName &reset_name = SceneStringName(RESET);
	const Ref<Animation> &source_reset = source->get_animation_or_null(reset_name);
	if (source_reset.is_valid() && !used_animations.has(reset_name)) {
		filtered_reset.instantiate();
		_fill_filtered_reset();
		Ref<AnimationLibrary> &library = libraries[StringName()];
		if (library.is_null()) {
			library.instantiate();
		}
		library->add_animation(reset_name, filtered_reset);
		_watch_animation(source_reset);
	}

	for (const KeyValue<StringName, Ref<AnimationLibrary>> &E : libraries) {
		add_animation_library(E.key, E.value);
	}
}

void SequenceMixer::_fill_filtered_reset() {
	reset_dirty = false;
	AnimationMixer *source = get_source();
	if (filtered_reset.is_null() || !source) {
		return;
	}
	const Ref<Animation> &source_reset = source->get_animation_or_null(SceneStringName(RESET));
	if (source_reset.is_null()) {
		return;
	}

	filtered_reset->clear();
	filtered_reset->set_length(source_reset->get_length());
	for (int i = 0; i < source_reset->get_track_count(); i++) {
		const NodePath path = source_reset->track_get_path(i);
		const Animation::TrackType type = source_reset->track_get_type(i);
		for (const StringName &name : used_animations) {
			const Ref<Animation> &animation = source->get_animation_or_null(name);
			if (animation.is_valid() && animation->find_track(path, type) >= 0) {
				source_reset->copy_track(i, filtered_reset);
				break;
			}
		}
	}
}

void SequenceMixer::_watch_animation(const Ref<Animation> &p_animation) {
	p_animation->connect_changed(callable_mp(this, &SequenceMixer::_on_watched_animation_changed));
	watched_animations.push_back(p_animation->get_instance_id());
}

void SequenceMixer::_unwatch_animations() {
	const Callable on_changed = callable_mp(this, &SequenceMixer::_on_watched_animation_changed);
	for (const ObjectID &id : watched_animations) {
		Animation *animation = ObjectDB::get_instance<Animation>(id);
		if (animation) {
			animation->disconnect_changed(on_changed);
		}
	}
	watched_animations.clear();
}

void SequenceMixer::_on_watched_animation_changed() {
	// Rebuilt lazily in apply(): edits arrive in bursts (e.g. while dragging a key).
	reset_dirty = filtered_reset.is_valid();
}

void SequenceMixer::_update_root_node() {
	AnimationMixer *source = get_source();
	if (!source) {
		root_pending = false;
		return;
	}
	root_pending = true;
	if (!is_inside_tree() || !source->is_inside_tree()) {
		return;
	}
	Node *root = source->get_node_or_null(source->get_root_node());
	if (!root) {
		return;
	}
	root_pending = false;
	const NodePath path = get_path_to(root);
	if (path != get_root_node()) {
		set_root_node(path);
	}
}

void SequenceMixer::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			_update_root_node();
		} break;
	}
}

bool SequenceMixer::_blend_pre_process(double p_delta, int p_track_count, const AHashMap<NodePath, int> &p_track_map) {
	bool any = false;
	for (const PendingInstance &instance : pending) {
		// Guarded here because make_animation_instance() errors on a missing name; the
		// player reports missing animations itself, once.
		const Ref<Animation> &animation = get_animation_or_null(instance.animation);
		if (animation.is_null()) {
			continue;
		}
		PlaybackInfo pi;
		pi.time = instance.time;
		pi.delta = instance.delta;
		pi.start = 0.0;
		pi.end = animation->get_length();
		pi.seeked = instance.seeked;
		pi.is_external_seeking = instance.seeked;
		pi.weight = instance.weight;
		make_animation_instance(instance.animation, pi);
		any = true;
	}
	pending.clear();
	return any;
}

void SequenceMixer::set_source(AnimationMixer *p_source) {
	ERR_FAIL_COND(p_source == this);

	const Callable on_list_changed = callable_mp(this, &SequenceMixer::_mirror_source);
	AnimationMixer *old_source = get_source();
	if (old_source != p_source) {
		if (old_source && old_source->is_connected(SNAME("animation_list_changed"), on_list_changed)) {
			old_source->disconnect(SNAME("animation_list_changed"), on_list_changed);
		}
		source_id = p_source ? p_source->get_instance_id() : ObjectID();
		if (p_source) {
			p_source->connect(SNAME("animation_list_changed"), on_list_changed);
		}
	}

	_mirror_source();
	_update_root_node();
}

AnimationMixer *SequenceMixer::get_source() const {
	return ObjectDB::get_instance<AnimationMixer>(source_id);
}

void SequenceMixer::set_used_animations(const Vector<StringName> &p_animations) {
	Vector<StringName> sorted = p_animations;
	sorted.sort();
	if (sorted == used_animations) {
		return; // Avoid a needless mirror and cache rebuild.
	}
	used_animations = sorted;
	_mirror_source();
}

void SequenceMixer::clear_instances() {
	pending.clear();
}

void SequenceMixer::push_instance(const StringName &p_animation, double p_time, double p_delta, real_t p_weight, bool p_seeked) {
	PendingInstance instance;
	instance.animation = p_animation;
	instance.time = p_time;
	instance.delta = p_delta;
	instance.weight = p_weight;
	instance.seeked = p_seeked;
	pending.push_back(instance);
}

void SequenceMixer::apply() {
	if (unlikely(root_pending)) {
		_update_root_node(); // The source was not in the tree when this mixer entered it.
	}
	if (unlikely(reset_dirty)) {
		_fill_filtered_reset();
	}
	advance(0.0);
	// _blend_pre_process() is skipped when the track cache cannot be built (e.g. the root
	// node does not resolve), so make sure nothing pushed this frame leaks into the next.
	pending.clear();
}

Ref<AnimatedValuesBackup> SequenceMixer::make_preview_backup() {
	// As apply() does before blending, so the cache built below is the one apply() will use.
	if (unlikely(root_pending)) {
		_update_root_node();
	}
	if (unlikely(reset_dirty)) {
		_fill_filtered_reset();
	}

	Ref<AnimatedValuesBackup> backup;
	backup.instantiate();
	// make_backup() minus the RESET instance: builds the cache if needed, then reads the current
	// value of every cached track.
	_blend_init();
	if (cache_valid) {
		_build_backup_track_cache();
		backup->set_data(track_cache);
	}
	// _build_backup_track_cache() left the cached values as read, as make_backup() does; the next
	// blend starts with _blend_init(), which resets them.
	clear_animation_instances();
	return backup;
}

void SequenceMixer::restore_preview_backup(const Ref<AnimatedValuesBackup> &p_backup) {
	ERR_FAIL_COND(p_backup.is_null());
	// Same steps as AnimationMixer::restore(), which assigns the copies over the live cache (and
	// then drops them) without freeing either.
	_clear_caches();
	track_cache = p_backup->get_data();
	_blend_apply();
	_clear_caches(); // Frees the copies; the next blend rebuilds the cache.
}

bool SequenceMixer::is_cache_stale() const {
	return !cache_valid || reset_dirty || root_pending;
}

SequenceMixer::SequenceMixer() {
	set_callback_mode_process(ANIMATION_CALLBACK_MODE_PROCESS_MANUAL);
	// Blend toward the default value (rest pose or RESET) when the total weight on a track
	// is below 1, as AnimationTree does; a lone clip can then blend in and out.
	deterministic = true;
	// The editor's reset-on-save pass walks internal children too. This mixer must stay out of
	// it: applying its filtered RESET would snap the scene and could save values the source
	// opted out of (its own `reset_on_save`). The editor preview restores values itself.
	set_reset_on_save_enabled(false);
}

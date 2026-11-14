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
#include "core/object/object.h"
#include "scene/resources/animation.h"

void SequenceMixer::_mirror_source() {
	LocalVector<StringName> names;
	get_animation_library_list(&names);
	for (const StringName &name : names) {
		remove_animation_library(name);
	}

	AnimationMixer *source = get_source();
	if (!source) {
		return;
	}
	names.clear();
	source->get_animation_library_list(&names);
	for (const StringName &name : names) {
		add_animation_library(name, source->get_animation_library(name));
	}
}

void SequenceMixer::_update_root_node() {
	AnimationMixer *source = get_source();
	if (!source || !is_inside_tree() || !source->is_inside_tree()) {
		return;
	}
	Node *root = source->get_node_or_null(source->get_root_node());
	if (!root) {
		return;
	}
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
	advance(0.0);
	// _blend_pre_process() is skipped when the track cache cannot be built (e.g. the root
	// node does not resolve), so make sure nothing pushed this frame leaks into the next.
	pending.clear();
}

SequenceMixer::SequenceMixer() {
	set_callback_mode_process(ANIMATION_CALLBACK_MODE_PROCESS_MANUAL);
	// Blend toward the default value (rest pose or RESET) when the total weight on a track
	// is below 1, as AnimationTree does; a lone clip can then blend in and out.
	deterministic = true;
}

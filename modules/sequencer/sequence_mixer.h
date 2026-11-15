/**************************************************************************/
/*  sequence_mixer.h                                                      */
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

#include "core/templates/local_vector.h"
#include "scene/animation/animation_mixer.h"

// Internal mixer used by SequencePlayer: one per source mixer referenced by animation
// tracks. It mirrors the source's root node and only the animations the sequence uses
// (in its own libraries with the source's library names, holding the source's shared
// Animation references), and blends the weighted instances pushed by the player through
// the engine's own make_animation_instance() path. Manual process mode; the player calls
// apply().
//
// Blending is deterministic (as AnimationTree), so every cached track is written on
// apply(). Mirroring only the used animations keeps tracks the sequence does not drive
// untouched; a source RESET is mirrored filtered down to the driven tracks for the same
// reason. `reset_on_save` is off: the editor's save pass must not apply that RESET.
class SequenceMixer : public AnimationMixer {
	GDCLASS(SequenceMixer, AnimationMixer);

	struct PendingInstance {
		StringName animation;
		double time = 0.0;
		double delta = 0.0;
		real_t weight = 0.0;
		bool seeked = false;
	};

	ObjectID source_id;
	Vector<StringName> used_animations; // Sorted.
	// The source RESET reduced to tracks (path, type) animated by a used animation.
	Ref<Animation> filtered_reset;
	// Source RESET and used animations; an edit marks filtered_reset dirty.
	LocalVector<ObjectID> watched_animations;
	bool reset_dirty = false;
	bool root_pending = false;
	// Cleared, never freed, so steady-state evaluation does not allocate.
	LocalVector<PendingInstance> pending;

	void _mirror_source();
	void _fill_filtered_reset();
	void _watch_animation(const Ref<Animation> &p_animation);
	void _unwatch_animations();
	void _on_watched_animation_changed();
	void _update_root_node();

protected:
	void _notification(int p_what);

	virtual bool _blend_pre_process(double p_delta, int p_track_count, const AHashMap<NodePath, int> &p_track_map) override;

public:
	void set_source(AnimationMixer *p_source);
	AnimationMixer *get_source() const;

	// Full animation names ("anim" or "library/anim") the sequence pushes for this source.
	void set_used_animations(const Vector<StringName> &p_animations);

	void clear_instances();
	void push_instance(const StringName &p_animation, double p_time, double p_delta, real_t p_weight, bool p_seeked);
	void apply();

	// Editor preview (C++ only). The current scene values of every track apply() can write,
	// which are the tracks of the mirrored animations: what make_backup() records, without
	// requiring a RESET animation. Builds the track cache first, with the same pending updates
	// apply() would make, so the backup covers the cache apply() uses. Empty if the cache
	// cannot be built (apply() then writes nothing either). The backup holds copies, so it
	// survives later cache rebuilds.
	Ref<AnimatedValuesBackup> make_preview_backup();
	// Writes a backup's values back to the scene. Works on any SequenceMixer, in the tree or not
	// (only object IDs are used), so a backup outlives the mixer that made it. Unlike
	// AnimationMixer::restore(), frees both this mixer's track cache and the applied copies.
	void restore_preview_backup(const Ref<AnimatedValuesBackup> &p_backup);
	// Whether the next apply() rebuilds the track cache, which may then hold tracks that a backup
	// taken earlier does not cover (e.g. after a rebind re-mirrored the animations).
	bool is_cache_stale() const;

	SequenceMixer();
};

/**************************************************************************/
/*  test_sequencer.h                                                      */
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

#include "../sequence.h"
#include "../sequence_clip.h"
#include "../sequence_mixer.h"
#include "../sequence_player.h"
#include "../sequence_track.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "scene/2d/camera_2d.h"
#include "scene/2d/node_2d.h"
#include "scene/animation/animation_player.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/main/window.h"
#include "scene/resources/animation.h"
#include "scene/resources/animation_library.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "servers/audio/audio_driver.h"
#include "servers/audio/audio_driver_dummy.h"
#include "servers/audio/audio_server.h"

#ifndef _3D_DISABLED
#include "scene/3d/camera_3d.h"
#endif // _3D_DISABLED
#include "tests/signal_watcher.h"
#include "tests/test_macros.h"

namespace TestSequencer {

TEST_CASE("[Sequencer] Clips stay sorted by start") {
	Ref<SequenceCameraCutTrack> track;
	track.instantiate();
	Ref<SequenceCameraCutClip> a, b;
	a.instantiate();
	b.instantiate();
	a->set_start(5.0);
	b->set_start(2.0);
	CHECK(track->add_clip(a) == 0);
	CHECK(track->add_clip(b) == 0);
	CHECK(track->get_clip(0) == b);
	b->set_start(9.0); // Edit re-sorts.
	CHECK(track->get_clip(0) == a);
}

TEST_CASE("[Sequencer] Track rejects a clip of the wrong type") {
	Ref<SequenceCameraCutTrack> track;
	track.instantiate();
	Ref<SequenceAudioClip> clip;
	clip.instantiate();
	ERR_PRINT_OFF;
	CHECK(track->add_clip(clip) == -1);
	ERR_PRINT_ON;
	CHECK(track->get_clip_count() == 0);
}

TEST_CASE("[Sequencer] Setters clamp invalid values") {
	Ref<SequenceAnimationClip> clip;
	clip.instantiate();
	clip->set_duration(-1.0);
	CHECK(clip->get_duration() == doctest::Approx(0.001));
	clip->set_speed(0.0);
	CHECK(clip->get_speed() == doctest::Approx(0.001));
	clip->set_start(-3.0);
	CHECK(clip->get_start() == 0.0);
}

TEST_CASE("[Sequencer] Event keys are sorted and sequence forwards changed") {
	Ref<SequenceEventTrack> track;
	track.instantiate();
	track->add_key(2.0, "b");
	CHECK(track->add_key(1.0, "a") == 0);
	CHECK(track->get_key_name(0) == StringName("a"));
	Ref<Sequence> seq;
	seq.instantiate();
	seq->add_track(track);
	SIGNAL_WATCH(seq.ptr(), "changed");
	track->add_key(3.0, "c");
	SIGNAL_CHECK("changed", { {} });
	SIGNAL_UNWATCH(seq.ptr(), "changed");
}

TEST_CASE("[Sequencer] Animation clip local time") {
	Ref<SequenceAnimationClip> c;
	c.instantiate();
	c->set_start(2.0);
	c->set_duration(4.0);
	c->set_offset(0.5);
	c->set_speed(2.0);
	CHECK(c->get_local_time(3.0, 10.0, false) == doctest::Approx(2.5));
	CHECK(c->get_local_time(5.9, 3.0, false) == doctest::Approx(3.0)); // Clamped.
	CHECK(c->get_local_time(5.0, 3.0, true) == doctest::Approx(0.5)); // 6.5 wrapped by 3.
}

TEST_CASE("[Sequencer] Sub-sequence local time uses speed, audio does not") {
	Ref<SequenceSubSequenceClip> sub;
	sub.instantiate();
	sub->set_start(2.0);
	sub->set_offset(1.0);
	sub->set_speed(2.0);
	CHECK(sub->get_local_time(3.0) == doctest::Approx(3.0));

	Ref<SequenceAudioClip> audio;
	audio.instantiate();
	audio->set_start(2.0);
	audio->set_offset(1.0);
	CHECK(audio->get_local_time(3.0) == doctest::Approx(2.0));
}

TEST_CASE("[Sequencer] Lookup boundaries") {
	Ref<SequenceCameraCutTrack> track;
	track.instantiate();
	Ref<SequenceCameraCutClip> clip;
	clip.instantiate();
	clip->set_start(1.0);
	clip->set_duration(2.0);
	track->add_clip(clip);
	CHECK(track->find_clip_at(0.999) == -1);
	CHECK(track->find_clip_at(1.0) == 0);
	CHECK(track->find_clip_at(2.999) == 0);
	CHECK(track->find_clip_at(3.0) == -1);

	Ref<SequenceCameraCutTrack> empty;
	empty.instantiate();
	CHECK(empty->find_clip_at(1.0) == -1);
}

TEST_CASE("[Sequencer] Lookup with overlap returns the later clip") {
	Ref<SequenceAnimationTrack> track;
	track.instantiate();
	Ref<SequenceAnimationClip> a, b;
	a.instantiate();
	b.instantiate();
	a->set_start(0.0);
	a->set_duration(4.0);
	b->set_start(3.0);
	b->set_duration(4.0);
	track->add_clip(a);
	track->add_clip(b);
	CHECK(track->find_clip_at(2.9) == 0);
	CHECK(track->find_clip_at(3.5) == 1);
	CHECK(track->find_clip_at(4.0) == 1);
	CHECK(track->find_clip_at(7.0) == -1);
}

TEST_CASE("[Sequencer] Blend weights") {
	Ref<SequenceAnimationTrack> track;
	track.instantiate();
	Ref<SequenceAnimationClip> a;
	a.instantiate();
	a->set_start(0.0);
	a->set_duration(4.0);
	a->set_blend_in(1.0);
	a->set_blend_out(2.0);
	track->add_clip(a);

	SequenceAnimationTrack::ActiveClip active[2];
	CHECK(track->get_active_clips(-0.5, active) == 0);
	CHECK(track->get_active_clips(4.0, active) == 0);
	CHECK(track->get_active_clips(0.5, active) == 1);
	CHECK(active[0].index == 0);
	CHECK(active[0].weight == doctest::Approx(0.5));
	CHECK(track->get_active_clips(2.0, active) == 1);
	CHECK(active[0].weight == doctest::Approx(1.0));
	CHECK(track->get_active_clips(3.0, active) == 1);
	CHECK(active[0].weight == doctest::Approx(0.5));

	// Zero blend times mean full weight right at the start.
	a->set_blend_in(0.0);
	a->set_blend_out(0.0);
	CHECK(track->get_active_clips(0.0, active) == 1);
	CHECK(active[0].weight == doctest::Approx(1.0));

	// Two overlapping clips crossfade linearly and sum to exactly 1.
	Ref<SequenceAnimationClip> b;
	b.instantiate();
	b->set_start(3.0);
	b->set_duration(4.0);
	track->add_clip(b);
	CHECK(track->get_active_clips(3.25, active) == 2);
	CHECK(active[0].index == 0);
	CHECK(active[0].weight == doctest::Approx(0.75));
	CHECK(active[1].index == 1);
	CHECK(active[1].weight == doctest::Approx(0.25));
	for (const double t : { 3.0, 3.1, 3.5, 3.999 }) {
		CHECK(track->get_active_clips(t, active) == 2);
		CHECK(active[0].weight + active[1].weight == 1.0f);
	}
	// After the overlap only the later clip remains.
	CHECK(track->get_active_clips(4.5, active) == 1);
	CHECK(active[0].index == 1);
	CHECK(active[0].weight == doctest::Approx(1.0));
}

TEST_CASE("[Sequencer] Crossfade overrides the shared blend edge only") {
	Ref<SequenceAnimationTrack> track;
	track.instantiate();
	Ref<SequenceAnimationClip> a, b;
	a.instantiate();
	b.instantiate();
	a->set_start(0.0);
	a->set_duration(4.0);
	a->set_blend_in(1.0);
	a->set_blend_out(3.0); // Overridden by the crossfade.
	b->set_start(3.0);
	b->set_duration(4.0);
	b->set_blend_in(3.0); // Overridden by the crossfade.
	b->set_blend_out(1.0);
	track->add_clip(a);
	track->add_clip(b);

	SequenceAnimationTrack::ActiveClip active[2];
	// Before the overlap A is lone: its own blend_out does not dip the weight.
	CHECK(track->get_active_clips(2.0, active) == 1);
	CHECK(active[0].weight == doctest::Approx(1.0));
	// Outer edges still apply: A's blend_in at its start, B's blend_out at its end.
	CHECK(track->get_active_clips(0.5, active) == 1);
	CHECK(active[0].weight == doctest::Approx(0.5));
	CHECK(track->get_active_clips(6.5, active) == 1);
	CHECK(active[0].index == 1);
	CHECK(active[0].weight == doctest::Approx(0.5));
	// Right after the overlap B is at full weight despite its long blend_in.
	CHECK(track->get_active_clips(4.5, active) == 1);
	CHECK(active[0].weight == doctest::Approx(1.0));
	// Inside the overlap the plain crossfade applies and sums to 1.
	CHECK(track->get_active_clips(3.5, active) == 2);
	CHECK(active[0].weight + active[1].weight == 1.0f);
}

TEST_CASE("[Sequencer] Placement and split") {
	Ref<SequenceCameraCutTrack> cuts;
	cuts.instantiate();
	Ref<SequenceCameraCutClip> cut;
	cut.instantiate();
	cut->set_start(0.0);
	cut->set_duration(2.0);
	cuts->add_clip(cut);
	CHECK_FALSE(cuts->can_place_clip(-1, 1.0, 2.0));
	CHECK(cuts->can_place_clip(-1, 2.0, 1.0)); // Touching edges are allowed.
	CHECK(cuts->can_place_clip(0, 1.0, 2.0)); // The ignored clip is the one being moved.

	Ref<SequenceAnimationTrack> track;
	track.instantiate();
	Ref<SequenceAnimationClip> a, b;
	a.instantiate();
	b.instantiate();
	a->set_start(0.0);
	a->set_duration(4.0);
	b->set_start(3.0);
	b->set_duration(4.0);
	track->add_clip(a);
	track->add_clip(b);
	CHECK_FALSE(track->can_place_clip(-1, 3.5, 1.0)); // Would sit inside both A and B.
	CHECK_FALSE(track->can_place_clip(-1, 3.5, 5.0)); // Third overlap.
	CHECK(track->can_place_clip(-1, 7.0, 1.0));
	CHECK_FALSE(track->can_place_clip(-1, 1.0, 1.0)); // Fully inside A.
	CHECK_FALSE(track->can_place_clip(-1, 0.0, 5.0)); // Fully contains A.
	CHECK(track->can_place_clip(1, 4.0, 3.0)); // Moving B right after A.
	CHECK(track->can_place_clip(1, 2.0, 4.0)); // Trimming B to overlap A more is still two clips.
	CHECK_FALSE(track->can_place_clip(-1, 8.0, 0.0005)); // Shorter than the minimum duration.

	// A new clip that starts before two clips which overlap each other: caught at B's start.
	Ref<SequenceAnimationTrack> probe_track;
	probe_track.instantiate();
	Ref<SequenceAnimationClip> pa, pb;
	pa.instantiate();
	pb.instantiate();
	pa->set_start(1.0);
	pa->set_duration(4.0);
	pb->set_start(4.0);
	pb->set_duration(4.0);
	probe_track->add_clip(pa);
	probe_track->add_clip(pb);
	CHECK_FALSE(probe_track->can_place_clip(-1, 0.0, 4.5));
	CHECK(probe_track->can_place_clip(-1, 0.0, 4.0)); // Ends where B starts: only A overlaps.

	// Split an animation clip: playback is unchanged on both halves.
	Ref<SequenceAnimationTrack> split_track;
	split_track.instantiate();
	Ref<SequenceAnimationClip> clip;
	clip.instantiate();
	clip->set_animation("walk");
	clip->set_start(2.0);
	clip->set_duration(4.0);
	clip->set_offset(1.0);
	clip->set_speed(2.0);
	split_track->add_clip(clip);

	Ref<SequenceAnimationClip> right = split_track->split_clip(0, 3.0);
	REQUIRE(right.is_valid());
	CHECK(split_track->get_clip_count() == 2);
	CHECK(split_track->get_clip(0) == clip);
	CHECK(split_track->get_clip(1) == right);
	CHECK(clip->get_start() == doctest::Approx(2.0));
	CHECK(clip->get_duration() == doctest::Approx(1.0));
	CHECK(right->get_start() == doctest::Approx(3.0));
	CHECK(right->get_duration() == doctest::Approx(3.0));
	CHECK(right->get_offset() == doctest::Approx(3.0));
	CHECK(right->get_speed() == doctest::Approx(2.0));
	CHECK(right->get_animation() == StringName("walk"));
	CHECK(right->get_local_time(3.0, 100.0, false) == doctest::Approx(clip->get_local_time(3.0, 100.0, false)));

	// A split is exactly invertible: remove the right half, restore the left duration.
	split_track->remove_clip(1);
	clip->set_duration(4.0);
	CHECK(split_track->get_clip_count() == 1);
	CHECK(clip->get_start() == 2.0);
	CHECK(clip->get_duration() == 4.0);

	// Nothing changes when the time is not strictly inside the clip.
	CHECK(split_track->split_clip(0, 2.0).is_null());
	CHECK(split_track->split_clip(0, 6.0).is_null());
	CHECK(split_track->split_clip(0, 1.0).is_null());
	CHECK(split_track->split_clip(0, 7.0).is_null());
	ERR_PRINT_OFF;
	CHECK(split_track->split_clip(5, 3.0).is_null());
	ERR_PRINT_ON;
	CHECK(split_track->get_clip_count() == 1);
	CHECK(clip->get_duration() == 4.0);

	// Audio clips have no speed: the offset advances at 1x.
	Ref<SequenceAudioTrack> audio_track;
	audio_track.instantiate();
	Ref<SequenceAudioClip> audio;
	audio.instantiate();
	audio->set_start(1.0);
	audio->set_duration(4.0);
	audio->set_offset(0.5);
	audio_track->add_clip(audio);
	Ref<SequenceAudioClip> audio_right = audio_track->split_clip(0, 2.5);
	REQUIRE(audio_right.is_valid());
	CHECK(audio_right->get_offset() == doctest::Approx(2.0));
	CHECK(audio_right->get_start() == doctest::Approx(2.5));
	CHECK(audio_right->get_duration() == doctest::Approx(2.5));
}

TEST_CASE("[Sequencer] Lookup on a track with gaps") {
	Ref<SequenceCameraCutTrack> track;
	track.instantiate();
	const double starts[3] = { 1.0, 4.0, 6.0 };
	const double durations[3] = { 2.0, 1.0, 3.0 };
	for (int i = 0; i < 3; i++) {
		Ref<SequenceCameraCutClip> clip;
		clip.instantiate();
		clip->set_start(starts[i]);
		clip->set_duration(durations[i]);
		track->add_clip(clip);
	}
	// Clips: [1,3), [4,5), [6,9).
	CHECK(track->find_clip_at(0.0) == -1); // Before the first clip.
	CHECK(track->find_clip_at(1.0) == 0);
	CHECK(track->find_clip_at(2.999) == 0);
	CHECK(track->find_clip_at(3.0) == -1); // In a gap, exact end.
	CHECK(track->find_clip_at(3.5) == -1);
	CHECK(track->find_clip_at(4.0) == 1);
	CHECK(track->find_clip_at(4.999) == 1);
	CHECK(track->find_clip_at(5.0) == -1);
	CHECK(track->find_clip_at(5.5) == -1);
	CHECK(track->find_clip_at(6.0) == 2);
	CHECK(track->find_clip_at(8.999) == 2);
	CHECK(track->find_clip_at(9.0) == -1); // After the last clip.
	CHECK(track->find_clip_at(100.0) == -1);
}

TEST_CASE("[Sequencer] Split keeps weights continuous and the track valid") {
	Ref<SequenceAnimationTrack> track;
	track.instantiate();
	Ref<SequenceAnimationClip> clip;
	clip.instantiate();
	clip->set_start(0.0);
	clip->set_duration(10.0);
	clip->set_blend_in(1.0);
	clip->set_blend_out(2.0);
	track->add_clip(clip);

	SequenceAnimationTrack::ActiveClip before[2];
	SequenceAnimationTrack::ActiveClip after[2];
	CHECK(track->get_active_clips(4.999, before) == 1);
	CHECK(track->get_active_clips(5.0, after) == 1);
	const real_t weight_before = before[0].weight;
	const real_t weight_after = after[0].weight;

	Ref<SequenceAnimationClip> right = track->split_clip(0, 5.0);
	REQUIRE(right.is_valid());
	CHECK(clip->get_blend_in() == doctest::Approx(1.0)); // The left half keeps its blend_in.
	CHECK(clip->get_blend_out() == 0.0);
	CHECK(right->get_blend_in() == 0.0);
	CHECK(right->get_blend_out() == doctest::Approx(2.0)); // The right half keeps the original blend_out.

	SequenceAnimationTrack::ActiveClip split_before[2];
	SequenceAnimationTrack::ActiveClip split_after[2];
	CHECK(track->get_active_clips(4.999, split_before) == 1);
	CHECK(split_before[0].index == 0);
	CHECK(split_before[0].weight == doctest::Approx(weight_before));
	CHECK(track->get_active_clips(5.0, split_after) == 1);
	CHECK(split_after[0].index == 1);
	CHECK(split_after[0].weight == doctest::Approx(weight_after));
	// The outer ramps are untouched.
	CHECK(track->get_active_clips(0.5, split_before) == 1);
	CHECK(split_before[0].weight == doctest::Approx(0.5));
	CHECK(track->get_active_clips(9.0, split_after) == 1);
	CHECK(split_after[0].weight == doctest::Approx(0.5));

	// Undo: remove the right half, restore the left duration and blend_out.
	track->remove_clip(1);
	clip->set_duration(10.0);
	clip->set_blend_out(2.0);
	CHECK(track->get_active_clips(4.999, split_before) == 1);
	CHECK(split_before[0].weight == doctest::Approx(weight_before));
	CHECK(track->get_active_clips(9.0, split_after) == 1);
	CHECK(split_after[0].weight == doctest::Approx(0.5));
}

TEST_CASE("[Sequencer] Split is refused when a half would break the placement rules") {
	Ref<SequenceAnimationTrack> track;
	track.instantiate();
	Ref<SequenceAnimationClip> a, b;
	a.instantiate();
	b.instantiate();
	a->set_start(0.0);
	a->set_duration(6.0);
	b->set_start(4.0);
	b->set_duration(4.0);
	track->add_clip(a);
	track->add_clip(b);

	// Inside the overlap [4, 6) the right half would sit inside B.
	CHECK(track->split_clip(0, 5.0).is_null());
	CHECK(track->split_clip(0, 4.5).is_null());
	CHECK(track->split_clip(0, 4.0).is_null()); // [4, 6) is still inside [4, 8).
	CHECK(track->get_clip_count() == 2);
	CHECK(track->get_clip(0) == a);
	CHECK(track->get_clip(1) == b);
	CHECK(a->get_start() == 0.0);
	CHECK(a->get_duration() == 6.0);
	CHECK(a->get_blend_out() == 0.0);
	CHECK(b->get_start() == 4.0);
	CHECK(b->get_duration() == 4.0);
	SequenceAnimationTrack::ActiveClip active[2];
	CHECK(track->get_active_clips(6.5, active) == 1);
	CHECK(active[0].index == 1);

	// Outside the overlap the split on the same track still works.
	Ref<SequenceAnimationClip> right = track->split_clip(0, 3.0);
	REQUIRE(right.is_valid());
	CHECK(track->get_clip_count() == 3);
	CHECK(a->get_duration() == doctest::Approx(3.0));
	CHECK(right->get_start() == doctest::Approx(3.0));
	CHECK(right->get_duration() == doctest::Approx(3.0));
	CHECK(track->get_active_clips(6.5, active) == 1);
	CHECK(active[0].index == 2);
	CHECK(track->get_active_clips(5.0, active) == 2);
	CHECK(active[0].index == 1);
	CHECK(active[1].index == 2);
}

TEST_CASE("[Sequencer] Event range, snapping, cycles") {
	Ref<SequenceEventTrack> events;
	events.instantiate();
	events->add_key(1.0, "a");
	events->add_key(2.0, "b");
	events->add_key(3.0, "c");

	LocalVector<int> keys;
	events->get_keys_in_range(1.0, 3.0, keys);
	REQUIRE(keys.size() == 2);
	CHECK(keys[0] == 1);
	CHECK(keys[1] == 2);

	keys.clear();
	events->get_keys_in_range(3.0, 3.0, keys);
	CHECK(keys.size() == 0);

	keys.clear();
	events->get_keys_in_range(0.0, 1.0, keys);
	REQUIRE(keys.size() == 1);
	CHECK(keys[0] == 0);

	// Appends into the caller's vector without clearing it.
	events->get_keys_in_range(1.0, 2.0, keys);
	CHECK(keys.size() == 2);

	Ref<Sequence> seq;
	seq.instantiate();
	seq->set_frame_rate(30.0);
	CHECK(seq->snap_time(0.049) == doctest::Approx(1.0 / 30.0));
	CHECK(seq->snap_time(0.0) == doctest::Approx(0.0));

	Ref<Sequence> a, b;
	a.instantiate();
	b.instantiate();
	Ref<SequenceSubSequenceTrack> track_a, track_b;
	track_a.instantiate();
	track_b.instantiate();
	a->add_track(track_a);
	b->add_track(track_b);
	Ref<SequenceSubSequenceClip> a_to_b, b_to_a;
	a_to_b.instantiate();
	b_to_a.instantiate();
	a_to_b->set_sequence(b);
	track_a->add_clip(a_to_b);

	CHECK_FALSE(a->has_cycle()); // A -> B only.
	CHECK_FALSE(b->has_cycle());

	// Closing the loop is refused (see "Sub-sequence cycles are rejected at assignment").
	b_to_a->set_sequence(a);
	ERR_PRINT_OFF;
	CHECK(track_b->add_clip(b_to_a) == -1);
	ERR_PRINT_ON;
	CHECK_FALSE(a->has_cycle());
	CHECK_FALSE(b->has_cycle());
}

static Ref<Animation> _make_track_animation(const NodePath &p_path, double p_from, double p_to) {
	Ref<Animation> anim;
	anim.instantiate();
	anim->set_length(1.0);
	int track = anim->add_track(Animation::TYPE_VALUE);
	anim->track_set_path(track, p_path);
	anim->track_set_interpolation_type(track, Animation::INTERPOLATION_LINEAR);
	anim->track_insert_key(track, 0.0, p_from);
	anim->track_insert_key(track, 1.0, p_to);
	return anim;
}

static Ref<Animation> _make_x_animation(double p_from, double p_to) {
	return _make_track_animation(NodePath("target:position:x"), p_from, p_to);
}

static AnimationPlayer *_make_source(const String &p_name, const Ref<AnimationLibrary> &p_library) {
	AnimationPlayer *ap = memnew(AnimationPlayer);
	ap->set_name(p_name);
	ap->set_root_node(NodePath(".."));
	ap->add_animation_library("", p_library);
	return ap;
}

static Vector<StringName> _names(std::initializer_list<StringName> p_names) {
	Vector<StringName> names;
	for (const StringName &name : p_names) {
		names.push_back(name);
	}
	return names;
}

TEST_CASE("[SceneTree][Sequencer] Mixer blends two instances by weight") {
	Window *root = SceneTree::get_singleton()->get_root();

	Node2D *target = memnew(Node2D);
	target->set_name("target");
	root->add_child(target);

	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation("a", _make_x_animation(0.0, 100.0));
	library->add_animation("b", _make_x_animation(200.0, 200.0));

	AnimationPlayer *ap = _make_source("ap", library);
	root->add_child(ap);

	SequenceMixer *mixer = memnew(SequenceMixer);
	root->add_child(mixer);
	mixer->set_source(ap);
	mixer->set_used_animations(_names({ "a", "b" }));

	// Mirroring: same names, shared Animation references, root resolves to the same node.
	CHECK(mixer->get_source() == ap);
	CHECK(mixer->has_animation_library(""));
	CHECK(mixer->get_animation_library("") != library);
	CHECK(mixer->get_animation("a") == ap->get_animation("a"));
	CHECK(mixer->get_animation("b") == ap->get_animation("b"));
	CHECK(mixer->get_root_node() == NodePath(".."));

	mixer->push_instance("a", 0.5, 0.0, 1.0, true);
	mixer->apply();
	CHECK(target->get_position().x == doctest::Approx(50.0));

	mixer->push_instance("a", 0.5, 0.0, 0.25, true);
	mixer->push_instance("b", 0.0, 0.0, 0.75, true);
	mixer->apply();
	CHECK(target->get_position().x == doctest::Approx(162.5));

	// Instances are consumed: applying with nothing pushed leaves the scene unchanged.
	mixer->apply();
	CHECK(target->get_position().x == doctest::Approx(162.5));

	// A lone instance below full weight blends toward the default value (no RESET: 0).
	mixer->push_instance("a", 0.5, 0.0, 0.5, true);
	mixer->apply();
	CHECK(target->get_position().x == doctest::Approx(25.0));

	// An unknown animation is skipped without touching the scene.
	mixer->push_instance("missing", 0.5, 0.0, 1.0, true);
	mixer->apply();
	CHECK(target->get_position().x == doctest::Approx(25.0));

	// The same set in another order is not re-mirrored.
	SIGNAL_WATCH(mixer, "animation_list_changed");
	mixer->set_used_animations(_names({ "b", "a" }));
	SIGNAL_CHECK_FALSE("animation_list_changed");
	SIGNAL_UNWATCH(mixer, "animation_list_changed");

	// Re-mirrors when the source's animation list changes; only used names are mirrored.
	mixer->set_used_animations(_names({ "a", "b", "extra/e" }));
	CHECK_FALSE(mixer->has_animation("extra/e"));
	Ref<AnimationLibrary> extra;
	extra.instantiate();
	extra->add_animation("e", _make_x_animation(0.0, 1.0));
	extra->add_animation("unused", _make_x_animation(0.0, 1.0));
	ap->add_animation_library("extra", extra);
	CHECK(mixer->has_animation("extra/e"));
	CHECK(mixer->get_animation("extra/e") == extra->get_animation("e"));
	CHECK_FALSE(mixer->has_animation("extra/unused"));
	ap->remove_animation_library("extra");
	CHECK_FALSE(mixer->has_animation_library("extra"));

	// Root node is computed on entering the tree when the source was set outside it.
	SequenceMixer *nested = memnew(SequenceMixer);
	nested->set_source(ap);
	target->add_child(nested);
	CHECK(nested->get_root_node() == NodePath("../.."));
	memdelete(nested);

	// ...and lazily in apply() when the source enters the tree after this mixer.
	AnimationPlayer *late_source = _make_source("late_source", library);
	SequenceMixer *late = memnew(SequenceMixer);
	target->add_child(late);
	late->set_source(late_source);
	root->add_child(late_source);
	late->apply();
	CHECK(late->get_root_node() == NodePath("../.."));
	memdelete(late);
	memdelete(late_source);

	// Clearing the source removes the mirrored libraries.
	mixer->set_source(nullptr);
	CHECK(mixer->get_source() == nullptr);
	CHECK_FALSE(mixer->has_animation_library(""));

	// A freed source does not dangle.
	mixer->set_source(ap);
	memdelete(ap);
	CHECK(mixer->get_source() == nullptr);

	memdelete(mixer);
	memdelete(target);
}

TEST_CASE("[SceneTree][Sequencer] Mixer leaves tracks of unused animations untouched") {
	Window *root = SceneTree::get_singleton()->get_root();

	Node2D *target = memnew(Node2D);
	target->set_name("target");
	root->add_child(target);

	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation("a", _make_x_animation(0.0, 100.0));
	library->add_animation("c", _make_track_animation(NodePath("target:position:y"), 300.0, 300.0));

	AnimationPlayer *ap = _make_source("ap", library);
	root->add_child(ap);

	SequenceMixer *mixer = memnew(SequenceMixer);
	root->add_child(mixer);
	mixer->set_source(ap);
	mixer->set_used_animations(_names({ "a" }));
	CHECK_FALSE(mixer->has_animation("c"));

	target->set_position(Vector2(0, 7));
	mixer->push_instance("a", 1.0, 0.0, 1.0, true);
	mixer->apply();
	CHECK(target->get_position().x == doctest::Approx(100.0));
	CHECK(target->get_position().y == doctest::Approx(7.0));

	memdelete(mixer);
	memdelete(ap);
	memdelete(target);
}

TEST_CASE("[SceneTree][Sequencer] Mixer blends toward a RESET filtered to driven tracks") {
	Window *root = SceneTree::get_singleton()->get_root();

	Node2D *target = memnew(Node2D);
	target->set_name("target");
	root->add_child(target);

	Ref<Animation> reset;
	reset.instantiate();
	reset->set_length(0.001);
	int track_x = reset->add_track(Animation::TYPE_VALUE);
	reset->track_set_path(track_x, NodePath("target:position:x"));
	reset->track_insert_key(track_x, 0.0, 10.0);
	int track_y = reset->add_track(Animation::TYPE_VALUE);
	reset->track_set_path(track_y, NodePath("target:position:y"));
	reset->track_insert_key(track_y, 0.0, 20.0);

	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation("a", _make_x_animation(0.0, 100.0));
	library->add_animation("RESET", reset);

	AnimationPlayer *ap = _make_source("ap", library);
	root->add_child(ap);

	SequenceMixer *mixer = memnew(SequenceMixer);
	root->add_child(mixer);
	mixer->set_source(ap);
	mixer->set_used_animations(_names({ "a" }));

	// The mirrored RESET is a filtered copy holding only the track "a" drives.
	REQUIRE(mixer->has_animation("RESET"));
	Ref<Animation> mirrored_reset = mixer->get_animation("RESET");
	CHECK(mirrored_reset != reset);
	CHECK(mirrored_reset->get_track_count() == 1);
	CHECK(mirrored_reset->find_track(NodePath("target:position:x"), Animation::TYPE_VALUE) == 0);

	target->set_position(Vector2(0, 7));
	mixer->push_instance("a", 0.5, 0.0, 0.5, true);
	mixer->apply();
	CHECK(target->get_position().x == doctest::Approx(10.0 + 0.5 * (50.0 - 10.0)));
	CHECK(target->get_position().y == doctest::Approx(7.0));

	// Editing the source RESET refreshes the filtered copy on the next apply().
	reset->track_set_key_value(track_x, 0, 20.0);
	mixer->push_instance("a", 0.5, 0.0, 0.5, true);
	mixer->apply();
	CHECK(target->get_position().x == doctest::Approx(20.0 + 0.5 * (50.0 - 20.0)));
	CHECK(target->get_position().y == doctest::Approx(7.0));

	memdelete(mixer);
	memdelete(ap);
	memdelete(target);
}

TEST_CASE("[SceneTree][Sequencer] Mixer preview backup restores values without a RESET") {
	Window *root = SceneTree::get_singleton()->get_root();

	Node2D *target = memnew(Node2D);
	target->set_name("target");
	root->add_child(target);
	target->set_position(Vector2(7, 3));
	target->set_rotation(0.25);

	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation("a", _make_x_animation(0.0, 100.0));
	library->add_animation("c", _make_track_animation(NodePath("target:position:y"), 300.0, 300.0));
	library->add_animation("unused", _make_track_animation(NodePath("target:rotation"), 1.0, 1.0));

	AnimationPlayer *ap = _make_source("ap", library);
	root->add_child(ap);
	REQUIRE_FALSE(ap->has_animation("RESET"));

	SequenceMixer *mixer = memnew(SequenceMixer);
	root->add_child(mixer);
	mixer->set_source(ap);
	mixer->set_used_animations(_names({ "a" }));
	CHECK(mixer->is_cache_stale()); // Not built yet.

	// make_backup() would fail here (no RESET); the preview backup does not need one.
	Ref<AnimatedValuesBackup> backup = mixer->make_preview_backup();
	REQUIRE(backup.is_valid());
	CHECK_FALSE(mixer->is_cache_stale()); // Built by the backup; apply() reuses it.

	mixer->push_instance("a", 0.5, 0.0, 1.0, true);
	mixer->apply();
	CHECK(target->get_position().x == doctest::Approx(50.0));
	CHECK_FALSE(mixer->is_cache_stale());

	// The backup holds copies: it survives a cache rebuild.
	mixer->clear_caches();
	CHECK(mixer->is_cache_stale());
	mixer->push_instance("a", 1.0, 0.0, 1.0, true);
	mixer->apply();
	CHECK(target->get_position().x == doctest::Approx(100.0));

	mixer->restore_preview_backup(backup);
	CHECK(target->get_position().x == doctest::Approx(7.0));
	CHECK(target->get_position().y == doctest::Approx(3.0));
	CHECK(target->get_rotation() == doctest::Approx(0.25)); // Not a track of a used animation.

	// A new used animation makes the cache stale: its track was not backed up, so the preview
	// restores and backs up again before applying.
	backup = mixer->make_preview_backup();
	mixer->push_instance("a", 0.5, 0.0, 1.0, true);
	mixer->apply();
	mixer->set_used_animations(_names({ "a", "c" }));
	CHECK(mixer->is_cache_stale());
	mixer->restore_preview_backup(backup);
	CHECK(target->get_position().x == doctest::Approx(7.0));
	backup = mixer->make_preview_backup();
	mixer->push_instance("a", 0.5, 0.0, 0.5, true);
	mixer->push_instance("c", 0.0, 0.0, 0.5, true);
	mixer->apply();
	CHECK(target->get_position().x == doctest::Approx(25.0)); // 50 * 0.5 + 0 (no RESET) * 0.5.
	CHECK(target->get_position().y == doctest::Approx(150.0));

	// Any SequenceMixer, even outside the tree, writes a backup back (its own mixer may be gone).
	SequenceMixer *other = memnew(SequenceMixer);
	other->restore_preview_backup(backup);
	memdelete(other);
	CHECK(target->get_position().x == doctest::Approx(7.0));
	CHECK(target->get_position().y == doctest::Approx(3.0));
	CHECK(target->get_rotation() == doctest::Approx(0.25));

	// A mixer whose root does not resolve backs up nothing and writes nothing.
	SequenceMixer *orphan = memnew(SequenceMixer);
	root->add_child(orphan);
	orphan->set_source(ap);
	orphan->set_root_node(NodePath("missing"));
	orphan->set_used_animations(_names({ "a" }));
	ERR_PRINT_OFF;
	Ref<AnimatedValuesBackup> empty = orphan->make_preview_backup();
	ERR_PRINT_ON;
	REQUIRE(empty.is_valid());
	CHECK(empty->get_data().is_empty());
	memdelete(orphan);

	memdelete(mixer);
	memdelete(ap);
	memdelete(target);
}

TEST_CASE("[SceneTree][Sequencer] Transport") {
	Window *root = SceneTree::get_singleton()->get_root();

	Ref<Sequence> sequence;
	sequence.instantiate();
	sequence->set_length(2.0);

	SequencePlayer *player = memnew(SequencePlayer);
	player->set_process_callback(SequencePlayer::PROCESS_CALLBACK_MANUAL);
	player->set_sequence(sequence);
	root->add_child(player);

	SIGNAL_WATCH(player, "started");
	SIGNAL_WATCH(player, "finished");

	player->play();
	SIGNAL_CHECK("started", { {} });
	player->advance(0.5);
	CHECK(player->get_current_time() == doctest::Approx(0.5));
	CHECK(player->is_playing());

	player->pause();
	CHECK_FALSE(player->is_playing());
	player->advance(0.5);
	CHECK(player->get_current_time() == doctest::Approx(0.5));

	// Resuming continues from the paused time; running past the end finishes exactly once.
	player->play();
	player->advance(5.0);
	CHECK(player->get_current_time() == doctest::Approx(2.0));
	CHECK_FALSE(player->is_playing());
	SIGNAL_CHECK("finished", { {} });
	player->advance(1.0); // Not playing: nothing moves, nothing is emitted.
	CHECK(player->get_current_time() == doctest::Approx(2.0));
	SIGNAL_CHECK_FALSE("finished");

	// Playing from the end restarts from 0.
	player->play();
	CHECK(player->get_current_time() == doctest::Approx(0.0));
	CHECK(player->is_playing());

	// A looping player wraps and keeps the overshoot.
	player->set_loop(true);
	player->play(0.0);
	player->advance(2.5);
	CHECK(player->get_current_time() == doctest::Approx(0.5));
	CHECK(player->is_playing());
	SIGNAL_CHECK_FALSE("finished");
	player->set_loop(false);

	player->seek(99.0);
	CHECK(player->get_current_time() == doctest::Approx(2.0));
	player->seek(-1.0);
	CHECK(player->get_current_time() == doctest::Approx(0.0));
	CHECK(player->is_playing()); // Seeking does not change the playing state.

	player->set_speed_scale(2.0);
	player->play(0.0);
	player->advance(0.25);
	CHECK(player->get_current_time() == doctest::Approx(0.5));

	player->set_speed_scale(-3.0);
	CHECK(player->get_speed_scale() == doctest::Approx(0.0));

	player->stop();
	CHECK(player->get_current_time() == doctest::Approx(0.0));
	CHECK_FALSE(player->is_playing());

	SIGNAL_UNWATCH(player, "started");
	SIGNAL_UNWATCH(player, "finished");
	memdelete(player);
}

TEST_CASE("[SceneTree][Sequencer] Rejects a null sequence; a cycle never reaches the player") {
	Window *root = SceneTree::get_singleton()->get_root();

	SequencePlayer *player = memnew(SequencePlayer);
	player->set_process_callback(SequencePlayer::PROCESS_CALLBACK_MANUAL);
	root->add_child(player);

	ERR_PRINT_OFF;
	player->play();
	ERR_PRINT_ON;
	CHECK_FALSE(player->is_playing());

	// A sequence cannot be made to contain itself: the track that would close the loop is
	// refused, so the sequence stays valid for the player. (The player's own cycle check only
	// guards against data built some other way.)
	Ref<Sequence> sequence;
	sequence.instantiate();
	Ref<SequenceSubSequenceTrack> track;
	track.instantiate();
	Ref<SequenceSubSequenceClip> clip;
	clip.instantiate();
	clip->set_sequence(sequence);
	track->add_clip(clip);
	ERR_PRINT_OFF;
	sequence->add_track(track);
	ERR_PRINT_ON;
	CHECK(sequence->get_track_count() == 0);
	CHECK_FALSE(sequence->has_cycle());

	player->set_sequence(sequence);
	CHECK(player->get_sequence() == sequence);
	CHECK(player->get_configuration_warnings().is_empty());

	memdelete(player);
}

// Records the names of the player's `event` emissions and can act on the player from a
// handler, to test re-entrancy. Allocate with memnew (it is an Object).
class SequencerEventLog : public Object {
public:
	enum Action {
		ACTION_NONE,
		ACTION_STOP,
		ACTION_SEEK,
		ACTION_PLAY,
	};

	SequencePlayer *player = nullptr;
	Vector<String> names;
	// The action runs on the `event` named `action_on`, or on any connected bare signal
	// (`started`, `finished`) if `action_on` is empty.
	StringName action_on;
	Action action = ACTION_NONE;
	double action_time = -1.0;

	void _act() {
		switch (action) {
			case ACTION_NONE:
				break;
			case ACTION_STOP:
				player->stop();
				break;
			case ACTION_SEEK:
				player->seek(action_time);
				break;
			case ACTION_PLAY:
				player->play(action_time);
				break;
		}
	}

	void on_event(const StringName &p_name, const Array &p_args) {
		names.push_back(p_name);
		if (!action_on.is_empty() && p_name == action_on) {
			_act();
		}
	}

	void on_signal() {
		if (action_on.is_empty()) {
			_act();
		}
	}

	// The names recorded since the last call, comma-separated.
	String take() {
		const String joined = String(",").join(names);
		names.clear();
		return joined;
	}

	void watch(SequencePlayer *p_player) {
		player = p_player;
		player->connect(SNAME("event"), callable_mp(this, &SequencerEventLog::on_event));
	}
};

static Ref<SequenceAnimationTrack> _make_animation_track(const NodePath &p_mixer, const StringName &p_animation, double p_start, double p_duration) {
	Ref<SequenceAnimationTrack> track;
	track.instantiate();
	track->set_mixer(p_mixer);
	Ref<SequenceAnimationClip> clip;
	clip.instantiate();
	clip->set_animation(p_animation);
	clip->set_start(p_start);
	clip->set_duration(p_duration);
	track->add_clip(clip);
	return track;
}

static Ref<Sequence> _make_sequence(double p_length) {
	Ref<Sequence> sequence;
	sequence.instantiate();
	sequence->set_length(p_length);
	return sequence;
}

static SequencePlayer *_make_player(const Ref<Sequence> &p_sequence) {
	SequencePlayer *player = memnew(SequencePlayer);
	player->set_process_callback(SequencePlayer::PROCESS_CALLBACK_MANUAL);
	player->set_sequence(p_sequence);
	return player;
}

static Ref<AnimationLibrary> _make_x_library() {
	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation("a", _make_x_animation(0.0, 100.0));
	return library;
}

TEST_CASE("[SceneTree][Sequencer] Animation clip drives a property") {
	Window *root = SceneTree::get_singleton()->get_root();

	Node2D *target = memnew(Node2D);
	target->set_name("target");
	root->add_child(target);
	AnimationPlayer *ap = _make_source("ap", _make_x_library());
	root->add_child(ap);

	Ref<Sequence> sequence = _make_sequence(4.0);
	sequence->add_track(_make_animation_track(NodePath("ap"), "a", 1.0, 1.0));
	SequencePlayer *player = _make_player(sequence);
	root->add_child(player);

	player->seek(1.5);
	CHECK(target->get_position().x == doctest::Approx(50.0));

	player->play(1.0);
	player->advance(0.25);
	CHECK(target->get_position().x == doctest::Approx(25.0));

	memdelete(player);
	memdelete(ap);
	memdelete(target);
}

TEST_CASE("[SceneTree][Sequencer] Clip ending at sequence length is applied on the last frame") {
	Window *root = SceneTree::get_singleton()->get_root();

	Node2D *target = memnew(Node2D);
	target->set_name("target");
	root->add_child(target);
	AnimationPlayer *ap = _make_source("ap", _make_x_library());
	root->add_child(ap);

	Ref<Sequence> sequence = _make_sequence(2.0);
	sequence->add_track(_make_animation_track(NodePath("ap"), "a", 1.0, 1.0));
	SequencePlayer *player = _make_player(sequence);
	root->add_child(player);

	player->play(0.0);
	player->advance(10.0);
	CHECK_FALSE(player->is_playing());
	CHECK(target->get_position().x == doctest::Approx(100.0).epsilon(1e-9));

	memdelete(player);
	memdelete(ap);
	memdelete(target);
}

// `target:visible` true at 0 and false at 1.0 (the animation end), discrete.
static Ref<Animation> _make_visible_animation() {
	Ref<Animation> anim;
	anim.instantiate();
	anim->set_length(1.0);
	int track = anim->add_track(Animation::TYPE_VALUE);
	anim->track_set_path(track, NodePath("target:visible"));
	anim->value_track_set_update_mode(track, Animation::UPDATE_DISCRETE);
	anim->track_insert_key(track, 0.0, true);
	anim->track_insert_key(track, 1.0, false);
	return anim;
}

TEST_CASE("[SceneTree][Sequencer] Clips land exactly on their last frame") {
	Window *root = SceneTree::get_singleton()->get_root();

	Node2D *target = memnew(Node2D);
	target->set_name("target");
	root->add_child(target);
	Ref<AnimationLibrary> library = _make_x_library();
	library->add_animation("v", _make_visible_animation());
	AnimationPlayer *ap = _make_source("ap", library);
	root->add_child(ap);

	target->set_visible(false);

	SUBCASE("Clip ending at the sequence length, on the final frame") {
		Ref<Sequence> sequence = _make_sequence(2.0);
		sequence->add_track(_make_animation_track(NodePath("ap"), "a", 1.0, 1.0));
		sequence->add_track(_make_animation_track(NodePath("ap"), "v", 1.0, 1.0));
		SequencePlayer *player = _make_player(sequence);
		root->add_child(player);

		player->play(0.0);
		player->advance(1.5);
		CHECK(target->is_visible()); // The key at the clip's first frame applied on entry.
		player->advance(10.0);
		CHECK_FALSE(player->is_playing());
		CHECK(target->get_position().x == doctest::Approx(100.0).epsilon(1e-9));
		CHECK_FALSE(target->is_visible()); // The discrete key at the animation end applied.
		memdelete(player);
	}

	SUBCASE("A frame that jumps past the clip end") {
		Ref<Sequence> sequence = _make_sequence(4.0);
		sequence->add_track(_make_animation_track(NodePath("ap"), "a", 1.0, 1.0));
		sequence->add_track(_make_animation_track(NodePath("ap"), "v", 1.0, 1.0));
		SequencePlayer *player = _make_player(sequence);
		root->add_child(player);

		player->play(1.5);
		player->advance(0.4);
		CHECK(target->get_position().x == doctest::Approx(90.0));
		CHECK(target->is_visible());
		player->advance(0.4); // 1.9 -> 2.3: the clip ended in between.
		CHECK(target->get_position().x == doctest::Approx(100.0).epsilon(1e-9));
		CHECK_FALSE(target->is_visible());

		// A seek past the end applies the clip it left at its end too, whatever came before.
		player->seek(1.9);
		player->seek(2.3);
		CHECK(target->get_position().x == doctest::Approx(100.0).epsilon(1e-9));
		CHECK_FALSE(target->is_visible());
		memdelete(player);
	}

	memdelete(ap);
	memdelete(target);
}

TEST_CASE("[SceneTree][Sequencer] Events fire once, in order") {
	Window *root = SceneTree::get_singleton()->get_root();

	Ref<SequenceEventTrack> events;
	events.instantiate();
	events->add_key(0.5, "a");
	events->add_key(1.0, "b");
	events->add_key(1.5, "c");
	Ref<Sequence> sequence = _make_sequence(2.0);
	sequence->add_track(events);
	SequencePlayer *player = _make_player(sequence);
	root->add_child(player);
	SequencerEventLog *log = memnew(SequencerEventLog);
	log->watch(player);

	player->play(0.0);
	player->advance(0.6);
	CHECK(log->take() == "a");
	player->advance(0.6);
	CHECK(log->take() == "b");

	// One long frame crosses every key, each once, in time order.
	player->play(0.0);
	player->advance(1.9);
	CHECK(log->take() == "a,b,c");

	// Seeking fires nothing unless asked to, and never backward.
	player->seek(0.0);
	player->seek(1.9);
	CHECK(log->take() == "");
	player->seek(0.0);
	player->seek(1.9, true);
	CHECK(log->take() == "a,b,c");
	player->seek(0.2, true);
	CHECK(log->take() == "");

	// Looping: the end of the lap fires, then nothing until 0.5 is crossed again.
	player->set_loop(true);
	player->play(1.2);
	CHECK(log->take() == "");
	player->advance(1.0);
	CHECK(player->get_current_time() == doctest::Approx(0.2));
	CHECK(log->take() == "c");
	player->advance(0.2);
	CHECK(log->take() == "");
	player->advance(0.2);
	CHECK(log->take() == "a");

	memdelete(player);
	memdelete(log);
}

TEST_CASE("[SceneTree][Sequencer] Sub-sequence time mapping") {
	Window *root = SceneTree::get_singleton()->get_root();

	Node2D *target = memnew(Node2D);
	target->set_name("target");
	root->add_child(target);
	Ref<AnimationLibrary> library = _make_x_library();
	library->add_animation("b", _make_x_animation(200.0, 300.0));
	AnimationPlayer *ap = _make_source("ap", library);
	root->add_child(ap);

	Ref<Sequence> child = _make_sequence(1.0);
	child->add_track(_make_animation_track(NodePath("ap"), "a", 0.0, 1.0));

	Ref<SequenceSubSequenceTrack> sub_track;
	sub_track.instantiate();
	Ref<SequenceSubSequenceClip> sub_clip;
	sub_clip.instantiate();
	sub_clip->set_sequence(child);
	sub_clip->set_start(2.0);
	sub_clip->set_duration(1.0);
	sub_clip->set_speed(0.5);
	sub_clip->set_offset(0.0);
	sub_track->add_clip(sub_clip);
	Ref<Sequence> parent = _make_sequence(4.0);
	parent->add_track(sub_track);

	SequencePlayer *player = _make_player(parent);
	root->add_child(player);

	player->seek(3.0 - 0.01);
	CHECK(target->get_position().x == doctest::Approx(49.5).epsilon(0.02));

	// An edit to the nested sequence that needs a rebind (a newly used animation) is picked
	// up: the player watches every reachable sequence.
	Ref<SequenceAnimationClip> child_clip = child->get_track(0)->get_clip(0);
	child_clip->set_animation("b");
	player->seek(3.0 - 0.01);
	CHECK(target->get_position().x == doctest::Approx(249.5).epsilon(0.02));

	memdelete(player);
	memdelete(ap);
	memdelete(target);
}

TEST_CASE("[SceneTree][Sequencer] Sub-sequence events are merged in time order") {
	Window *root = SceneTree::get_singleton()->get_root();

	Ref<SequenceEventTrack> child_events;
	child_events.instantiate();
	child_events->add_key(0.0, "child_start"); // Parent time 2.0, ties with "parent".
	child_events->add_key(0.25, "child"); // Parent time 2.5.
	child_events->add_key(0.5, "child_end"); // Parent time 3.0: the clip end, excluded.
	child_events->add_key(0.75, "child_late"); // Parent time 3.5: outside the clip.
	Ref<Sequence> child = _make_sequence(1.0);
	child->add_track(child_events);

	Ref<SequenceEventTrack> parent_events;
	parent_events.instantiate();
	parent_events->add_key(2.0, "parent");
	parent_events->add_key(2.4, "parent_2");
	Ref<SequenceSubSequenceTrack> sub_track;
	sub_track.instantiate();
	Ref<SequenceSubSequenceClip> sub_clip;
	sub_clip.instantiate();
	sub_clip->set_sequence(child);
	sub_clip->set_start(2.0);
	sub_clip->set_duration(1.0);
	sub_clip->set_speed(0.5);
	sub_track->add_clip(sub_clip);

	Ref<Sequence> parent = _make_sequence(4.0);
	parent->add_track(parent_events);
	parent->add_track(sub_track);

	SequencePlayer *player = _make_player(parent);
	root->add_child(player);
	SequencerEventLog *log = memnew(SequencerEventLog);
	log->watch(player);

	const String expected = "parent,child_start,parent_2,child";

	// One long frame.
	player->play(0.0);
	player->advance(3.9);
	CHECK(log->take() == expected);

	// Small steps fire the same keys, each exactly once.
	player->play(0.0);
	for (int i = 0; i < 40; i++) {
		player->advance(0.1);
	}
	CHECK(log->take() == expected);

	// Track order breaks ties: the sub-sequence track moved first fires first.
	parent->move_track(1, 0);
	player->seek(0.0);
	player->seek(3.9, true);
	CHECK(log->take() == "child_start,parent,parent_2,child");

	memdelete(player);
	memdelete(log);
}

TEST_CASE("[SceneTree][Sequencer] Two players share one sequence") {
	Window *root = SceneTree::get_singleton()->get_root();

	Ref<Sequence> sequence = _make_sequence(4.0);
	sequence->add_track(_make_animation_track(NodePath("ap"), "a", 1.0, 1.0));

	Node *scenes[2];
	Node2D *targets[2];
	SequencePlayer *players[2];
	for (int i = 0; i < 2; i++) {
		scenes[i] = memnew(Node);
		scenes[i]->set_name(vformat("scene_%d", i));
		root->add_child(scenes[i]);
		targets[i] = memnew(Node2D);
		targets[i]->set_name("target");
		scenes[i]->add_child(targets[i]);
		scenes[i]->add_child(_make_source("ap", _make_x_library()));
		players[i] = _make_player(sequence);
		scenes[i]->add_child(players[i]);
	}

	players[0]->seek(1.25);
	players[1]->seek(1.75);
	CHECK(targets[0]->get_position().x == doctest::Approx(25.0));
	CHECK(targets[1]->get_position().x == doctest::Approx(75.0));

	for (int i = 0; i < 2; i++) {
		memdelete(scenes[i]);
	}
}

TEST_CASE("[SceneTree][Sequencer] A key at 0 fires on start, restart and wrap, not on resume") {
	Window *root = SceneTree::get_singleton()->get_root();

	Ref<SequenceEventTrack> events;
	events.instantiate();
	events->add_key(0.0, "zero");
	events->add_key(1.0, "one");
	Ref<Sequence> sequence = _make_sequence(2.0);
	sequence->add_track(events);
	SequencePlayer *player = _make_player(sequence);
	root->add_child(player);
	SequencerEventLog *log = memnew(SequencerEventLog);
	log->watch(player);

	player->play();
	CHECK(log->take() == "zero");
	player->pause();
	player->play(); // Resuming at 0 is not a start.
	CHECK(log->take() == "");
	player->advance(0.5);
	CHECK(log->take() == "");

	player->stop();
	player->play(); // From a stopped state.
	CHECK(log->take() == "zero");
	player->play(0.0); // Explicit restart.
	CHECK(log->take() == "zero");

	// A seek back to 0 re-arms the start.
	player->advance(0.5);
	player->pause();
	player->seek(0.0);
	player->play();
	CHECK(log->take() == "zero");

	player->set_loop(true);
	player->advance(2.1);
	CHECK(log->take() == "one,zero");

	// Non-finite steps neither poison the clock nor fire anything twice.
	player->advance(Math::INF);
	CHECK(Math::is_finite(player->get_current_time()));
	log->names.clear();
	const double time = player->get_current_time();
	player->set_speed_scale(Math::INF);
	player->advance(0.0);
	CHECK(player->get_current_time() == time);
	CHECK(log->take() == "");

	memdelete(player);
	memdelete(log);
}

TEST_CASE("[SceneTree][Sequencer] Handlers may change the transport") {
	Window *root = SceneTree::get_singleton()->get_root();

	Ref<SequenceEventTrack> events;
	events.instantiate();
	events->add_key(0.0, "zero");
	events->add_key(2.0, "end");
	Ref<Sequence> sequence = _make_sequence(2.0);
	sequence->add_track(events);
	SequencePlayer *player = _make_player(sequence);
	root->add_child(player);
	SequencerEventLog *log = memnew(SequencerEventLog);
	log->watch(player);
	SIGNAL_WATCH(player, "finished");

	SUBCASE("Stop from started") {
		player->connect(SNAME("started"), callable_mp(log, &SequencerEventLog::on_signal));
		log->action = SequencerEventLog::ACTION_STOP;
		player->play();
		CHECK_FALSE(player->is_playing());
		CHECK(player->get_current_time() == 0.0);
		CHECK(log->take() == ""); // No evaluation after the stop.
	}

	SUBCASE("Seek from the final frame's event") {
		log->action_on = "end";
		log->action = SequencerEventLog::ACTION_SEEK;
		log->action_time = 0.5;
		player->play();
		player->advance(5.0);
		CHECK(log->take() == "zero,end");
		CHECK(player->is_playing());
		CHECK(player->get_current_time() == doctest::Approx(0.5));
		SIGNAL_CHECK_FALSE("finished");
	}

	SUBCASE("Restart from finished") {
		player->connect(SNAME("finished"), callable_mp(log, &SequencerEventLog::on_signal));
		log->action = SequencerEventLog::ACTION_PLAY;
		log->action_time = 0.0;
		player->play();
		player->advance(5.0);
		SIGNAL_CHECK("finished", { {} });
		CHECK(player->is_playing());
		CHECK(player->get_current_time() == 0.0);
		CHECK(log->take() == "zero,end,zero");
	}

	SIGNAL_UNWATCH(player, "finished");
	memdelete(player);
	memdelete(log);
}

TEST_CASE("[SceneTree][Sequencer] A key at a clip's first frame applies when the clip is entered") {
	Window *root = SceneTree::get_singleton()->get_root();

	Node2D *target = memnew(Node2D);
	target->set_name("target");
	root->add_child(target);
	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation("v", _make_visible_animation()); // true at 0, false at 1.
	AnimationPlayer *ap = _make_source("ap", library);
	root->add_child(ap);
	target->set_visible(false);

	SUBCASE("Entered during a step") {
		Ref<Sequence> sequence = _make_sequence(3.0);
		sequence->add_track(_make_animation_track(NodePath("ap"), "v", 0.5, 1.0));
		SequencePlayer *player = _make_player(sequence);
		root->add_child(player);

		player->play(0.0);
		CHECK_FALSE(target->is_visible());
		player->advance(0.6); // Enters the clip at 0.5.
		CHECK(target->is_visible());
		memdelete(player);
	}

	SUBCASE("Entered at 0 by play(0), on a loop wrap and on a restart") {
		Ref<Sequence> sequence = _make_sequence(2.0);
		sequence->add_track(_make_animation_track(NodePath("ap"), "v", 0.0, 1.0));
		SequencePlayer *player = _make_player(sequence);
		root->add_child(player);

		player->play(0.0);
		CHECK(target->is_visible());
		player->advance(1.5); // Leaves the clip: its key at the end applies.
		CHECK_FALSE(target->is_visible());

		player->set_loop(true);
		player->advance(1.0); // Wraps to 0.5: the clip is entered again.
		CHECK(target->is_visible());

		player->set_loop(false);
		player->advance(1.4); // 1.9: left again.
		CHECK_FALSE(target->is_visible());
		player->advance(1.0); // Finishes.
		player->play(); // Restarts from the end.
		CHECK(target->is_visible());
		memdelete(player);
	}

	memdelete(ap);
	memdelete(target);
}

TEST_CASE("[SceneTree][Sequencer] A child clip ending with its trimming sub-sequence clip lands on the end") {
	Window *root = SceneTree::get_singleton()->get_root();

	Node2D *target = memnew(Node2D);
	target->set_name("target");
	root->add_child(target);
	AnimationPlayer *ap = _make_source("ap", _make_x_library());
	root->add_child(ap);

	// The child is longer than the clip that plays it: the clip trims it at child time 1.0,
	// exactly where the child's animation clip ends.
	Ref<Sequence> child = _make_sequence(4.0);
	child->add_track(_make_animation_track(NodePath("ap"), "a", 0.0, 1.0));
	Ref<SequenceSubSequenceTrack> sub_track;
	sub_track.instantiate();
	Ref<SequenceSubSequenceClip> sub_clip;
	sub_clip.instantiate();
	sub_clip->set_sequence(child);
	sub_clip->set_start(1.0);
	sub_clip->set_duration(1.0);
	sub_track->add_clip(sub_clip);
	Ref<Sequence> parent = _make_sequence(2.0);
	parent->add_track(sub_track);

	SequencePlayer *player = _make_player(parent);
	root->add_child(player);

	target->set_position(Vector2(-1.0, 0.0));
	player->seek(2.0);
	CHECK(target->get_position().x == doctest::Approx(100.0).epsilon(1e-9));

	memdelete(player);
	memdelete(ap);
	memdelete(target);
}

// The test runner creates an audio server only for "[Audio]" tests that are not "[SceneTree]"
// tests; audio players need one. Uses the dummy driver; the runner frees the server after the
// test. With `p_manual_mix`, the driver has no mixing thread: playback positions move only
// when the test calls mix(). The destructor (also run when a check aborts the test) mixes once
// so stopped playbacks leave the server's list, frees them (the runner never runs a frame,
// which would), and gives the driver its mixing thread back for later tests. A test case whose
// subcases each run its body reuses the server of the first run (freed after the last one).
struct SequencerAudioServer {
	bool manual_mix = false;

	explicit SequencerAudioServer(bool p_manual_mix) {
		manual_mix = p_manual_mix;
		AudioDriverDummy::get_dummy_singleton()->set_use_threads(!p_manual_mix);
		if (AudioServer::get_singleton()) {
			return;
		}
		AudioDriverManager::initialize(AudioDriverManager::get_driver_count() - 1); // The dummy driver.
		AudioServer *server = memnew(AudioServer);
		server->init();
	}

	int get_mix_rate() const {
		return AudioDriverDummy::get_dummy_singleton()->get_mix_rate();
	}

	void mix(int p_frames) {
		AudioDriverDummy *driver = AudioDriverDummy::get_dummy_singleton();
		Vector<int32_t> buffer;
		buffer.resize(p_frames * driver->get_channels());
		driver->mix_audio(p_frames, buffer.ptrw());
	}

	~SequencerAudioServer() {
		if (manual_mix && AudioServer::get_singleton()) {
			mix(256);
			AudioServer::get_singleton()->update();
		}
		AudioDriverDummy::get_dummy_singleton()->set_use_threads(true);
	}
};

static Camera2D *_make_camera_2d(const String &p_name) {
	Camera2D *camera = memnew(Camera2D);
	camera->set_name(p_name);
	SceneTree::get_singleton()->get_root()->add_child(camera);
	return camera;
}

static Ref<SequenceCameraCutClip> _make_cut_clip(const NodePath &p_camera, double p_start, double p_duration) {
	Ref<SequenceCameraCutClip> clip;
	clip.instantiate();
	clip->set_camera(p_camera);
	clip->set_start(p_start);
	clip->set_duration(p_duration);
	return clip;
}

// The SignalWatcher form of one emission with one argument.
static Array _emission(const Variant &p_arg) {
	Array args;
	args.push_back(p_arg);
	Array emissions;
	emissions.push_back(args);
	return emissions;
}

TEST_CASE("[SceneTree][Sequencer] Camera cuts") {
	Camera2D *cam_a = _make_camera_2d("cam_a");
	Camera2D *cam_b = _make_camera_2d("cam_b");
	Camera2D *cam_prev = _make_camera_2d("cam_prev");
	cam_prev->make_current();

	Ref<SequenceCameraCutTrack> cuts;
	cuts.instantiate();
	cuts->add_clip(_make_cut_clip(NodePath("cam_a"), 0.0, 1.0));
	cuts->add_clip(_make_cut_clip(NodePath("cam_b"), 1.0, 1.0));
	Ref<Sequence> sequence = _make_sequence(3.0);
	sequence->add_track(cuts);
	SequencePlayer *player = _make_player(sequence);
	SceneTree::get_singleton()->get_root()->add_child(player);
	SIGNAL_WATCH(player, "cut_changed");

	player->play(0.0);
	player->advance(0.1);
	CHECK(cam_a->is_current());
	SIGNAL_CHECK("cut_changed", _emission(cam_a));
	player->advance(1.0);
	CHECK(cam_b->is_current());
	SIGNAL_CHECK("cut_changed", _emission(cam_b));
	player->advance(1.0); // 2.1: a gap keeps the last camera.
	CHECK(cam_b->is_current());
	SIGNAL_CHECK_FALSE("cut_changed");

	player->stop();
	CHECK(cam_prev->is_current());

	// stop() forgets the last cut: playing again cuts to the same camera afresh.
	player->play();
	CHECK(cam_a->is_current());
	SIGNAL_CHECK("cut_changed", _emission(cam_a));

	// Seeks cut too (the editor scrubs with seek()); the end of playback restores.
	player->pause();
	player->seek(1.5);
	CHECK(cam_b->is_current());
	SIGNAL_CHECK("cut_changed", _emission(cam_b));
	player->play();
	player->advance(5.0);
	CHECK_FALSE(player->is_playing());
	CHECK(cam_prev->is_current());

	// Leaving the tree mid-playback restores too.
	player->play();
	CHECK(cam_a->is_current());
	SceneTree::get_singleton()->get_root()->remove_child(player);
	CHECK(cam_prev->is_current());
	CHECK(player->is_playing());
	SceneTree::get_singleton()->get_root()->add_child(player);
	player->advance(0.1); // Re-entering cuts again.
	CHECK(cam_a->is_current());
	player->stop();
	SIGNAL_DISCARD("cut_changed");

	SIGNAL_UNWATCH(player, "cut_changed");
	memdelete(player);
	memdelete(cam_a);
	memdelete(cam_b);
	memdelete(cam_prev);
}

TEST_CASE("[SceneTree][Sequencer] A parent's cut wins over a sub-sequence's") {
	Camera2D *cam_a = _make_camera_2d("cam_a");
	Camera2D *cam_b = _make_camera_2d("cam_b");

	Ref<SequenceCameraCutTrack> child_cuts;
	child_cuts.instantiate();
	child_cuts->add_clip(_make_cut_clip(NodePath("cam_b"), 0.0, 3.0));
	Ref<Sequence> child = _make_sequence(3.0);
	child->add_track(child_cuts);

	Ref<SequenceSubSequenceTrack> sub_track;
	sub_track.instantiate();
	Ref<SequenceSubSequenceClip> sub_clip;
	sub_clip.instantiate();
	sub_clip->set_sequence(child);
	sub_clip->set_duration(3.0);
	sub_track->add_clip(sub_clip);
	Ref<SequenceCameraCutTrack> cuts;
	cuts.instantiate();
	cuts->add_clip(_make_cut_clip(NodePath("cam_a"), 0.0, 1.0));

	// The sub-sequence track comes first: precedence is by depth, not track order.
	Ref<Sequence> parent = _make_sequence(3.0);
	parent->add_track(sub_track);
	parent->add_track(cuts);
	SequencePlayer *player = _make_player(parent);
	SceneTree::get_singleton()->get_root()->add_child(player);

	player->seek(0.5);
	CHECK(cam_a->is_current());
	player->seek(1.5); // No parent cut is active: the child's is used.
	CHECK(cam_b->is_current());
	player->seek(0.5);
	CHECK(cam_a->is_current());

	memdelete(player);
	memdelete(cam_a);
	memdelete(cam_b);
}

TEST_CASE("[SceneTree][Sequencer] Source mixer is suspended and restored") {
	Window *root = SceneTree::get_singleton()->get_root();

	Node2D *target = memnew(Node2D);
	target->set_name("target");
	root->add_child(target);
	AnimationPlayer *ap = _make_source("ap", _make_x_library());
	root->add_child(ap);
	AnimationPlayer *ap2 = _make_source("ap2", _make_x_library());
	root->add_child(ap2);
	REQUIRE(ap->is_active());

	Ref<Sequence> sequence = _make_sequence(4.0);
	sequence->add_track(_make_animation_track(NodePath("ap"), "a", 1.0, 1.0));
	SequencePlayer *player = _make_player(sequence);
	root->add_child(player);

	player->play();
	CHECK_FALSE(ap->is_active());
	player->stop();
	CHECK(ap->is_active());

	player->play();
	root->remove_child(player);
	CHECK(ap->is_active());
	root->add_child(player); // Still playing: the next evaluation suspends it again.
	player->advance(0.1);
	CHECK_FALSE(ap->is_active());

	// A source bound during playback is suspended too; the end of playback restores both.
	sequence->add_track(_make_animation_track(NodePath("ap2"), "a", 1.0, 1.0));
	player->advance(0.1);
	CHECK_FALSE(ap2->is_active());
	// A source no track uses any more is restored at the rebind, while still playing.
	sequence->remove_track(sequence->get_track_count() - 1);
	player->advance(0.1);
	CHECK(player->is_playing());
	CHECK(ap2->is_active());
	CHECK_FALSE(ap->is_active());
	sequence->add_track(_make_animation_track(NodePath("ap2"), "a", 1.0, 1.0));
	player->advance(0.1);
	CHECK_FALSE(ap2->is_active());
	player->advance(10.0);
	CHECK_FALSE(player->is_playing());
	CHECK(ap->is_active());
	CHECK(ap2->is_active());

	// The previous value is restored, not forced to true.
	ap->set_active(false);
	player->play();
	player->stop();
	CHECK_FALSE(ap->is_active());

	memdelete(player);
	memdelete(ap2);
	memdelete(ap);
	memdelete(target);
}

TEST_CASE("[SceneTree][Sequencer] Missing or freed targets are skipped") {
	Window *root = SceneTree::get_singleton()->get_root();

	Node2D *target = memnew(Node2D);
	target->set_name("target");
	root->add_child(target);
	AnimationPlayer *ap = _make_source("ap", _make_x_library());
	root->add_child(ap);

	SUBCASE("Unresolved mixer path") {
		Ref<Sequence> sequence = _make_sequence(4.0);
		sequence->add_track(_make_animation_track(NodePath("does_not_exist"), "a", 1.0, 1.0));
		SequencePlayer *player = _make_player(sequence);
		root->add_child(player);

		ERR_PRINT_OFF;
		player->seek(1.5);
		ERR_PRINT_ON;
		CHECK(player->get_configuration_warnings().size() == 1);
		memdelete(player);
	}

	SUBCASE("Wrong types, missing animation, overlapping clips") {
		Ref<Sequence> sequence = _make_sequence(4.0);
		sequence->add_track(_make_animation_track(NodePath("ap"), "a", 0.0, 1.0)); // Valid.
		sequence->add_track(_make_animation_track(NodePath("ap"), "missing", 0.0, 1.0));
		sequence->add_track(_make_animation_track(NodePath("target"), "a", 0.0, 1.0)); // Not a mixer.
		Ref<SequenceCameraCutTrack> cuts;
		cuts.instantiate();
		cuts->add_clip(_make_cut_clip(NodePath("target"), 0.0, 1.0)); // Not a camera.
		Camera2D *disabled = _make_camera_2d("disabled");
		disabled->set_enabled(false);
		cuts->add_clip(_make_cut_clip(NodePath("disabled"), 1.0, 1.0)); // Cannot be current.
		sequence->add_track(cuts);
		Ref<SequenceAudioTrack> audio;
		audio.instantiate();
		audio->set_player(NodePath("target")); // Not an audio player.
		sequence->add_track(audio);
		// Three clips overlapping at 0.5 (only the setter for saved data accepts that).
		Ref<SequenceAnimationTrack> crowded = _make_animation_track(NodePath("ap"), "a", 0.0, 1.0);
		TypedArray<SequenceClip> clips = crowded->get_clips();
		for (int i = 0; i < 2; i++) {
			Ref<SequenceAnimationClip> clip;
			clip.instantiate();
			clip->set_animation("a");
			clip->set_start(0.25 * (i + 1));
			clips.push_back(clip);
		}
		crowded->set_clips(clips);
		sequence->add_track(crowded);

		SequencePlayer *player = _make_player(sequence);
		root->add_child(player);
		CHECK(player->get_configuration_warnings().size() == 6);
		ERR_PRINT_OFF;
		player->seek(0.5); // Skips what does not resolve.
		player->seek(1.5); // Skips the disabled camera.
		ERR_PRINT_ON;
		CHECK_FALSE(disabled->is_current());
		CHECK(player->get_configuration_warnings().size() == 6);
		memdelete(player);
		memdelete(disabled);
	}

	SUBCASE("Freed while playing") {
		SequencerAudioServer audio_server(false);
		Camera2D *camera = _make_camera_2d("camera");
		AudioStreamPlayer *audio_player = memnew(AudioStreamPlayer);
		audio_player->set_name("audio");
		root->add_child(audio_player);

		Ref<Sequence> sequence = _make_sequence(4.0);
		sequence->add_track(_make_animation_track(NodePath("ap"), "a", 0.0, 2.0));
		Ref<SequenceCameraCutTrack> cuts;
		cuts.instantiate();
		cuts->add_clip(_make_cut_clip(NodePath("camera"), 0.0, 2.0));
		sequence->add_track(cuts);
		Ref<SequenceAudioTrack> audio;
		audio.instantiate();
		audio->set_player(NodePath("audio"));
		Ref<SequenceAudioClip> audio_clip;
		audio_clip.instantiate();
		audio_clip->set_duration(2.0);
		audio->add_clip(audio_clip); // No stream: skipped.
		sequence->add_track(audio);
		SequencePlayer *player = _make_player(sequence);
		root->add_child(player);

		ERR_PRINT_OFF;
		player->play();
		memdelete(target);
		player->advance(0.1);
		memdelete(ap);
		player->advance(0.1);
		memdelete(camera);
		player->advance(0.1);
		memdelete(audio_player);
		player->advance(0.1);
		player->stop();
		ERR_PRINT_ON;
		CHECK(player->get_current_time() == 0.0);
		memdelete(player);
		target = nullptr;
		ap = nullptr;
	}

	SUBCASE("Clip removed while playing") {
		Ref<SequenceAnimationTrack> track = _make_animation_track(NodePath("ap"), "a", 0.0, 2.0);
		Ref<Sequence> sequence = _make_sequence(4.0);
		sequence->add_track(track);
		SequencePlayer *player = _make_player(sequence);
		root->add_child(player);

		player->play();
		player->advance(0.5);
		track->remove_clip(0);
		player->advance(0.1);
		CHECK(player->get_current_time() == doctest::Approx(0.6));
		memdelete(player);
	}

	if (ap) {
		memdelete(ap);
	}
	if (target) {
		memdelete(target);
	}
}

// `p_seconds` of 16-bit mono silence.
static Ref<AudioStreamWAV> _make_silence(double p_seconds) {
	Ref<AudioStreamWAV> stream;
	stream.instantiate();
	stream->set_format(AudioStreamWAV::FORMAT_16_BITS);
	stream->set_mix_rate(44100);
	stream->set_stereo(false);
	Vector<uint8_t> data;
	data.resize(int(p_seconds * 44100) * 2);
	data.fill(0);
	stream->set_data(data);
	return stream;
}

TEST_CASE("[SceneTree][Sequencer] Audio clips start, follow and stop") {
	SequencerAudioServer audio_server(true); // Nothing mixes: a stream's position moves only when re-seeked.
	Window *root = SceneTree::get_singleton()->get_root();

	Ref<AudioStreamWAV> original = _make_silence(0.5);
	Ref<AudioStreamWAV> stream = _make_silence(2.0);
	AudioStreamPlayer *audio_player = memnew(AudioStreamPlayer);
	audio_player->set_name("audio");
	audio_player->set_stream(original);
	audio_player->set_volume_db(-3.0);
	root->add_child(audio_player);

	Ref<SequenceAudioTrack> track;
	track.instantiate();
	track->set_player(NodePath("audio"));
	Ref<SequenceAudioClip> clip;
	clip.instantiate();
	clip->set_stream(stream);
	clip->set_start(1.0);
	clip->set_duration(1.0);
	clip->set_offset(0.25);
	clip->set_volume_db(-6.0);
	track->add_clip(clip);
	Ref<Sequence> sequence = _make_sequence(3.0);
	sequence->add_track(track);
	SequencePlayer *player = _make_player(sequence);
	root->add_child(player);

	// The WAV playback reports its position a few ms ahead (its resampler reads ahead on start).
	const double tolerance = 0.005;

	player->play(0.0);
	player->advance(0.5);
	CHECK_FALSE(audio_player->is_playing());
	CHECK(audio_player->get_stream() == original);

	player->advance(0.75); // 1.25: the clip started at its local time 0.5.
	CHECK(audio_player->is_playing());
	CHECK(audio_player->get_stream() == stream);
	CHECK(audio_player->get_volume_db() == doctest::Approx(-6.0));
	CHECK(Math::abs(audio_player->get_playback_position() - 0.5) < tolerance);

	// Continuous playback leaves the stream alone until it drifts more than 50 ms.
	player->advance(0.04); // 40 ms behind.
	CHECK(Math::abs(audio_player->get_playback_position() - 0.5) < tolerance);
	player->advance(0.02); // 60 ms behind: re-seeked.
	CHECK(Math::abs(audio_player->get_playback_position() - 0.56) < tolerance);

	player->pause();
	CHECK(audio_player->get_stream_paused());
	player->play();
	CHECK_FALSE(audio_player->get_stream_paused());
	CHECK(audio_player->is_playing());

	player->advance(1.0); // 2.31: the clip ended.
	CHECK_FALSE(audio_player->is_playing());

	player->seek(1.5); // A seek while playing starts it at the new time.
	CHECK(audio_player->is_playing());
	CHECK(Math::abs(audio_player->get_playback_position() - 0.75) < tolerance);
	player->seek(1.52); // A seek re-seeks even a small step.
	CHECK(Math::abs(audio_player->get_playback_position() - 0.77) < tolerance);

	// stop() stops the stream and puts the player's own stream and volume back.
	player->stop();
	CHECK_FALSE(audio_player->is_playing());
	CHECK(audio_player->get_stream() == original);
	CHECK(audio_player->get_volume_db() == doctest::Approx(-3.0));

	// Not playing: a seek does not start audio.
	player->seek(1.5);
	CHECK_FALSE(audio_player->is_playing());

	// Resuming starts the clip; the end of playback stops it.
	player->play();
	player->advance(0.1);
	CHECK(audio_player->is_playing());
	CHECK(Math::abs(audio_player->get_playback_position() - 0.85) < tolerance);
	player->advance(5.0);
	CHECK_FALSE(player->is_playing());
	CHECK_FALSE(audio_player->is_playing());
	CHECK(audio_player->get_stream() == original);

#ifdef TOOLS_ENABLED
	// In the editor, audio starts only during playback and never on a seek (scrubbing is
	// silent; a seek stops it, and the next playback step starts it again).
	Engine::get_singleton()->set_editor_hint(true);
	player->play(0.0);
	player->seek(1.5);
	CHECK_FALSE(audio_player->is_playing());
	player->advance(0.1);
	CHECK(audio_player->is_playing());
	CHECK(Math::abs(audio_player->get_playback_position() - 0.85) < tolerance);
	player->seek(1.7);
	CHECK_FALSE(audio_player->is_playing());
	player->advance(0.1);
	CHECK(Math::abs(audio_player->get_playback_position() - 1.05) < tolerance);
	player->stop();
	CHECK_FALSE(audio_player->is_playing());
	Engine::get_singleton()->set_editor_hint(false);
#endif // TOOLS_ENABLED

	memdelete(player);
	memdelete(audio_player);
}

TEST_CASE("[SceneTree][Sequencer] Audio follows the playback rate") {
	SequencerAudioServer audio_server(true);
	Window *root = SceneTree::get_singleton()->get_root();

	AudioStreamPlayer *audio_player = memnew(AudioStreamPlayer);
	audio_player->set_name("audio");
	audio_player->set_pitch_scale(1.25);
	root->add_child(audio_player);

	Ref<SequenceAudioTrack> track;
	track.instantiate();
	track->set_player(NodePath("audio"));
	Ref<SequenceAudioClip> clip;
	clip.instantiate();
	clip->set_stream(_make_silence(4.0));
	clip->set_duration(3.0);
	track->add_clip(clip);

	SUBCASE("speed_scale") {
		Ref<Sequence> sequence = _make_sequence(4.0);
		sequence->add_track(track);
		SequencePlayer *player = _make_player(sequence);
		root->add_child(player);
		player->set_speed_scale(0.5);

		player->play(0.0);
		REQUIRE(audio_player->is_playing());
		CHECK(audio_player->get_pitch_scale() == doctest::Approx(0.5));
		const Ref<AudioStreamPlayback> playback = audio_player->get_stream_playback();

		// One second of real time in 20 ms frames: the stream plays at half speed like the
		// sequence, so it never drifts and is never restarted.
		const int frames = audio_server.get_mix_rate() / 50;
		for (int i = 0; i < 50; i++) {
			audio_server.mix(frames);
			player->advance(double(frames) / audio_server.get_mix_rate());
		}
		CHECK(player->get_current_time() == doctest::Approx(0.5));
		CHECK(audio_player->get_stream_playback() == playback);
		CHECK(Math::abs(audio_player->get_playback_position() - 0.5) < 0.01);

		// A rate of 0 pauses the stream; a positive rate resumes it at the new pitch.
		player->set_speed_scale(0.0);
		player->advance(0.02);
		CHECK(audio_player->get_stream_paused());
		player->set_speed_scale(2.0);
		player->advance(0.02);
		CHECK_FALSE(audio_player->get_stream_paused());
		CHECK(audio_player->get_pitch_scale() == doctest::Approx(2.0));
		CHECK(audio_player->get_stream_playback() == playback);

		player->stop();
		CHECK(audio_player->get_pitch_scale() == doctest::Approx(1.25));
		memdelete(player);
	}

	SUBCASE("Sub-sequence clip speed") {
		Ref<Sequence> child = _make_sequence(4.0);
		child->add_track(track);
		Ref<SequenceSubSequenceTrack> sub_track;
		sub_track.instantiate();
		Ref<SequenceSubSequenceClip> sub_clip;
		sub_clip.instantiate();
		sub_clip->set_sequence(child);
		sub_clip->set_duration(4.0);
		sub_clip->set_speed(0.5);
		sub_track->add_clip(sub_clip);
		Ref<Sequence> parent = _make_sequence(4.0);
		parent->add_track(sub_track);
		SequencePlayer *player = _make_player(parent);
		root->add_child(player);
		player->set_speed_scale(0.5);

		player->play(0.0);
		REQUIRE(audio_player->is_playing());
		CHECK(audio_player->get_pitch_scale() == doctest::Approx(0.25));
		player->stop();
		CHECK(audio_player->get_pitch_scale() == doctest::Approx(1.25));
		memdelete(player);
	}

	memdelete(audio_player);
}

#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][Sequencer] A Camera3D cut is undone, including when no camera was current") {
	Window *root = SceneTree::get_singleton()->get_root();

	Camera3D *camera = memnew(Camera3D);
	camera->set_name("camera");
	root->add_child(camera); // The first camera becomes current by itself.
	camera->clear_current(false);
	REQUIRE(root->get_camera_3d() == nullptr);

	Ref<SequenceCameraCutTrack> cuts;
	cuts.instantiate();
	cuts->add_clip(_make_cut_clip(NodePath("camera"), 0.0, 1.0));
	Ref<Sequence> sequence = _make_sequence(2.0);
	sequence->add_track(cuts);
	SequencePlayer *player = _make_player(sequence);
	root->add_child(player);

	player->play(0.0);
	CHECK(root->get_camera_3d() == camera);
	player->stop();
	CHECK(root->get_camera_3d() == nullptr);

	// With a previous camera: it is current again afterwards.
	Camera3D *previous = memnew(Camera3D);
	previous->set_name("previous");
	root->add_child(previous);
	previous->make_current();
	player->play(0.0);
	CHECK(root->get_camera_3d() == camera);
	player->stop();
	CHECK(root->get_camera_3d() == previous);

	memdelete(player);
	memdelete(previous);
	memdelete(camera);
}
#endif // _3D_DISABLED

TEST_CASE("[SceneTree][Sequencer] Internal mixers take no part in reset on save") {
	SequenceMixer *mixer = memnew(SequenceMixer);
	CHECK_FALSE(mixer->is_reset_on_save_enabled());
	memdelete(mixer);

	// The editor's save pass walks internal children too: a bound mixer holding a filtered RESET
	// must stay out of it.
	Window *root = SceneTree::get_singleton()->get_root();
	Node2D *target = memnew(Node2D);
	target->set_name("target");
	root->add_child(target);
	Ref<AnimationLibrary> library = _make_x_library();
	library->add_animation("RESET", _make_x_animation(10.0, 10.0));
	AnimationPlayer *ap = _make_source("ap", library);
	root->add_child(ap);
	Ref<Sequence> sequence = _make_sequence(4.0);
	sequence->add_track(_make_animation_track(NodePath("ap"), "a", 1.0, 1.0));
	SequencePlayer *player = _make_player(sequence);
	root->add_child(player);

	player->ensure_bound();
	player->seek(1.5);
	LocalVector<ObjectID> mixers;
	player->get_mixers(mixers);
	REQUIRE(mixers.size() == 1);
	SequenceMixer *bound = ObjectDB::get_instance<SequenceMixer>(mixers[0]);
	REQUIRE(bound);
	CHECK(bound->has_animation("RESET"));
	CHECK_FALSE(bound->is_reset_on_save_enabled());

	memdelete(player);
	memdelete(ap);
	memdelete(target);
}

TEST_CASE("[SceneTree][Sequencer] A seek past a clip applies its end pose") {
	Window *root = SceneTree::get_singleton()->get_root();

	Node2D *target = memnew(Node2D);
	target->set_name("target");
	root->add_child(target);
	Ref<AnimationLibrary> library = _make_x_library(); // x: 0 -> 100 over 1 s.
	library->add_animation("v", _make_visible_animation()); // true at 0, false at 1.
	AnimationPlayer *ap = _make_source("ap", library);
	root->add_child(ap);
	target->set_visible(false);

	SUBCASE("Animation track") {
		Ref<Sequence> sequence = _make_sequence(4.0);
		sequence->add_track(_make_animation_track(NodePath("ap"), "a", 1.0, 1.0));
		sequence->add_track(_make_animation_track(NodePath("ap"), "v", 1.0, 1.0));
		SequencePlayer *player = _make_player(sequence);
		root->add_child(player);

		// Before the first clip, values are left as they are.
		target->set_position(Vector2(-1.0, 0.0));
		player->seek(0.5);
		CHECK(target->get_position().x == doctest::Approx(-1.0));
		CHECK_FALSE(target->is_visible());

		// "Skip the cutscene": the clip ended before the sequence does.
		player->seek(4.0);
		CHECK(target->get_position().x == doctest::Approx(100.0).epsilon(1e-9));
		CHECK_FALSE(target->is_visible());

		// The same pose whatever was evaluated before.
		player->seek(1.5);
		CHECK(target->get_position().x == doctest::Approx(50.0));
		CHECK(target->is_visible());
		player->seek(3.0);
		CHECK(target->get_position().x == doctest::Approx(100.0).epsilon(1e-9));
		CHECK_FALSE(target->is_visible());

		// play(from) is a seek too.
		player->seek(1.5);
		player->play(3.0);
		CHECK(target->get_position().x == doctest::Approx(100.0).epsilon(1e-9));
		CHECK_FALSE(target->is_visible());
		player->stop();
		memdelete(player);
	}

	SUBCASE("Through a sub-sequence") {
		// The child's clips end at child time 1 (parent time 2); the sub-sequence clip that
		// plays the child runs until parent time 3.
		Ref<Sequence> child = _make_sequence(4.0);
		child->add_track(_make_animation_track(NodePath("ap"), "a", 0.0, 1.0));
		child->add_track(_make_animation_track(NodePath("ap"), "v", 0.0, 1.0));
		Ref<SequenceSubSequenceTrack> sub_track;
		sub_track.instantiate();
		Ref<SequenceSubSequenceClip> sub_clip;
		sub_clip.instantiate();
		sub_clip->set_sequence(child);
		sub_clip->set_start(1.0);
		sub_clip->set_duration(2.0);
		sub_track->add_clip(sub_clip);
		Ref<Sequence> parent = _make_sequence(4.0);
		parent->add_track(sub_track);
		SequencePlayer *player = _make_player(parent);
		root->add_child(player);

		player->seek(1.5);
		CHECK(target->get_position().x == doctest::Approx(50.0));
		CHECK(target->is_visible());
		// In a gap of the child, inside the sub-sequence clip.
		player->seek(2.5);
		CHECK(target->get_position().x == doctest::Approx(100.0).epsilon(1e-9));
		CHECK_FALSE(target->is_visible());

		// After the sub-sequence clip: the child is evaluated at the clip's end.
		player->seek(1.5);
		player->seek(4.0);
		CHECK(target->get_position().x == doctest::Approx(100.0).epsilon(1e-9));
		CHECK_FALSE(target->is_visible());
		memdelete(player);
	}

	memdelete(ap);
	memdelete(target);
}

TEST_CASE("[SceneTree][Sequencer] A sub-sequence clip ending mid-frame applies the child's end") {
	Window *root = SceneTree::get_singleton()->get_root();

	Node2D *target = memnew(Node2D);
	target->set_name("target");
	root->add_child(target);
	Ref<AnimationLibrary> library = _make_x_library();
	library->add_animation("v", _make_visible_animation());
	AnimationPlayer *ap = _make_source("ap", library);
	root->add_child(ap);
	target->set_visible(false);

	SUBCASE("The child's clips end with the sub-sequence clip") {
		Ref<Sequence> child = _make_sequence(1.0);
		child->add_track(_make_animation_track(NodePath("ap"), "a", 0.0, 1.0));
		child->add_track(_make_animation_track(NodePath("ap"), "v", 0.0, 1.0));
		Ref<SequenceSubSequenceTrack> sub_track;
		sub_track.instantiate();
		Ref<SequenceSubSequenceClip> sub_clip;
		sub_clip.instantiate();
		sub_clip->set_sequence(child);
		sub_clip->set_start(1.0);
		sub_clip->set_duration(1.0);
		sub_track->add_clip(sub_clip);
		Ref<Sequence> parent = _make_sequence(4.0);
		parent->add_track(sub_track);
		SequencePlayer *player = _make_player(parent);
		root->add_child(player);

		player->play(1.5);
		player->advance(0.4);
		CHECK(target->get_position().x == doctest::Approx(90.0));
		CHECK(target->is_visible());
		player->advance(0.4); // 1.9 -> 2.3: the sub-sequence clip ended in between.
		CHECK(target->get_position().x == doctest::Approx(100.0).epsilon(1e-9));
		CHECK_FALSE(target->is_visible()); // The discrete key at the nested animation's end.
		memdelete(player);
	}

	SUBCASE("The child's clip ends during the same step") {
		Ref<Sequence> child = _make_sequence(1.0);
		child->add_track(_make_animation_track(NodePath("ap"), "a", 0.0, 0.5));
		Ref<SequenceSubSequenceTrack> sub_track;
		sub_track.instantiate();
		Ref<SequenceSubSequenceClip> sub_clip;
		sub_clip.instantiate();
		sub_clip->set_sequence(child);
		sub_clip->set_start(1.0);
		sub_clip->set_duration(1.0);
		sub_track->add_clip(sub_clip);
		Ref<Sequence> parent = _make_sequence(4.0);
		parent->add_track(sub_track);
		SequencePlayer *player = _make_player(parent);
		root->add_child(player);

		player->play(1.3);
		CHECK(target->get_position().x == doctest::Approx(30.0));
		player->advance(0.9); // Child 0.3 -> past the end of both clips.
		CHECK(target->get_position().x == doctest::Approx(50.0).epsilon(1e-9)); // The child clip's end.
		memdelete(player);
	}

	memdelete(ap);
	memdelete(target);
}

TEST_CASE("[SceneTree][Sequencer] Players sharing a source mixer restore it once, at the last release") {
	Window *root = SceneTree::get_singleton()->get_root();

	Node2D *target = memnew(Node2D);
	target->set_name("target");
	root->add_child(target);
	AnimationPlayer *ap = _make_source("ap", _make_x_library());
	root->add_child(ap);

	Ref<Sequence> sequence = _make_sequence(4.0);
	sequence->add_track(_make_animation_track(NodePath("ap"), "a", 1.0, 1.0));
	SequencePlayer *first = _make_player(sequence);
	root->add_child(first);
	SequencePlayer *second = _make_player(sequence);
	root->add_child(second);

	SUBCASE("Stopped in start order") {
		first->play();
		second->play();
		CHECK_FALSE(ap->is_active());
		first->stop();
		CHECK_FALSE(ap->is_active()); // Still used by the second player.
		second->stop();
		CHECK(ap->is_active());
	}

	SUBCASE("Stopped in reverse order") {
		first->play();
		second->play();
		second->stop();
		CHECK_FALSE(ap->is_active());
		first->stop();
		CHECK(ap->is_active());
	}

	SUBCASE("Finished in start order") {
		first->play();
		second->play();
		first->advance(10.0);
		CHECK_FALSE(first->is_playing());
		CHECK_FALSE(ap->is_active());
		second->advance(10.0);
		CHECK(ap->is_active());
	}

	SUBCASE("The value before the first suspension is restored") {
		ap->set_active(false);
		first->play();
		second->play();
		first->stop();
		second->stop();
		CHECK_FALSE(ap->is_active());
	}

	memdelete(second);
	memdelete(first);
	memdelete(ap);
	memdelete(target);
}

TEST_CASE("[SceneTree][Sequencer] Players cutting on one viewport hand the camera back in any order") {
	Camera2D *cam_prev = _make_camera_2d("cam_prev");
	Camera2D *cam_a = _make_camera_2d("cam_a");
	Camera2D *cam_b = _make_camera_2d("cam_b");
	cam_prev->make_current();

	Ref<SequenceCameraCutTrack> cuts_a;
	cuts_a.instantiate();
	cuts_a->add_clip(_make_cut_clip(NodePath("cam_a"), 0.0, 4.0));
	Ref<Sequence> sequence_a = _make_sequence(4.0);
	sequence_a->add_track(cuts_a);
	Ref<SequenceCameraCutTrack> cuts_b;
	cuts_b.instantiate();
	cuts_b->add_clip(_make_cut_clip(NodePath("cam_b"), 0.0, 4.0));
	Ref<Sequence> sequence_b = _make_sequence(4.0);
	sequence_b->add_track(cuts_b);

	SequencePlayer *first = _make_player(sequence_a);
	SceneTree::get_singleton()->get_root()->add_child(first);
	SequencePlayer *second = _make_player(sequence_b);
	SceneTree::get_singleton()->get_root()->add_child(second);

	first->play(0.0);
	CHECK(cam_a->is_current());
	second->play(0.0);
	CHECK(cam_b->is_current());

	SUBCASE("Stopped in start order") {
		first->stop();
		CHECK(cam_b->is_current()); // Not taken from the player still running.
		second->stop();
		CHECK(cam_prev->is_current()); // No stale cut camera is left current.
	}

	SUBCASE("Stopped in reverse order") {
		second->stop();
		CHECK(cam_a->is_current()); // Back to the first player's cut.
		first->stop();
		CHECK(cam_prev->is_current());
	}

	memdelete(second);
	memdelete(first);
	memdelete(cam_b);
	memdelete(cam_a);
	memdelete(cam_prev);
}

#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][Sequencer] Players cutting Camera3Ds hand the camera back in any order") {
	Window *root = SceneTree::get_singleton()->get_root();
	Camera3D *cameras[3];
	const char *names[3] = { "previous", "cam_a", "cam_b" };
	for (int i = 0; i < 3; i++) {
		cameras[i] = memnew(Camera3D);
		cameras[i]->set_name(names[i]);
		root->add_child(cameras[i]);
	}
	cameras[0]->make_current();

	SequencePlayer *players[2];
	for (int i = 0; i < 2; i++) {
		Ref<SequenceCameraCutTrack> cuts;
		cuts.instantiate();
		cuts->add_clip(_make_cut_clip(NodePath(names[i + 1]), 0.0, 4.0));
		Ref<Sequence> sequence = _make_sequence(4.0);
		sequence->add_track(cuts);
		players[i] = _make_player(sequence);
		root->add_child(players[i]);
	}

	players[0]->play(0.0);
	players[1]->play(0.0);
	CHECK(root->get_camera_3d() == cameras[2]);
	players[0]->stop();
	CHECK(root->get_camera_3d() == cameras[2]);
	players[1]->stop();
	CHECK(root->get_camera_3d() == cameras[0]);

	for (int i = 0; i < 2; i++) {
		memdelete(players[i]);
	}
	for (int i = 0; i < 3; i++) {
		memdelete(cameras[i]);
	}
}
#endif // _3D_DISABLED

TEST_CASE("[SceneTree][Sequencer] quit_on_finish keeps the last frame's scene state") {
	Window *root = SceneTree::get_singleton()->get_root();

	Camera2D *cam_prev = _make_camera_2d("cam_prev");
	Camera2D *cam_a = _make_camera_2d("cam_a");
	cam_prev->make_current();
	Node2D *target = memnew(Node2D);
	target->set_name("target");
	root->add_child(target);
	AnimationPlayer *ap = _make_source("ap", _make_x_library());
	root->add_child(ap);

	Ref<SequenceCameraCutTrack> cuts;
	cuts.instantiate();
	cuts->add_clip(_make_cut_clip(NodePath("cam_a"), 0.0, 2.0));
	Ref<Sequence> sequence = _make_sequence(2.0);
	sequence->add_track(cuts);
	sequence->add_track(_make_animation_track(NodePath("ap"), "a", 0.0, 1.0));
	SequencePlayer *player = _make_player(sequence);
	player->set_quit_on_finish(true);
	root->add_child(player);
	SIGNAL_WATCH(player, "finished");

	// Finishing asks the tree to quit (the test tree only records the request). Movie Maker
	// renders and writes one more frame after that: it must still show the cut.
	player->play(0.0);
	player->advance(5.0);
	CHECK_FALSE(player->is_playing());
	SIGNAL_CHECK("finished", { {} });
	CHECK(cam_a->is_current());
	CHECK_FALSE(ap->is_active());

	// Leaving the tree during the teardown restores.
	root->remove_child(player);
	CHECK(cam_prev->is_current());
	CHECK(ap->is_active());

	SIGNAL_UNWATCH(player, "finished");
	memdelete(player);
	memdelete(ap);
	memdelete(target);
	memdelete(cam_a);
	memdelete(cam_prev);
}

TEST_CASE("[SceneTree][Sequencer] A source mixer removed from the tree is not driven") {
	Window *root = SceneTree::get_singleton()->get_root();

	Node2D *target = memnew(Node2D);
	target->set_name("target");
	root->add_child(target);
	AnimationPlayer *ap = _make_source("ap", _make_x_library());
	root->add_child(ap);

	Ref<Sequence> sequence = _make_sequence(4.0);
	sequence->add_track(_make_animation_track(NodePath("ap"), "a", 1.0, 1.0));
	SequencePlayer *player = _make_player(sequence);
	root->add_child(player);

	player->seek(1.5);
	CHECK(target->get_position().x == doctest::Approx(50.0));

	root->remove_child(ap);
	ERR_PRINT_OFF; // The path no longer resolves.
	player->seek(1.25);
	player->seek(1.75);
	ERR_PRINT_ON;
	CHECK(target->get_position().x == doctest::Approx(50.0));

	memdelete(player);
	memdelete(ap);
	memdelete(target);
}

TEST_CASE("[Sequencer] Sub-sequence cycles are rejected at assignment") {
	// A plays B: A -> B. `other` is unrelated.
	Ref<Sequence> a = _make_sequence(4.0);
	Ref<Sequence> b = _make_sequence(4.0);
	Ref<Sequence> other = _make_sequence(4.0);
	Ref<SequenceSubSequenceTrack> track_a;
	track_a.instantiate();
	Ref<SequenceSubSequenceTrack> track_b;
	track_b.instantiate();
	a->add_track(track_a);
	b->add_track(track_b);
	Ref<SequenceSubSequenceClip> a_to_b;
	a_to_b.instantiate();
	a_to_b->set_sequence(b);
	REQUIRE(track_a->add_clip(a_to_b) == 0);

	SUBCASE("SequenceSubSequenceClip.sequence") {
		Ref<SequenceSubSequenceClip> clip_a;
		clip_a.instantiate();
		clip_a->set_sequence(other);
		clip_a->set_start(2.0);
		track_a->add_clip(clip_a);
		Ref<SequenceSubSequenceClip> clip_b;
		clip_b.instantiate();
		clip_b->set_sequence(other);
		track_b->add_clip(clip_b);

		ERR_PRINT_OFF;
		clip_a->set_sequence(a); // Direct: A -> A.
		clip_b->set_sequence(a); // Indirect: A -> B -> A.
		ERR_PRINT_ON;
		CHECK(clip_a->get_sequence() == other);
		CHECK(clip_b->get_sequence() == other);

		// Not cycles.
		clip_a->set_sequence(b);
		CHECK(clip_a->get_sequence() == b);
		clip_b->set_sequence(Ref<Sequence>());
		CHECK(clip_b->get_sequence().is_null());
	}

	SUBCASE("SequenceTrack.add_clip and clips") {
		Ref<SequenceSubSequenceClip> to_a;
		to_a.instantiate();
		to_a->set_sequence(a);
		Ref<SequenceSubSequenceClip> to_other;
		to_other.instantiate();
		to_other->set_sequence(other);

		ERR_PRINT_OFF;
		CHECK(track_a->add_clip(to_a) == -1); // Direct.
		CHECK(track_b->add_clip(to_a) == -1); // Indirect.
		ERR_PRINT_ON;
		CHECK(track_a->get_clip_count() == 1);
		CHECK(track_b->get_clip_count() == 0);

		// A clip list that would close a loop is refused as a whole.
		TypedArray<SequenceClip> clips;
		clips.push_back(to_other);
		clips.push_back(to_a);
		ERR_PRINT_OFF;
		track_a->set_clips(clips);
		track_b->set_clips(clips);
		ERR_PRINT_ON;
		REQUIRE(track_a->get_clip_count() == 1);
		CHECK(track_a->get_clip(0) == a_to_b);
		CHECK(track_b->get_clip_count() == 0);

		// Not cycles.
		CHECK(track_b->add_clip(to_other) == 0);
		Ref<SequenceSubSequenceTrack> loose;
		loose.instantiate();
		CHECK(loose->add_clip(to_a) == 0);
	}

	SUBCASE("Sequence.add_track and tracks") {
		Ref<SequenceSubSequenceTrack> to_a_track;
		to_a_track.instantiate();
		Ref<SequenceSubSequenceClip> to_a;
		to_a.instantiate();
		to_a->set_sequence(a);
		to_a_track->add_clip(to_a);
		Ref<SequenceEventTrack> events;
		events.instantiate();

		ERR_PRINT_OFF;
		a->add_track(to_a_track); // Direct.
		b->add_track(to_a_track); // Indirect.
		ERR_PRINT_ON;
		CHECK(a->get_track_count() == 1);
		CHECK(b->get_track_count() == 1);

		// A track list that would close a loop is refused as a whole.
		TypedArray<SequenceTrack> tracks;
		tracks.push_back(events);
		tracks.push_back(to_a_track);
		ERR_PRINT_OFF;
		b->set_tracks(tracks);
		ERR_PRINT_ON;
		REQUIRE(b->get_track_count() == 1);
		CHECK(b->get_track(0) == track_b);

		// Not a cycle.
		other->add_track(to_a_track);
		CHECK(other->get_track_count() == 1);
	}

	CHECK_FALSE(a->has_cycle());
	CHECK_FALSE(b->has_cycle());

	// Break whatever the code under test let through, so the resources are freed.
	track_a->set_clips(TypedArray<SequenceClip>());
	track_b->set_clips(TypedArray<SequenceClip>());
	a->set_tracks(TypedArray<SequenceTrack>());
	b->set_tracks(TypedArray<SequenceTrack>());
	other->set_tracks(TypedArray<SequenceTrack>());
}

TEST_CASE("[Sequencer] Event key arguments are stored as read-only copies") {
	Ref<SequenceEventTrack> events;
	events.instantiate();

	Array args;
	args.push_back(1);
	events->add_key(1.0, "a", args);
	args.push_back(2);
	CHECK(events->get_key_args(0).size() == 1);
	CHECK(events->get_key_args(0).is_read_only());
	CHECK_FALSE(args.is_read_only());

	// The storage form too.
	Array key_args;
	key_args.push_back("x");
	Dictionary key;
	key["time"] = 2.0;
	key["name"] = "b";
	key["args"] = key_args;
	Array keys;
	keys.push_back(key);
	events->set_keys(keys);
	key_args.push_back("y");
	REQUIRE(events->get_key_count() == 1);
	CHECK(events->get_key_args(0).size() == 1);
	CHECK(events->get_key_args(0).is_read_only());

	// A copy of the storage form can be edited and assigned back, as the editor does.
	Array copy = events->get_keys();
	Dictionary copied_key = copy[0];
	copied_key["time"] = 3.0;
	events->set_keys(copy);
	CHECK(events->get_key_time(0) == doctest::Approx(3.0));
	CHECK(events->get_key_args(0).size() == 1);

	// Nested arrays and dictionaries are read-only copies too.
	Array inner;
	inner.push_back(1);
	Dictionary dict;
	dict["list"] = inner;
	Array nested;
	nested.push_back(inner);
	nested.push_back(dict);
	events->add_key(4.0, "nested", nested);
	REQUIRE(events->get_key_count() == 2);
	const Array stored = events->get_key_args(1);
	REQUIRE(stored.size() == 2);
	const Array stored_inner = stored[0];
	const Dictionary stored_dict = stored[1];
	const Array stored_dict_list = stored_dict["list"];
	CHECK(stored_inner.is_read_only());
	CHECK(stored_dict.is_read_only());
	CHECK(stored_dict_list.is_read_only());
	CHECK_FALSE(inner.is_read_only());
	CHECK_FALSE(dict.is_read_only());
	inner.push_back(2);
	CHECK(stored_inner.size() == 1);
}

TEST_CASE("[SceneTree][Sequencer] quit_on_finish restores when a finished handler keeps the run going") {
	Window *root = SceneTree::get_singleton()->get_root();

	Camera2D *cam_prev = _make_camera_2d("cam_prev");
	Camera2D *cam_a = _make_camera_2d("cam_a");
	cam_prev->make_current();
	Node2D *target = memnew(Node2D);
	target->set_name("target");
	root->add_child(target);
	AnimationPlayer *ap = _make_source("ap", _make_x_library());
	root->add_child(ap);

	Ref<SequenceCameraCutTrack> cuts;
	cuts.instantiate();
	cuts->add_clip(_make_cut_clip(NodePath("cam_a"), 0.0, 2.0));
	Ref<Sequence> sequence = _make_sequence(2.0);
	sequence->add_track(cuts);
	sequence->add_track(_make_animation_track(NodePath("ap"), "a", 0.0, 1.0));
	SequencePlayer *player = _make_player(sequence);
	player->set_quit_on_finish(true);
	root->add_child(player);

	// The handler seeks without playing: the run does not end, so the state is restored.
	SequencerEventLog *log = memnew(SequencerEventLog);
	log->player = player;
	log->action = SequencerEventLog::ACTION_SEEK;
	log->action_time = 1.0;
	player->connect(SNAME("finished"), callable_mp(log, &SequencerEventLog::on_signal));

	player->play(0.0);
	player->advance(5.0);
	CHECK_FALSE(player->is_playing());
	CHECK(player->get_current_time() == doctest::Approx(1.0));
	CHECK(cam_prev->is_current());
	CHECK(ap->is_active());

	memdelete(player);
	memdelete(log);
	memdelete(ap);
	memdelete(target);
	memdelete(cam_a);
	memdelete(cam_prev);
}

TEST_CASE("[SceneTree][Sequencer] The previous camera comes back when the cut camera is gone") {
	Window *root = SceneTree::get_singleton()->get_root();

	// An enabled Camera2D earlier in the camera group than cam_prev: the one the engine falls back
	// to when the current camera leaves.
	Camera2D *cam_other = _make_camera_2d("cam_other");
	Camera2D *cam_prev = _make_camera_2d("cam_prev");
	cam_prev->make_current();

	Ref<SequenceCameraCutTrack> cuts;
	cuts.instantiate();
	cuts->add_clip(_make_cut_clip(NodePath("cam_a"), 0.0, 4.0));
	Ref<Sequence> sequence = _make_sequence(4.0);
	sequence->add_track(cuts);

	SUBCASE("Removed from the tree") {
		SequencePlayer *player = _make_player(sequence);
		root->add_child(player);
		Camera2D *cam_a = _make_camera_2d("cam_a"); // After the player.
		player->play(0.0);
		CHECK(cam_a->is_current());
		root->remove_child(cam_a);
		CHECK(cam_other->is_current()); // The engine's fallback.
		player->stop();
		CHECK(cam_prev->is_current());
		memdelete(player);
		memdelete(cam_a);
	}

	SUBCASE("Freed") {
		SequencePlayer *player = _make_player(sequence);
		root->add_child(player);
		Camera2D *cam_a = _make_camera_2d("cam_a");
		player->play(0.0);
		CHECK(cam_a->is_current());
		memdelete(cam_a);
		player->stop();
		CHECK(cam_prev->is_current());
		memdelete(player);
	}

	SUBCASE("Its scene leaves the tree") {
		// The cameras come after the player, so they leave the tree before it does.
		Node *scene = memnew(Node);
		scene->set_name("scene");
		root->add_child(scene);
		SequencePlayer *player = _make_player(sequence);
		scene->add_child(player);
		Camera2D *cam_a = memnew(Camera2D);
		cam_a->set_name("cam_a");
		scene->add_child(cam_a);
		player->play(0.0);
		CHECK(cam_a->is_current());
		root->remove_child(scene);
		CHECK(cam_prev->is_current());
		memdelete(scene);
	}

	SUBCASE("Not taken from another running player") {
		Camera2D *cam_b = _make_camera_2d("cam_b");
		Ref<SequenceCameraCutTrack> cuts_b;
		cuts_b.instantiate();
		cuts_b->add_clip(_make_cut_clip(NodePath("cam_b"), 0.0, 4.0));
		Ref<Sequence> sequence_b = _make_sequence(4.0);
		sequence_b->add_track(cuts_b);
		SequencePlayer *first = _make_player(sequence);
		root->add_child(first);
		SequencePlayer *second = _make_player(sequence_b);
		root->add_child(second);
		Camera2D *cam_a = _make_camera_2d("cam_a");

		first->play(0.0);
		second->play(0.0);
		CHECK(cam_b->is_current());
		root->remove_child(cam_a);
		first->stop();
		CHECK(cam_b->is_current()); // Still the second player's.
		second->stop();
		CHECK(cam_prev->is_current());

		memdelete(second);
		memdelete(first);
		memdelete(cam_a);
		memdelete(cam_b);
	}

	memdelete(cam_prev);
	memdelete(cam_other);
}

#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][Sequencer] The previous Camera3D comes back when the cut camera is gone") {
	Window *root = SceneTree::get_singleton()->get_root();

	// Another camera the engine may fall back to when the current one leaves.
	Camera3D *other = memnew(Camera3D);
	other->set_name("other");
	root->add_child(other);
	Camera3D *previous = memnew(Camera3D);
	previous->set_name("previous");
	root->add_child(previous);
	previous->make_current();

	Ref<SequenceCameraCutTrack> cuts;
	cuts.instantiate();
	cuts->add_clip(_make_cut_clip(NodePath("cam_a"), 0.0, 4.0));
	Ref<Sequence> sequence = _make_sequence(4.0);
	sequence->add_track(cuts);

	SUBCASE("Removed from the tree") {
		SequencePlayer *player = _make_player(sequence);
		root->add_child(player);
		Camera3D *cam_a = memnew(Camera3D);
		cam_a->set_name("cam_a");
		root->add_child(cam_a);
		player->play(0.0);
		CHECK(root->get_camera_3d() == cam_a);
		root->remove_child(cam_a);
		player->stop();
		CHECK(root->get_camera_3d() == previous);
		memdelete(player);
		memdelete(cam_a);
	}

	SUBCASE("Freed") {
		SequencePlayer *player = _make_player(sequence);
		root->add_child(player);
		Camera3D *cam_a = memnew(Camera3D);
		cam_a->set_name("cam_a");
		root->add_child(cam_a);
		player->play(0.0);
		CHECK(root->get_camera_3d() == cam_a);
		memdelete(cam_a);
		player->stop();
		CHECK(root->get_camera_3d() == previous);
		memdelete(player);
	}

	SUBCASE("Its scene leaves the tree") {
		Node *scene = memnew(Node);
		scene->set_name("scene");
		root->add_child(scene);
		SequencePlayer *player = _make_player(sequence);
		scene->add_child(player);
		Camera3D *cam_a = memnew(Camera3D);
		cam_a->set_name("cam_a");
		scene->add_child(cam_a);
		player->play(0.0);
		CHECK(root->get_camera_3d() == cam_a);
		root->remove_child(scene);
		CHECK(root->get_camera_3d() == previous);
		memdelete(scene);
	}

	memdelete(previous);
	memdelete(other);
}
#endif // _3D_DISABLED

} // namespace TestSequencer

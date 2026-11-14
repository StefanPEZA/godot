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
#include "../sequence_track.h"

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

} // namespace TestSequencer

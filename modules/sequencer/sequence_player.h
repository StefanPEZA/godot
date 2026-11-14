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

#include "scene/main/node.h"

// Plays a Sequence: owns the clock and the transport, and applies an evaluated time to the
// scene. `advance()` is the only place time moves.
//
// In the editor the player never processes by itself and never autoplays; the editor dock
// calls `advance()` and `seek()` instead. Events and `finished` are not emitted in the editor.
class SequencePlayer : public Node {
	GDCLASS(SequencePlayer, Node);

public:
	enum ProcessCallback {
		PROCESS_CALLBACK_IDLE,
		PROCESS_CALLBACK_PHYSICS,
		PROCESS_CALLBACK_MANUAL,
	};

private:
	Ref<Sequence> sequence;
	NodePath root_node = NodePath("..");
	bool autoplay = false;
	bool loop = false;
	double speed_scale = 1.0;
	ProcessCallback process_callback = PROCESS_CALLBACK_IDLE;
	bool quit_on_finish = false;

	double current_time = 0.0;
	bool playing = false;

	double _get_length() const;
	void _update_processing();
	void _restore_state(); // Empty until Task 6 (camera, audio, source mixers).

protected:
	static void _bind_methods();
	void _notification(int p_what);

	// Applies the scene state for a time step. `advance()` calls it with `p_seeked == false`,
	// `seek()` and an explicit `play(from)` with `p_seeked == true`.
	//
	// The step covers the half-open range `(p_prev_time, p_time]`. A `p_prev_time` below zero
	// (always -1.0) means "before the start of the sequence", so the range includes time 0.
	// It is used when playback begins at 0, and for the second half of a loop wrap, which
	// `advance()` delivers as two calls in order: `(prev, length]`, then `(-1, wrapped]`.
	// `p_fire_events` is already false in the editor; event keys are emitted only if it is true.
	void _evaluate(double p_prev_time, double p_time, bool p_seeked, bool p_fire_events);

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
	// Emits `started` if the player was not already playing.
	void play(double p_from = -1.0);
	void pause();
	void stop();
	void seek(double p_time, bool p_fire_events = false);
	void advance(double p_delta);
	bool is_playing() const;
};

VARIANT_ENUM_CAST(SequencePlayer::ProcessCallback);

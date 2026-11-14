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

#include "core/config/engine.h"
#include "core/math/math_funcs.h"
#include "core/object/class_db.h"
#include "scene/main/scene_tree.h"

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

void SequencePlayer::_evaluate(double p_prev_time, double p_time, bool p_seeked, bool p_fire_events) {
	// Task 5: animation, events and sub-sequences. Task 6: cuts and audio.
}

void SequencePlayer::_notification(int p_what) {
	switch (p_what) {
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
	const double prev_time = current_time;
	const bool fire_events = !Engine::get_singleton()->is_editor_hint();
	const bool was_playing = playing;

	bool explicit_from = false;
	if (p_from >= 0.0) {
		explicit_from = true;
		current_time = MIN(p_from, length);
	} else {
		if (playing) {
			return; // Already resumed.
		}
		if (current_time >= length) {
			current_time = 0.0;
		}
	}

	playing = true;
	_update_processing();
	if (!was_playing) {
		emit_signal(SNAME("started"));
	}

	if (current_time == 0.0) {
		// Playback begins at the very start, so a key at exactly 0 must fire.
		_evaluate(-1.0, 0.0, false, fire_events);
	} else if (explicit_from) {
		_evaluate(prev_time, current_time, true, false);
	}
}

void SequencePlayer::pause() {
	playing = false;
	_update_processing();
}

void SequencePlayer::stop() {
	playing = false;
	_update_processing();
	current_time = 0.0;
	_restore_state();
}

void SequencePlayer::seek(double p_time, bool p_fire_events) {
	const double prev_time = current_time;
	current_time = CLAMP(p_time, 0.0, _get_length());
	_evaluate(prev_time, current_time, true, p_fire_events && !Engine::get_singleton()->is_editor_hint());
}

void SequencePlayer::advance(double p_delta) {
	if (!playing || sequence.is_null()) {
		return;
	}

	const bool editor = Engine::get_singleton()->is_editor_hint();
	const double length = sequence->get_length();
	const double prev_time = current_time;
	const double time = prev_time + MAX(0.0, p_delta) * speed_scale;

	if (time < length) {
		current_time = time;
		_evaluate(prev_time, time, false, !editor);
		return;
	}

	// The final frame is always evaluated at exactly `length`.
	current_time = length;
	_evaluate(prev_time, length, false, !editor);
	if (!playing) {
		return; // Stopped or paused from a handler while evaluating.
	}

	if (loop && length > 0.0) {
		// Keep the overshoot: 2.5 on a 2 s sequence wraps to 0.5. Overshoots of several lengths
		// skip the intermediate laps.
		const double wrapped = Math::fposmod(time, length);
		current_time = wrapped;
		_evaluate(-1.0, wrapped, false, !editor);
		return;
	}

	playing = false;
	_update_processing();
	if (!editor) {
		emit_signal(SNAME("finished"));
		if (quit_on_finish && is_inside_tree()) {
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

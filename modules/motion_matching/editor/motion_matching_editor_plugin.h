/**************************************************************************/
/*  motion_matching_editor_plugin.h                                       */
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

#include "../motion_matching_database.h"

#include "editor/inspector/editor_inspector.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/gui/box_container.h"

class AnimationTree;
class Label;

// The top of a MotionMatchingDatabase's inspector: a Bake button and the state of the bake.
//
// Bake bakes against the AnimationTree open in the AnimationTree editor. After a successful
// bake a database saved as its own file is saved; a built-in one marks its scene unsaved.
// The status shows "Not baked" or the statistics of the bake, plus a warning when the bake
// does not match the open AnimationTree. It is refreshed on the database's `changed` signal.
class MotionMatchingDatabaseEditor : public VBoxContainer {
	GDCLASS(MotionMatchingDatabaseEditor, VBoxContainer);

	Ref<MotionMatchingDatabase> database;
	Label *status_label = nullptr;
	Label *warning_label = nullptr;

	static AnimationTree *_get_open_tree();

	void _update_status();
	void _bake_pressed();

protected:
	void _notification(int p_what);

public:
	MotionMatchingDatabaseEditor(const Ref<MotionMatchingDatabase> &p_database);
};

class EditorInspectorPluginMotionMatchingDatabase : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginMotionMatchingDatabase, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual void parse_begin(Object *p_object) override;
};

class MotionMatchingEditorPlugin : public EditorPlugin {
	GDCLASS(MotionMatchingEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "MotionMatching"; }

	MotionMatchingEditorPlugin();
};

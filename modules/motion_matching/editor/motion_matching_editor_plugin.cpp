/**************************************************************************/
/*  motion_matching_editor_plugin.cpp                                     */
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

#include "motion_matching_editor_plugin.h"

#include "core/object/callable_mp.h"
#include "editor/animation/animation_tree_editor_plugin.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/themes/editor_scale.h"
#include "scene/animation/animation_tree.h"
#include "scene/gui/label.h"

AnimationTree *MotionMatchingDatabaseEditor::_get_open_tree() {
	AnimationTreeEditor *tree_editor = AnimationTreeEditor::get_singleton();
	if (tree_editor == nullptr) {
		return nullptr;
	}
	AnimationTree *tree = tree_editor->get_animation_tree();
	if (tree == nullptr || !tree->is_inside_tree()) {
		return nullptr;
	}
	return tree;
}

void MotionMatchingDatabaseEditor::_update_status() {
	if (!database->is_baked()) {
		status_label->set_text(TTR("Not baked"));
		warning_label->hide();
		return;
	}

	const int frames = database->get_frame_count();
	const int columns = database->get_baked_column_count();
	const double table_kib = (double)frames * columns * sizeof(float) / 1024.0;
	status_label->set_text(vformat(TTR("Clips: %d\nFrames: %d\nFeatures per frame: %d\nTable size: %s KiB"),
			database->get_clip_count(), frames, columns, String::num(table_kib, 1)));

	AnimationTree *tree = _get_open_tree();
	warning_label->set_visible(tree != nullptr && !database->matches(tree));
}

void MotionMatchingDatabaseEditor::_bake_pressed() {
	AnimationTree *tree = _get_open_tree();
	if (tree == nullptr) {
		EditorNode::get_singleton()->show_warning(
				TTR("No AnimationTree is open in the AnimationTree editor.\nSelect the AnimationTree that uses this database, so that its editor opens, then press Bake again."),
				TTR("Cannot Bake"));
		return;
	}

	if (database->bake(tree) != OK) {
		// The previous baked data is kept.
		const PackedStringArray errors = database->get_bake_errors();
		EditorNode::get_singleton()->show_warning(
				errors.is_empty() ? TTR("The bake failed.") : String("\n").join(errors),
				TTR("Bake Failed"));
		return;
	}

	if (database->get_path().is_resource_file()) {
		EditorNode::get_singleton()->save_resource(database);
	} else {
		// Built in: saved with its scene (or the resource file holding it).
		database->set_edited(true);
		EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
		undo_redo->set_history_as_unsaved(undo_redo->get_history_id_for_object(database.ptr()));
	}
}

void MotionMatchingDatabaseEditor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			database->connect_changed(callable_mp(this, &MotionMatchingDatabaseEditor::_update_status));
			_update_status();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			database->disconnect_changed(callable_mp(this, &MotionMatchingDatabaseEditor::_update_status));
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			// The AnimationTree open in its editor may have changed while hidden.
			if (is_visible_in_tree()) {
				_update_status();
			}
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			warning_label->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("warning_color"), EditorStringName(Editor)));
		} break;
	}
}

MotionMatchingDatabaseEditor::MotionMatchingDatabaseEditor(const Ref<MotionMatchingDatabase> &p_database) {
	database = p_database;

	EditorInspectorActionButton *bake_button = memnew(EditorInspectorActionButton(TTRC("Bake"), SNAME("Bake")));
	bake_button->set_tooltip_text(TTRC("Bake the database against the AnimationTree open in the AnimationTree editor."));
	bake_button->connect(SceneStringName(pressed), callable_mp(this, &MotionMatchingDatabaseEditor::_bake_pressed));
	add_child(bake_button);

	status_label = memnew(Label);
	status_label->set_focus_mode(FOCUS_ACCESSIBILITY);
	add_child(status_label);

	warning_label = memnew(Label);
	warning_label->set_text(TTRC("The bake does not match the AnimationTree open in the AnimationTree editor: the settings, the clips or the root motion track changed since. Press Bake."));
	warning_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	warning_label->set_custom_minimum_size(Size2(100, 0) * EDSCALE);
	warning_label->set_focus_mode(FOCUS_ACCESSIBILITY);
	warning_label->hide();
	add_child(warning_label);

	add_child(memnew(Control)); // Padding before the regular properties.
}

///////////////////////

bool EditorInspectorPluginMotionMatchingDatabase::can_handle(Object *p_object) {
	return Object::cast_to<MotionMatchingDatabase>(p_object) != nullptr;
}

void EditorInspectorPluginMotionMatchingDatabase::parse_begin(Object *p_object) {
	Ref<MotionMatchingDatabase> database(Object::cast_to<MotionMatchingDatabase>(p_object));
	add_custom_control(memnew(MotionMatchingDatabaseEditor(database)));
}

///////////////////////

MotionMatchingEditorPlugin::MotionMatchingEditorPlugin() {
	Ref<EditorInspectorPluginMotionMatchingDatabase> plugin;
	plugin.instantiate();
	add_inspector_plugin(plugin);
}

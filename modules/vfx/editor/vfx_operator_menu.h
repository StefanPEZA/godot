/**************************************************************************/
/*  vfx_operator_menu.h                                                   */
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

#include "core/object/object.h"
#include "core/string/string_name.h"
#include "core/templates/local_vector.h"

class PopupMenu;

// The "Add Operator" menu: a popup with a submenu per operator category
// (VFXOperator::get_operator_category(): Inputs, Math, Vector, Sampling, then any other
// category alphabetically), listing every operator class, and one item per operation for the
// classes with an `operation` setting. Choosing an item emits `operator_chosen`; what to do with
// it (where the operator goes, what it connects to) is the owner's.
//
// The popup is a node the owner adds to the tree, which then frees it; the menu only fills it.
class VFXOperatorMenu : public Object {
	GDCLASS(VFXOperatorMenu, Object);

	// An item of the menu: a class, and for operators with an `operation` setting, one of its
	// operations. An item's id is its index, sorted by category, then text.
	struct Item {
		StringName class_name;
		int operation = -1;
		String text;
		String category;
	};

	PopupMenu *popup = nullptr;
	LocalVector<Item> items;
	bool filled = false;

	void _id_pressed(int p_id);

protected:
	static void _bind_methods();

public:
	// Lists the operator classes under their categories; once (later calls do nothing).
	void fill();
	PopupMenu *get_popup() const { return popup; }

	// The class and operation of the item with the id; empty and -1 for an id that is not one.
	StringName get_item_class(int p_id) const;
	int get_item_operation(int p_id) const;

	VFXOperatorMenu();
};

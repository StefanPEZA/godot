/**************************************************************************/
/*  vfx_operator_menu.cpp                                                 */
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

#include "vfx_operator_menu.h"

#include "vfx_graph_operators.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/popup_menu.h"
#include "scene/scene_string_names.h"

namespace {

// The categories in the order of the menu; any other comes after them, alphabetically.
const char *const CATEGORY_ORDER[] = { "Inputs", "Math", "Vector", "Sampling" };

constexpr int CATEGORY_COUNT = sizeof(CATEGORY_ORDER) / sizeof(CATEGORY_ORDER[0]);

int get_category_rank(const String &p_category) {
	for (int i = 0; i < CATEGORY_COUNT; i++) {
		if (p_category == CATEGORY_ORDER[i]) {
			return i;
		}
	}
	return CATEGORY_COUNT;
}

// The title of the submenu; the known categories are translated.
String get_category_title(const String &p_category) {
	if (p_category == "Inputs") {
		return TTR("Inputs");
	}
	if (p_category == "Math") {
		return TTR("Math");
	}
	if (p_category == "Vector") {
		return TTR("Vector");
	}
	if (p_category == "Sampling") {
		return TTR("Sampling");
	}
	return p_category;
}

} // namespace

void VFXOperatorMenu::fill() {
	if (filled) {
		return;
	}
	filled = true;

	for (const String &class_name : VFXGraphOperators::get_operator_classes()) {
		const Ref<VFXOperator> op = VFXGraphOperators::instantiate_operator(class_name);
		// An operator with an `operation` setting gets an item per operation.
		List<PropertyInfo> properties;
		op->get_property_list(&properties);
		String operations;
		for (const PropertyInfo &property : properties) {
			if (property.name == "operation" && property.type == Variant::INT && property.hint == PROPERTY_HINT_ENUM) {
				operations = property.hint_string;
			}
		}
		Item item;
		item.class_name = class_name;
		item.category = op->get_operator_category();
		if (operations.is_empty()) {
			item.text = op->get_operator_name();
			items.push_back(item);
			continue;
		}
		const Vector<String> names = operations.split(",");
		for (int i = 0; i < names.size(); i++) {
			// "Name" or "Name:value".
			const int colon = names[i].find_char(':');
			item.operation = colon == -1 ? i : names[i].substr(colon + 1).to_int();
			const Ref<VFXOperator> variant = VFXGraphOperators::instantiate_operator(class_name, item.operation);
			item.text = variant->get_operator_name();
			items.push_back(item);
		}
	}

	struct ItemSort {
		bool operator()(const Item &p_a, const Item &p_b) const {
			if (p_a.category != p_b.category) {
				const int rank_a = get_category_rank(p_a.category);
				const int rank_b = get_category_rank(p_b.category);
				return rank_a != rank_b ? rank_a < rank_b : p_a.category < p_b.category;
			}
			return p_a.text.naturalnocasecmp_to(p_b.text) < 0;
		}
	};
	items.sort_custom<ItemSort>();

	// A submenu per category, in the order of the items.
	PopupMenu *submenu = nullptr;
	for (uint32_t i = 0; i < items.size(); i++) {
		if (!submenu || items[i].category != items[i - 1].category) {
			submenu = memnew(PopupMenu);
			submenu->connect(SceneStringName(id_pressed), callable_mp(this, &VFXOperatorMenu::_id_pressed));
			popup->add_submenu_node_item(get_category_title(items[i].category), submenu);
		}
		submenu->add_item(items[i].text, i);
	}
}

StringName VFXOperatorMenu::get_item_class(int p_id) const {
	ERR_FAIL_UNSIGNED_INDEX_V(uint32_t(p_id), items.size(), StringName());
	return items[p_id].class_name;
}

int VFXOperatorMenu::get_item_operation(int p_id) const {
	ERR_FAIL_UNSIGNED_INDEX_V(uint32_t(p_id), items.size(), -1);
	return items[p_id].operation;
}

void VFXOperatorMenu::_id_pressed(int p_id) {
	ERR_FAIL_UNSIGNED_INDEX(uint32_t(p_id), items.size());
	emit_signal(SNAME("operator_chosen"), items[p_id].class_name, items[p_id].operation);
}

void VFXOperatorMenu::_bind_methods() {
	ADD_SIGNAL(MethodInfo("operator_chosen", PropertyInfo(Variant::STRING_NAME, "class_name"), PropertyInfo(Variant::INT, "operation")));
}

VFXOperatorMenu::VFXOperatorMenu() {
	popup = memnew(PopupMenu);
	popup->set_name("AddOperatorMenu");
	popup->add_separator(TTR("Add Operator"));
}

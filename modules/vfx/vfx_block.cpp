/**************************************************************************/
/*  vfx_block.cpp                                                         */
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

#include "vfx_block.h"

#include "vfx_block_utils.h"

#include "core/object/class_db.h"

void VFXBlock::set_enabled(bool p_enabled) {
	if (enabled == p_enabled) {
		return;
	}
	enabled = p_enabled;
	emit_changed();
}

bool VFXBlock::is_enabled() const {
	return enabled;
}

void VFXBlock::bind_property(const StringName &p_property, const StringName &p_parameter) {
	ERR_FAIL_COND_MSG(p_property == StringName(), "The property name cannot be empty.");
	ERR_FAIL_COND_MSG(p_parameter == StringName(), "The parameter name cannot be empty.");
	if (bindings.has(p_property) && StringName(bindings[p_property]) == p_parameter) {
		return;
	}
	bindings[p_property] = p_parameter;
	// A block may show or hide properties by their bindings (see _validate_property()).
	notify_property_list_changed();
	emit_changed();
}

void VFXBlock::unbind_property(const StringName &p_property) {
	if (bindings.erase(p_property)) {
		notify_property_list_changed();
		emit_changed();
	}
}

StringName VFXBlock::get_binding(const StringName &p_property) const {
	const Variant *value = bindings.getptr(p_property);
	return value ? StringName(*value) : StringName();
}

Dictionary VFXBlock::get_bindings() const {
	return bindings.duplicate();
}

void VFXBlock::set_bindings(const Dictionary &p_bindings) {
	const Array old_properties = bindings.keys();
	bindings.clear();
	for (const KeyValue<Variant, Variant> &entry : p_bindings) {
		const Variant::Type key_type = entry.key.get_type();
		const Variant::Type value_type = entry.value.get_type();
		const bool valid = (key_type == Variant::STRING || key_type == Variant::STRING_NAME) &&
				(value_type == Variant::STRING || value_type == Variant::STRING_NAME);
		ERR_CONTINUE_MSG(!valid, "A binding must map a property name to a parameter name.");
		const StringName property = entry.key;
		const StringName parameter = entry.value;
		ERR_CONTINUE_MSG(property == StringName() || parameter == StringName(), "A binding cannot use an empty name.");
		bindings[property] = parameter;
	}
	// Only a change of which properties are bound can change what the Inspector shows.
	bool same_properties = old_properties.size() == bindings.size();
	for (int i = 0; same_properties && i < old_properties.size(); i++) {
		same_properties = bindings.has(old_properties[i]);
	}
	if (!same_properties) {
		notify_property_list_changed();
	}
	emit_changed();
}

bool VFXBlock::rename_bound_parameter(const StringName &p_from, const StringName &p_to) {
	bool renamed = false;
	// Over a copy of the keys: the dictionary is not written while it is iterated.
	const Array keys = bindings.keys();
	for (const Variant &key : keys) {
		if (StringName(bindings[key]) == p_from) {
			bindings[key] = p_to;
			renamed = true;
		}
	}
	if (renamed) {
		emit_changed();
	}
	return renamed;
}

void VFXBlock::link_property(const StringName &p_property, int p_operator, const StringName &p_output) {
	if (!VFXBlockUtils::set_link(links, p_property, p_operator, p_output)) {
		return;
	}
	// A block may show or hide properties by their links (see _validate_property()).
	notify_property_list_changed();
	emit_changed();
}

void VFXBlock::unlink_property(const StringName &p_property) {
	if (links.erase(p_property)) {
		notify_property_list_changed();
		emit_changed();
	}
}

bool VFXBlock::get_link(const StringName &p_property, int &r_operator, StringName &r_output) const {
	return VFXBlockUtils::get_link(links, p_property, r_operator, r_output);
}

bool VFXBlock::is_linked(const StringName &p_property) const {
	return links.has(p_property);
}

Dictionary VFXBlock::get_links() const {
	return links.duplicate(true);
}

void VFXBlock::set_links(const Dictionary &p_links) {
	// Only a change of which properties are linked can change what the Inspector shows.
	if (VFXBlockUtils::replace_links(links, p_links, "property")) {
		notify_property_list_changed();
	}
	emit_changed();
}

void VFXBlock::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &VFXBlock::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &VFXBlock::is_enabled);
	ClassDB::bind_method(D_METHOD("bind_property", "property", "parameter"), &VFXBlock::bind_property);
	ClassDB::bind_method(D_METHOD("unbind_property", "property"), &VFXBlock::unbind_property);
	ClassDB::bind_method(D_METHOD("get_binding", "property"), &VFXBlock::get_binding);
	ClassDB::bind_method(D_METHOD("set_bindings", "bindings"), &VFXBlock::set_bindings);
	ClassDB::bind_method(D_METHOD("get_bindings"), &VFXBlock::get_bindings);
	ClassDB::bind_method(D_METHOD("link_property", "property", "operator", "output"), &VFXBlock::link_property);
	ClassDB::bind_method(D_METHOD("unlink_property", "property"), &VFXBlock::unlink_property);
	ClassDB::bind_method(D_METHOD("is_linked", "property"), &VFXBlock::is_linked);
	ClassDB::bind_method(D_METHOD("set_links", "links"), &VFXBlock::set_links);
	ClassDB::bind_method(D_METHOD("get_links"), &VFXBlock::get_links);
	ClassDB::bind_method(D_METHOD("get_block_name"), &VFXBlock::get_block_name);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "bindings", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_bindings", "get_bindings");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "links", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_links", "get_links");

	BIND_ENUM_CONSTANT(STAGE_INIT);
	BIND_ENUM_CONSTANT(STAGE_UPDATE);
}

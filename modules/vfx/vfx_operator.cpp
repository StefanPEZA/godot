/**************************************************************************/
/*  vfx_operator.cpp                                                      */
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

#include "vfx_operator.h"

#include "vfx_block.h"
#include "vfx_block_utils.h"

#include "core/object/class_db.h"

namespace {

constexpr const char *INPUT_PREFIX = "inputs/";

} // namespace

uint32_t VFXOperator::get_supported_stages() const {
	return VFXBlock::STAGE_INIT | VFXBlock::STAGE_UPDATE;
}

String VFXOperator::get_operator_category() const {
	return "Other";
}

bool VFXOperator::rename_parameter(const StringName &p_from, const StringName &p_to) {
	return false;
}

bool VFXOperator::_rename_parameter_name(StringName &r_name, const StringName &p_from, const StringName &p_to) {
	if (r_name != p_from) {
		return false;
	}
	r_name = p_to;
	return true;
}

bool VFXOperator::can_convert(PortType p_from, PortType p_to) {
	if (p_from == p_to || p_from == PORT_FLOAT) {
		return true;
	}
	return (p_from == PORT_VECTOR4 && p_to == PORT_COLOR) || (p_from == PORT_COLOR && p_to == PORT_VECTOR4);
}

VFXOperator::Port VFXOperator::make_port(const StringName &p_name, PortType p_type, real_t p_default, bool p_required) {
	Port port;
	port.name = p_name;
	port.type = p_type;
	port.required = p_required;
	port.default_value = Vector4(p_default, p_default, p_default, p_default);
	return port;
}

bool VFXOperator::find_input_port(const StringName &p_name, Port &r_port) const {
	LocalVector<Port> ports;
	get_input_ports(ports);
	for (const Port &port : ports) {
		if (port.name == p_name) {
			r_port = port;
			return true;
		}
	}
	return false;
}

bool VFXOperator::find_output_port(const StringName &p_name, Port &r_port) const {
	LocalVector<Port> ports;
	get_output_ports(ports);
	for (const Port &port : ports) {
		if (port.name == p_name) {
			r_port = port;
			return true;
		}
	}
	return false;
}

String VFXOperator::get_port_type_name(PortType p_type) {
	switch (p_type) {
		case PORT_FLOAT:
			return "Float";
		case PORT_VECTOR2:
			return "Vector2";
		case PORT_VECTOR3:
			return "Vector3";
		case PORT_VECTOR4:
			return "Vector4";
		case PORT_COLOR:
			return "Color";
	}
	return String();
}

String VFXOperator::get_glsl_type(PortType p_type) {
	switch (p_type) {
		case PORT_FLOAT:
			return "float";
		case PORT_VECTOR2:
			return "vec2";
		case PORT_VECTOR3:
			return "vec3";
		case PORT_VECTOR4:
		case PORT_COLOR:
			return "vec4";
	}
	return String();
}

Variant VFXOperator::constant_to_variant(const Vector4 &p_value, PortType p_type) {
	switch (p_type) {
		case PORT_FLOAT:
			return double(p_value.x);
		case PORT_VECTOR2:
			return Vector2(p_value.x, p_value.y);
		case PORT_VECTOR3:
			return Vector3(p_value.x, p_value.y, p_value.z);
		case PORT_VECTOR4:
			return p_value;
		case PORT_COLOR:
			return Color(p_value.x, p_value.y, p_value.z, p_value.w);
	}
	return Variant();
}

void VFXOperator::set_input_constant(const StringName &p_port, const Vector4 &p_value) {
	ERR_FAIL_COND_MSG(p_port == StringName(), "The port name cannot be empty.");
	if (get_input_constant(p_port) == p_value) {
		return;
	}
	constants[p_port] = p_value;
	emit_signal(SNAME("constant_changed"), p_port);
}

Vector4 VFXOperator::get_input_constant(const StringName &p_port) const {
	const Variant *stored = constants.getptr(p_port);
	if (stored && stored->get_type() == Variant::VECTOR4) {
		return *stored;
	}
	Port port;
	if (find_input_port(p_port, port)) {
		return port.default_value;
	}
	return Vector4();
}

void VFXOperator::set_constants(const Dictionary &p_constants) {
	// What each port that may change was before, to report the ones that did.
	LocalVector<StringName> ports;
	LocalVector<Vector4> before;
	const auto remember = [&](const Variant &p_key) {
		if (!VFXBlockUtils::is_name(p_key)) {
			return;
		}
		const StringName port = p_key;
		if (ports.find(port) == -1) {
			ports.push_back(port);
			before.push_back(get_input_constant(port));
		}
	};
	for (const KeyValue<Variant, Variant> &entry : constants) {
		remember(entry.key);
	}
	for (const KeyValue<Variant, Variant> &entry : p_constants) {
		remember(entry.key);
	}

	constants.clear();
	for (const KeyValue<Variant, Variant> &entry : p_constants) {
		const bool valid = VFXBlockUtils::is_name(entry.key) && entry.value.get_type() == Variant::VECTOR4;
		ERR_CONTINUE_MSG(!valid, "A constant must map a port name to a Vector4.");
		const StringName port = entry.key;
		ERR_CONTINUE_MSG(port == StringName(), "A constant cannot use an empty port name.");
		constants[port] = entry.value;
	}

	for (uint32_t i = 0; i < ports.size(); i++) {
		if (get_input_constant(ports[i]) != before[i]) {
			emit_signal(SNAME("constant_changed"), ports[i]);
		}
	}
}

Dictionary VFXOperator::get_constants() const {
	return constants.duplicate();
}

void VFXOperator::set_input_link(const StringName &p_port, int p_operator, const StringName &p_output) {
	if (!VFXBlockUtils::set_link(links, p_port, p_operator, p_output)) {
		return;
	}
	// A linked input hides its constant (see _get_property_list()).
	notify_property_list_changed();
	emit_changed();
}

void VFXOperator::clear_input_link(const StringName &p_port) {
	if (links.erase(p_port)) {
		notify_property_list_changed();
		emit_changed();
	}
}

bool VFXOperator::get_input_link(const StringName &p_port, int &r_operator, StringName &r_output) const {
	return VFXBlockUtils::get_link(links, p_port, r_operator, r_output);
}

void VFXOperator::set_links(const Dictionary &p_links) {
	// Only a change of which inputs are linked can change what the Inspector shows.
	if (VFXBlockUtils::replace_links(links, p_links, "port")) {
		notify_property_list_changed();
	}
	emit_changed();
}

Dictionary VFXOperator::get_links() const {
	return links.duplicate(true);
}

bool VFXOperator::_parse_input_property(const StringName &p_name, StringName &r_port) {
	const String name = p_name;
	if (!name.begins_with(INPUT_PREFIX)) {
		return false;
	}
	r_port = name.substr(strlen(INPUT_PREFIX));
	return true;
}

bool VFXOperator::_set(const StringName &p_name, const Variant &p_value) {
	StringName port_name;
	Port port;
	if (!_parse_input_property(p_name, port_name) || !find_input_port(port_name, port)) {
		return false;
	}
	// The edit keeps the components the port does not show.
	Vector4 value = get_input_constant(port_name);
	switch (port.type) {
		case PORT_FLOAT: {
			if (!Variant::can_convert_strict(p_value.get_type(), Variant::FLOAT)) {
				return false;
			}
			value.x = p_value;
		} break;
		case PORT_VECTOR2: {
			if (!Variant::can_convert_strict(p_value.get_type(), Variant::VECTOR2)) {
				return false;
			}
			const Vector2 vector = p_value;
			value.x = vector.x;
			value.y = vector.y;
		} break;
		case PORT_VECTOR3: {
			if (!Variant::can_convert_strict(p_value.get_type(), Variant::VECTOR3)) {
				return false;
			}
			const Vector3 vector = p_value;
			value.x = vector.x;
			value.y = vector.y;
			value.z = vector.z;
		} break;
		case PORT_VECTOR4: {
			if (!Variant::can_convert_strict(p_value.get_type(), Variant::VECTOR4)) {
				return false;
			}
			value = p_value;
		} break;
		case PORT_COLOR: {
			if (!Variant::can_convert_strict(p_value.get_type(), Variant::COLOR)) {
				return false;
			}
			const Color color = p_value;
			value = Vector4(color.r, color.g, color.b, color.a);
		} break;
	}
	set_input_constant(port_name, value);
	return true;
}

bool VFXOperator::_get(const StringName &p_name, Variant &r_ret) const {
	StringName port_name;
	Port port;
	if (!_parse_input_property(p_name, port_name) || !find_input_port(port_name, port)) {
		return false;
	}
	r_ret = constant_to_variant(get_input_constant(port_name), port.type);
	return true;
}

bool VFXOperator::_find_revertible_port(const StringName &p_name, Port &r_port) const {
	StringName port_name;
	// What _get_property_list() shows: a port that is not required and not linked.
	return _parse_input_property(p_name, port_name) && find_input_port(port_name, r_port) && !r_port.required && !links.has(port_name);
}

bool VFXOperator::_property_can_revert(const StringName &p_name) const {
	Port port;
	return _find_revertible_port(p_name, port);
}

bool VFXOperator::_property_get_revert(const StringName &p_name, Variant &r_property) const {
	Port port;
	if (!_find_revertible_port(p_name, port)) {
		return false;
	}
	r_property = constant_to_variant(port.default_value, port.type);
	return true;
}

void VFXOperator::_get_property_list(List<PropertyInfo> *p_list) const {
	LocalVector<Port> ports;
	get_input_ports(ports);
	for (const Port &port : ports) {
		// A required port has no constant, a linked one takes its value from the link.
		if (port.required || links.has(port.name)) {
			continue;
		}
		Variant::Type type = Variant::FLOAT;
		switch (port.type) {
			case PORT_FLOAT:
				break;
			case PORT_VECTOR2:
				type = Variant::VECTOR2;
				break;
			case PORT_VECTOR3:
				type = Variant::VECTOR3;
				break;
			case PORT_VECTOR4:
				type = Variant::VECTOR4;
				break;
			case PORT_COLOR:
				type = Variant::COLOR;
				break;
		}
		p_list->push_back(PropertyInfo(type, String(INPUT_PREFIX) + String(port.name), PROPERTY_HINT_NONE, "", PROPERTY_USAGE_EDITOR));
	}
}

void VFXOperator::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_operator_name"), &VFXOperator::get_operator_name);
	ClassDB::bind_method(D_METHOD("get_operator_category"), &VFXOperator::get_operator_category);
	ClassDB::bind_method(D_METHOD("get_supported_stages"), &VFXOperator::get_supported_stages);
	ClassDB::bind_method(D_METHOD("rename_parameter", "from", "to"), &VFXOperator::rename_parameter);
	ClassDB::bind_static_method("VFXOperator", D_METHOD("get_port_type_name", "type"), &VFXOperator::get_port_type_name);
	ClassDB::bind_static_method("VFXOperator", D_METHOD("get_glsl_type", "type"), &VFXOperator::get_glsl_type);
	ClassDB::bind_static_method("VFXOperator", D_METHOD("constant_to_variant", "value", "type"), &VFXOperator::constant_to_variant);

	ClassDB::bind_method(D_METHOD("set_input_constant", "port", "value"), &VFXOperator::set_input_constant);
	ClassDB::bind_method(D_METHOD("get_input_constant", "port"), &VFXOperator::get_input_constant);
	ClassDB::bind_method(D_METHOD("set_constants", "constants"), &VFXOperator::set_constants);
	ClassDB::bind_method(D_METHOD("get_constants"), &VFXOperator::get_constants);
	ClassDB::bind_method(D_METHOD("set_input_link", "port", "operator", "output"), &VFXOperator::set_input_link);
	ClassDB::bind_method(D_METHOD("clear_input_link", "port"), &VFXOperator::clear_input_link);
	ClassDB::bind_method(D_METHOD("set_links", "links"), &VFXOperator::set_links);
	ClassDB::bind_method(D_METHOD("get_links"), &VFXOperator::get_links);

	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "constants", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_constants", "get_constants");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "links", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_links", "get_links");

	ADD_SIGNAL(MethodInfo("constant_changed", PropertyInfo(Variant::STRING_NAME, "port")));

	BIND_ENUM_CONSTANT(PORT_FLOAT);
	BIND_ENUM_CONSTANT(PORT_VECTOR2);
	BIND_ENUM_CONSTANT(PORT_VECTOR3);
	BIND_ENUM_CONSTANT(PORT_VECTOR4);
	BIND_ENUM_CONSTANT(PORT_COLOR);
}

// VFXOperatorTyped

VFXOperator::PortType VFXOperatorTyped::get_min_type() const {
	return PORT_FLOAT;
}

void VFXOperatorTyped::set_type(PortType p_type) {
	ERR_FAIL_COND(p_type < get_min_type() || p_type > PORT_COLOR);
	if (type == p_type) {
		return;
	}
	type = p_type;
	// The ports, and the constants shown for them, change their type with it.
	notify_property_list_changed();
	emit_changed();
}

VFXOperator::PortType VFXOperatorTyped::get_type() const {
	return type;
}

void VFXOperatorTyped::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "type" && get_min_type() != PORT_FLOAT) {
		// The values of the types it accepts, which are those of PortType.
		String hint;
		for (int i = get_min_type(); i <= PORT_COLOR; i++) {
			hint += String(i > get_min_type() ? "," : "") + get_port_type_name(PortType(i)) + ":" + itos(i);
		}
		p_property.hint_string = hint;
	}
}

void VFXOperatorTyped::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_type", "type"), &VFXOperatorTyped::set_type);
	ClassDB::bind_method(D_METHOD("get_type"), &VFXOperatorTyped::get_type);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "type", PROPERTY_HINT_ENUM, "Float,Vector2,Vector3,Vector4,Color"), "set_type", "get_type");
}

/**************************************************************************/
/*  vfx_operator.h                                                        */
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

#include "core/io/resource.h"
#include "core/math/vector4.h"
#include "core/templates/local_vector.h"
#include "core/variant/dictionary.h"

class VFXCodeBuilder;

// A node of an emitter's operator graph: it computes values from its inputs (constants, links to
// other operators) for blocks to read. Subclasses describe their ports from their current
// settings and emit their GLSL in generate(). A port is addressed by name everywhere.
//
// An edit of a constant emits only `constant_changed`, never `changed`: nothing recompiles, the
// value is a shader uniform. Any other edit (a link, a setting) emits `changed`.
class VFXOperator : public Resource {
	GDCLASS(VFXOperator, Resource);

public:
	enum PortType {
		PORT_FLOAT,
		PORT_VECTOR2,
		PORT_VECTOR3,
		PORT_VECTOR4,
		PORT_COLOR,
	};

	struct Port {
		StringName name;
		PortType type = PORT_FLOAT;
		// No constant: the input must be linked.
		bool required = false;
		// False only for the Constant operator's value: a constant, no port.
		bool linkable = true;
		Vector4 default_value;
	};

private:
	// Port name -> Vector4. All four components are kept whatever the port's type is, so a change
	// of type and back loses nothing. A Dictionary keeps insertion order.
	Dictionary constants;
	// Port name -> [operator id (int), output port name (StringName)], in insertion order.
	Dictionary links;

	static bool _parse_input_property(const StringName &p_name, StringName &r_port);
	// Whether `p_name` is the Inspector property of an input that shows a constant (so it has a
	// default to revert to).
	bool _find_revertible_port(const StringName &p_name, Port &r_port) const;

protected:
	static void _bind_methods();
	// For rename_parameter(): sets `r_name` to `p_to` if it is `p_from`. Returns whether it did.
	static bool _rename_parameter_name(StringName &r_name, const StringName &p_from, const StringName &p_to);
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
	bool _property_can_revert(const StringName &p_name) const;
	bool _property_get_revert(const StringName &p_name, Variant &r_property) const;
	void _get_property_list(List<PropertyInfo> *p_list) const;

public:
	virtual String get_operator_name() const = 0;
	// The submenu the editor lists the operator under: "Inputs", "Math", "Vector" or "Sampling"; a
	// class that does not say is under "Other".
	virtual String get_operator_category() const;
	virtual void get_input_ports(LocalVector<Port> &r_ports) const = 0;
	virtual void get_output_ports(LocalVector<Port> &r_ports) const = 0;
	// A bitmask of VFXBlock::Stage values: both by default.
	virtual uint32_t get_supported_stages() const;
	// `p_inputs` holds one GLSL expression per input port, already of the port's type. Appends one
	// expression per output port to `r_outputs`.
	virtual void generate(VFXCodeBuilder &p_builder, const LocalVector<String> &p_inputs, LocalVector<String> &r_outputs) const = 0;
	// Renames a parameter the operator reads. Returns whether it changed (and so emitted
	// `changed`). The base class reads none.
	virtual bool rename_parameter(const StringName &p_from, const StringName &p_to);

	bool find_input_port(const StringName &p_name, Port &r_port) const;
	bool find_output_port(const StringName &p_name, Port &r_port) const;

	// Whether a link from an output of `p_from` may feed an input of `p_to`, and so whether
	// VFXCodeBuilder converts it: the same type, a Float to any type, a Vector4 to a Color and back.
	static bool can_convert(PortType p_from, PortType p_to);
	// A port whose default value has `p_default` in all four components.
	static Port make_port(const StringName &p_name, PortType p_type, real_t p_default = 0.0, bool p_required = false);

	static String get_port_type_name(PortType p_type);
	static String get_glsl_type(PortType p_type);
	// A double, Vector2, Vector3 or Vector4 holding the first components, or the colour
	// (x, y, z, w).
	static Variant constant_to_variant(const Vector4 &p_value, PortType p_type);

	// Emits `constant_changed` (not `changed`) if the value differs from the current one.
	void set_input_constant(const StringName &p_port, const Vector4 &p_value);
	// The stored value, else the port's default, else zero.
	Vector4 get_input_constant(const StringName &p_port) const;
	// Entries that are not a port name and a Vector4 are skipped with an error. Emits
	// `constant_changed` for each port whose value changed.
	void set_constants(const Dictionary &p_constants);
	Dictionary get_constants() const;

	void set_input_link(const StringName &p_port, int p_operator, const StringName &p_output);
	void clear_input_link(const StringName &p_port);
	bool get_input_link(const StringName &p_port, int &r_operator, StringName &r_output) const;
	// Entries that are not a port name mapped to [id >= 1, non-empty output name] are skipped
	// with an error.
	void set_links(const Dictionary &p_links);
	Dictionary get_links() const;
};

// An operator whose inputs and outputs share one port type, a setting of the operator. A change of
// type changes the ports, so it is a structural edit (`changed`, and the Inspector refreshes); the
// constants keep their four components and so survive it.
class VFXOperatorTyped : public VFXOperator {
	GDCLASS(VFXOperatorTyped, VFXOperator);

protected:
	PortType type = PORT_FLOAT;

	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	// The first port type the operator accepts, the last being PORT_COLOR: a float by default.
	virtual PortType get_min_type() const;

	// A type out of the range is refused with an error.
	void set_type(PortType p_type);
	PortType get_type() const;
};

VARIANT_ENUM_CAST(VFXOperator::PortType);

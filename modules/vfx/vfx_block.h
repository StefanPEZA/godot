/**************************************************************************/
/*  vfx_block.h                                                           */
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
#include "core/variant/dictionary.h"

class VFXCodeBuilder;

// One step of an emitter's init or update code. Subclasses declare the stages they support
// and emit their code snippet in generate(). Any property can be bound to a system parameter
// by name instead of holding its constant; the bindings are saved in insertion order.
// Emits `changed` once per edit, so the owning emitter and system can forward it.
class VFXBlock : public Resource {
	GDCLASS(VFXBlock, Resource);

	bool enabled = true;
	// Property name -> parameter name (both StringName). A Dictionary keeps insertion order.
	Dictionary bindings;

protected:
	static void _bind_methods();

public:
	enum Stage {
		STAGE_INIT = 1,
		STAGE_UPDATE = 2,
	};

	void set_enabled(bool p_enabled);
	bool is_enabled() const;

	// Binds `p_property` to the system parameter `p_parameter`, replacing an earlier binding of
	// the same property (it keeps its position).
	void bind_property(const StringName &p_property, const StringName &p_parameter);
	void unbind_property(const StringName &p_property);
	// The parameter `p_property` is bound to, or an empty name if it is not bound.
	StringName get_binding(const StringName &p_property) const;
	// Property -> parameter, in binding order. A copy.
	Dictionary get_bindings() const;
	// Entries that are not a non-empty name pair are skipped with an error.
	void set_bindings(const Dictionary &p_bindings);

	// Points every binding of the parameter `p_from` at `p_to` instead. Returns whether any
	// binding changed (and so whether `changed` was emitted).
	bool rename_bound_parameter(const StringName &p_from, const StringName &p_to);

	virtual String get_block_name() const = 0;
	// A bitmask of Stage values.
	virtual uint32_t get_supported_stages() const = 0;
	virtual void generate(VFXCodeBuilder &p_builder, Stage p_stage) const = 0;
};

VARIANT_ENUM_CAST(VFXBlock::Stage);

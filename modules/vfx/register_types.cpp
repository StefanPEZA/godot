/**************************************************************************/
/*  register_types.cpp                                                    */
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

#include "register_types.h"

#include "vfx_block.h"
#include "vfx_blocks_init.h"
#include "vfx_blocks_update.h"
#include "vfx_emitter.h"
#include "vfx_instance_3d.h"
#include "vfx_operator.h"
#include "vfx_operators_input.h"
#include "vfx_operators_math.h"
#include "vfx_operators_sampling.h"
#include "vfx_output.h"
#include "vfx_system.h"

#ifdef TOOLS_ENABLED
#include "editor/vfx_binding_inspector.h"
#include "editor/vfx_editor_plugin.h"
#include "editor/vfx_graph.h"
#include "editor/vfx_graph_operators.h"
#include "editor/vfx_operator_menu.h"
#include "editor/vfx_parameter_panel.h"
#include "editor/vfx_preview.h"
#endif

#include "core/object/class_db.h"

void initialize_vfx_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_INTERNAL_CLASS(VFXGraph);
		GDREGISTER_INTERNAL_CLASS(VFXGraphOperators);
		GDREGISTER_INTERNAL_CLASS(VFXOperatorMenu);
		GDREGISTER_INTERNAL_CLASS(VFXParameterDefaults);
		GDREGISTER_INTERNAL_CLASS(VFXParameterPanel);
		GDREGISTER_INTERNAL_CLASS(VFXBindingProperty);
		GDREGISTER_INTERNAL_CLASS(VFXOperatorParameterProperty);
		GDREGISTER_INTERNAL_CLASS(VFXBlockInspectorPlugin);
		GDREGISTER_INTERNAL_CLASS(VFXPreview);
		GDREGISTER_INTERNAL_CLASS(VFXEditor);
		GDREGISTER_INTERNAL_CLASS(VFXEditorPlugin);
		EditorPlugins::add_by_type<VFXEditorPlugin>();
		return;
	}
#endif
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	GDREGISTER_ABSTRACT_CLASS(VFXBlock);
	GDREGISTER_ABSTRACT_CLASS(VFXOperator);
	GDREGISTER_ABSTRACT_CLASS(VFXOutput);
	GDREGISTER_CLASS(VFXBlockPositionShape);
	GDREGISTER_CLASS(VFXBlockVelocity);
	GDREGISTER_CLASS(VFXBlockLifetime);
	GDREGISTER_CLASS(VFXBlockSize);
	GDREGISTER_CLASS(VFXBlockColor);
	GDREGISTER_CLASS(VFXBlockRotation);
	GDREGISTER_CLASS(VFXBlockForce);
	GDREGISTER_CLASS(VFXBlockDrag);
	GDREGISTER_CLASS(VFXBlockTurbulence);
	GDREGISTER_CLASS(VFXBlockAttract);
	GDREGISTER_CLASS(VFXBlockColorOverLife);
	GDREGISTER_CLASS(VFXBlockSizeOverLife);
	GDREGISTER_CLASS(VFXBlockAngularVelocity);
	GDREGISTER_CLASS(VFXBlockOrientAlongVelocity);
	GDREGISTER_CLASS(VFXBlockCollide);
	GDREGISTER_CLASS(VFXBlockSetAttribute);
	GDREGISTER_CLASS(VFXBlockCustomCode);
	GDREGISTER_ABSTRACT_CLASS(VFXOperatorTyped);
	GDREGISTER_CLASS(VFXOperatorConstant);
	GDREGISTER_CLASS(VFXOperatorParameter);
	GDREGISTER_CLASS(VFXOperatorAttribute);
	GDREGISTER_CLASS(VFXOperatorCollision);
	GDREGISTER_CLASS(VFXOperatorTime);
	GDREGISTER_CLASS(VFXOperatorRandom);
	GDREGISTER_CLASS(VFXOperatorBinary);
	GDREGISTER_CLASS(VFXOperatorUnary);
	GDREGISTER_CLASS(VFXOperatorMix);
	GDREGISTER_CLASS(VFXOperatorClamp);
	GDREGISTER_CLASS(VFXOperatorSmoothstep);
	GDREGISTER_CLASS(VFXOperatorRemap);
	GDREGISTER_CLASS(VFXOperatorVector);
	GDREGISTER_CLASS(VFXOperatorCompose);
	GDREGISTER_CLASS(VFXOperatorSplit);
	GDREGISTER_CLASS(VFXOperatorSampleCurve);
	GDREGISTER_CLASS(VFXOperatorSampleGradient);
	GDREGISTER_CLASS(VFXOperatorNoise);
	GDREGISTER_CLASS(VFXOutputBillboard);
	GDREGISTER_CLASS(VFXOutputMesh);
	GDREGISTER_CLASS(VFXOutputRibbon);
	GDREGISTER_CLASS(VFXEmitter);
	GDREGISTER_CLASS(VFXSystem);
	GDREGISTER_CLASS(VFXInstance3D);
}

void uninitialize_vfx_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
}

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

#include "erethea_contact_shadows.h"
#include "erethea_ray_traced_reflections.h"
#include "erethea_ray_traced_shadows.h"
#include "erethea_reflections.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

void initialize_erethea_raytracing_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_CORE) {
		EretheaRayTracedShadows::register_project_settings();
		EretheaContactShadows::register_project_settings();
		EretheaReflections::register_project_settings();
		EretheaRayTracedReflections::register_project_settings();
	}
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		GDREGISTER_CLASS(EretheaRayTracedShadows);
		GDREGISTER_CLASS(EretheaContactShadows);
		GDREGISTER_CLASS(EretheaRayTracedReflections);
		// Only in the running project: in the editor the effect would end up
		// saved in the scenes.
		if (!Engine::get_singleton()->is_editor_hint()) {
			// Deferred, so the scene tree exists.
			callable_mp_static(&EretheaRayTracedShadows::add_to_running_scenes).call_deferred();
			callable_mp_static(&EretheaContactShadows::add_to_running_scenes).call_deferred();
			callable_mp_static(&EretheaReflections::add_to_running_scenes).call_deferred();
			callable_mp_static(&EretheaRayTracedReflections::add_to_running_scenes).call_deferred();
		}
	}
}

void uninitialize_erethea_raytracing_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		EretheaRayTracedShadows::finish();
		EretheaContactShadows::finish();
		EretheaReflections::finish();
		EretheaRayTracedReflections::finish();
	}
}

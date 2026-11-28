/**************************************************************************/
/*  erethea_ray_tracing_scene.h                                           */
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

#include "core/templates/rid.h"

class RenderSceneDataRD;

// The ray tracing acceleration structure of the scene around the camera,
// shared by the effects of this module: one instance per mesh (also with a
// skeleton or blend shapes, in the pose drawn) and per instance of a MultiMesh
// near the camera. Only on the rendering thread.
namespace EretheaRayTracingScene {

// Asks the renderer to gather the geometry within p_max_distance of the
// camera for this frame and the next. Call it in each frame the effect runs.
void request(float p_max_distance);
// The top level acceleration structure of the view being rendered, built the
// first time it is asked for in this view. RID() when there is nothing to
// trace against yet.
RID get_tlas(const RenderSceneDataRD *p_scene_data);
// Frees the structures, when the module ends.
void free_resources();

} // namespace EretheaRayTracingScene

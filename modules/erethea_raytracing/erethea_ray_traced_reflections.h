/**************************************************************************/
/*  erethea_ray_traced_reflections.h                                      */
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

#include "scene/resources/compositor.h"

// Ray traced reflections, for the Forward+ renderer on graphics cards with ray
// tracing (ray queries). They replace the tracing pass of Godot's screen space
// reflections, which must be on in the environment
// (rendering/erethea/reflections/mode turns them on): from the surface seen in
// each pixel, a ray goes in the mirror direction against the geometry around
// the camera, visible or not. Where it hits what the camera sees, the
// reflection takes its color from the screen; the hit itself is exact, so
// nothing hidden behind something else is reflected, and no reflection is
// stretched from the wrong surface. Elsewhere the environment's reflection
// stays (SDFGI, reflection probes or the sky). On cards without ray tracing,
// it does nothing and the screen space reflections trace as usual.
class EretheaRayTracedReflections : public CompositorEffect {
	GDCLASS(EretheaRayTracedReflections, CompositorEffect);

	float max_distance = 100.0;

	void _render(int p_effect_callback_type, const RenderData *p_render_data);
	static void _free_render_resources();

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	// The project setting that adds this effect to the running scenes.
	static constexpr const char *SETTING = "rendering/erethea/ray_tracing/reflections";
	enum Mode {
		MODE_DISABLED,
		// With the "Automatic" quality preset, on graphics cards for which it
		// picks "Cinematic" (discrete, with ray tracing).
		MODE_AUTOMATIC,
		// On every graphics card with ray tracing.
		MODE_ENABLED,
	};

	static void register_project_settings();
	// Whether the setting adds the effect, for a graphics card that supports it
	// or not, and with the quality preset that "Automatic" picked.
	static bool is_added_to_scenes(int p_setting, bool p_supported, bool p_automatic_cinematic_quality);
	// Adds the effect to the running scenes when the project setting asks for it.
	static void add_to_running_scenes();

	void set_max_distance(float p_distance);
	float get_max_distance() const;

	// Frees the shared rendering resources, when the module ends.
	static void finish();

	EretheaRayTracedReflections();
};

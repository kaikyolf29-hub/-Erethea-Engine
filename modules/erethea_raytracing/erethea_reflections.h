/**************************************************************************/
/*  erethea_reflections.h                                                 */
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

#include "core/object/object_id.h"

class Environment;
class Node;

// Reflections for the whole running project, on any graphics card that runs
// the Forward+ renderer, the RX 580 included: Godot's screen space reflections
// for what the camera sees, and SDFGI for what it doesn't (behind the camera,
// above the screen, hidden behind something), which also brings its global
// illumination. Both are Godot's own, turned on in the environments of the
// running scenes; the project setting decides when.
class EretheaReflections {
	static void _node_added(Node *p_node);
	static void _apply_to_node(ObjectID p_node);

public:
	// The project setting that turns the reflections on in the running scenes.
	static constexpr const char *MODE_SETTING = "rendering/erethea/reflections/mode";
	enum Mode {
		MODE_DISABLED,
		// With the "Automatic" quality preset, on graphics cards for which it
		// picks "Balanced" or "Cinematic" (discrete ones): screen space
		// reflections and SDFGI.
		MODE_AUTOMATIC,
		// Screen space reflections only, on every graphics card.
		MODE_SCREEN_SPACE,
		// Screen space reflections and SDFGI, on every graphics card.
		MODE_SCREEN_SPACE_AND_SDFGI,
	};

	// What the setting turns on.
	struct Choice {
		bool screen_space = false;
		bool sdfgi = false;
	};

	static void register_project_settings();
	// What a setting turns on, with the Forward+ renderer or not, and with the
	// quality preset that "Automatic" picked (-1 for none).
	static Choice get_choice(int p_setting, bool p_forward_plus, int p_automatic_quality_preset);
	// Turns on, in an environment, what the choice asks for and the
	// environment doesn't have yet. SDFGI isn't turned on when the scene has
	// its own global illumination (p_scene_has_gi: a LightmapGI or a
	// VoxelGI). Returns whether it changed anything.
	static bool apply(Environment *p_environment, const Choice &p_choice, bool p_scene_has_gi);
	// Does it in the running scenes and in the ones added later, when the
	// project setting asks for it.
	static void add_to_running_scenes();
	static void finish();
};

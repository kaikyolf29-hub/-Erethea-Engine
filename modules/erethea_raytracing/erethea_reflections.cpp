/**************************************************************************/
/*  erethea_reflections.cpp                                               */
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

#include "erethea_reflections.h"

#include "erethea_scene_effects.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/object.h"
#include "core/templates/local_vector.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/lightmap_gi.h"
#include "scene/3d/voxel_gi.h"
#include "scene/3d/world_environment.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/environment.h"
#include "servers/rendering/rendering_server.h"

namespace {

EretheaReflections::Choice running_choice;
bool running = false;
// The environments in which SDFGI was turned on here, to turn it off again if
// the scene gets its own global illumination later.
LocalVector<ObjectID> sdfgi_environments;

bool is_gi_node(const Node *p_node) {
	return Object::cast_to<LightmapGI>(p_node) != nullptr || Object::cast_to<VoxelGI>(p_node) != nullptr;
}

bool tree_has_gi(const Node *p_node) {
	if (is_gi_node(p_node)) {
		return true;
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		if (tree_has_gi(p_node->get_child(i))) {
			return true;
		}
	}
	return false;
}

} // namespace

void EretheaReflections::register_project_settings() {
	GLOBAL_DEF(PropertyInfo(Variant::INT, MODE_SETTING, PROPERTY_HINT_ENUM, "Disabled,Automatic,Screen Space,Screen Space and SDFGI"), MODE_AUTOMATIC);
}

EretheaReflections::Choice EretheaReflections::get_choice(int p_setting, bool p_forward_plus, int p_automatic_quality_preset) {
	Choice choice;
	// Godot's screen space reflections and SDFGI only exist in Forward+.
	if (!p_forward_plus) {
		return choice;
	}
	switch (p_setting) {
		case MODE_AUTOMATIC:
			// Not on integrated graphics ("Low"), where SDFGI would cost too much.
			if (p_automatic_quality_preset == EretheaSceneEffects::QUALITY_BALANCED || p_automatic_quality_preset == EretheaSceneEffects::QUALITY_CINEMATIC) {
				choice.screen_space = true;
				choice.sdfgi = true;
			}
			break;
		case MODE_SCREEN_SPACE:
			choice.screen_space = true;
			break;
		case MODE_SCREEN_SPACE_AND_SDFGI:
			choice.screen_space = true;
			choice.sdfgi = true;
			break;
		default:
			break;
	}
	return choice;
}

bool EretheaReflections::apply(Environment *p_environment, const Choice &p_choice, bool p_scene_has_gi) {
	ERR_FAIL_NULL_V(p_environment, false);
	bool changed = false;
	// An environment that already has them keeps its own values.
	if (p_choice.screen_space && !p_environment->is_ssr_enabled()) {
		p_environment->set_ssr_enabled(true);
		changed = true;
	}
	if (p_choice.sdfgi && !p_scene_has_gi && !p_environment->is_sdfgi_enabled()) {
		p_environment->set_sdfgi_enabled(true);
		changed = true;
	}
	return changed;
}

void EretheaReflections::_apply_to_node(ObjectID p_node) {
	Node *node = ObjectDB::get_instance<Node>(p_node);
	if (node == nullptr || !node->is_inside_tree()) {
		return;
	}
	Ref<Environment> environment;
	if (WorldEnvironment *world = Object::cast_to<WorldEnvironment>(node)) {
		environment = world->get_environment();
	} else if (Camera3D *camera = Object::cast_to<Camera3D>(node)) {
		environment = camera->get_environment();
	}
	if (environment.is_null()) {
		return;
	}
	const bool had_sdfgi = environment->is_sdfgi_enabled();
	if (apply(environment.ptr(), running_choice, tree_has_gi(node->get_tree()->get_root()))) {
		print_verbose(vformat("Erethea: reflections turned on in the environment of %s (%s).", node->get_path(), MODE_SETTING));
	}
	if (!had_sdfgi && environment->is_sdfgi_enabled()) {
		sdfgi_environments.push_back(environment->get_instance_id());
	}
}

void EretheaReflections::_node_added(Node *p_node) {
	if (Object::cast_to<WorldEnvironment>(p_node) != nullptr || Object::cast_to<Camera3D>(p_node) != nullptr) {
		// Deferred: a script often sets the environment right after adding
		// the node.
		callable_mp_static(&EretheaReflections::_apply_to_node).call_deferred(p_node->get_instance_id());
	} else if (is_gi_node(p_node)) {
		// The scene's own global illumination replaces SDFGI.
		for (const ObjectID &id : sdfgi_environments) {
			Environment *environment = ObjectDB::get_instance<Environment>(id);
			if (environment != nullptr) {
				environment->set_sdfgi_enabled(false);
			}
		}
		sdfgi_environments.clear();
	}
}

void EretheaReflections::add_to_running_scenes() {
	const int setting = GLOBAL_GET(MODE_SETTING);
	if (setting == MODE_DISABLED || running) {
		return;
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	const bool forward_plus = rs != nullptr && rs->get_current_rendering_method() == "forward_plus";
	running_choice = get_choice(setting, forward_plus, EretheaSceneEffects::get_automatic_quality_preset());
	if (!running_choice.screen_space && !running_choice.sdfgi) {
		return;
	}
	SceneTree *tree = SceneTree::get_singleton();
	if (tree == nullptr || tree->get_root() == nullptr) {
		return;
	}
	running = true;
	print_verbose(vformat("Erethea: reflections in the scenes (%s): screen space %s, SDFGI %s.", MODE_SETTING, running_choice.screen_space ? "on" : "off", running_choice.sdfgi ? "on" : "off"));
	tree->connect("node_added", callable_mp_static(&EretheaReflections::_node_added));
	// The nodes already in the tree.
	LocalVector<Node *> pending;
	pending.push_back(tree->get_root());
	while (!pending.is_empty()) {
		Node *node = pending[pending.size() - 1];
		pending.resize(pending.size() - 1);
		_node_added(node);
		for (int i = 0; i < node->get_child_count(); i++) {
			pending.push_back(node->get_child(i));
		}
	}
}

void EretheaReflections::finish() {
	sdfgi_environments.reset();
	running = false;
}

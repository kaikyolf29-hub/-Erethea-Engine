/**************************************************************************/
/*  erethea_mcp_scene_check.cpp                                           */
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

#include "erethea_mcp_scene_check.h"

#include "erethea_mcp_scene_tools.h"

#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "editor/editor_node.h"
#include "scene/3d/physics/collision_object_3d.h"
#include "scene/3d/physics/collision_shape_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/animation/animation_player.h"
#include "scene/resources/3d/box_shape_3d.h"
#include "scene/resources/3d/capsule_shape_3d.h"
#include "scene/resources/3d/concave_polygon_shape_3d.h"
#include "scene/resources/3d/convex_polygon_shape_3d.h"
#include "scene/resources/3d/cylinder_shape_3d.h"
#include "scene/resources/3d/height_map_shape_3d.h"
#include "scene/resources/3d/sphere_shape_3d.h"
#include "scene/resources/3d/world_boundary_shape_3d.h"
#include "scene/resources/packed_scene.h"

namespace EretheaMcpSceneCheck {

// Points measured along each side of the map, for holes in the ground.
static constexpr int GROUND_SAMPLES = 21;
static constexpr int MAX_LISTED_HOLES = 8;
static constexpr int MAX_LISTED_GROUNDS = 10;
static constexpr const char *CAPTURES_FOLDER = "res://.erethea/capturas/";

// Every node of the scene, inside its instanced scenes too, and the instances
// by the file they come from.
struct SceneNodes {
	Node *root = nullptr;
	LocalVector<Node *> nodes;
	HashMap<String, LocalVector<Node *>> instances;
};

static void _collect(Node *p_node, SceneNodes &r_scene) {
	r_scene.nodes.push_back(p_node);
	if (p_node != r_scene.root && !p_node->get_scene_file_path().is_empty()) {
		r_scene.instances[p_node->get_scene_file_path()].push_back(p_node);
	}
	for (int i = 0; i < p_node->get_child_count(false); i++) {
		_collect(p_node->get_child(i, false), r_scene);
	}
}

static String _path_of(const Node *p_root, const Node *p_node) {
	if (p_node == p_root) {
		return ".";
	}
	PackedStringArray names;
	for (const Node *node = p_node; node && node != p_root; node = node->get_parent()) {
		names.push_back(node->get_name());
	}
	names.reverse();
	return String("/").join(names);
}

// Where a node is in the scene. Not get_global_transform(): a scene checked
// without opening it isn't in the tree.
static Transform3D _transform_in_scene(const Node *p_root, const Node *p_node) {
	Transform3D transform;
	for (const Node *node = p_node; node; node = node == p_root ? nullptr : node->get_parent()) {
		if (const Node3D *spatial = Object::cast_to<Node3D>(node)) {
			transform = spatial->get_transform() * transform;
		}
	}
	return transform;
}

template <typename T>
static T *_first_of(Node *p_from) {
	if (!p_from) {
		return nullptr;
	}
	LocalVector<Node *> queue;
	queue.push_back(p_from);
	for (uint32_t i = 0; i < queue.size(); i++) {
		if (T *found = Object::cast_to<T>(queue[i])) {
			return found;
		}
		for (int j = 0; j < queue[i]->get_child_count(false); j++) {
			queue.push_back(queue[i]->get_child(j, false));
		}
	}
	return nullptr;
}

static Dictionary _dictionary(const Variant &p_value) {
	return p_value.get_type() == Variant::DICTIONARY ? Dictionary(p_value) : Dictionary();
}

static Array _array(const Variant &p_value) {
	return p_value.get_type() == Variant::ARRAY ? Array(p_value) : Array();
}

// "Characters/heroi/heroi.glb" in the contract is a file of the project.
static String _project_file(const Variant &p_file) {
	if (p_file.get_type() != Variant::STRING || String(p_file).is_empty()) {
		return String();
	}
	const String file = String(p_file).replace_char('\\', '/');
	return file.begins_with("res://") ? file : "res://" + file.trim_prefix("/");
}

static Array _json_point(const Vector3 &p_point) {
	return Array{ Math::snapped(p_point.x, 0.01), Math::snapped(p_point.y, 0.01), Math::snapped(p_point.z, 0.01) };
}

// The box a shape fills, in the shape's own space; false for a plane without
// end (WorldBoundaryShape3D), which covers everything.
static bool _shape_bounds(const Ref<Shape3D> &p_shape, AABB &r_bounds) {
	if (Object::cast_to<WorldBoundaryShape3D>(p_shape.ptr())) {
		return false;
	}
	if (const BoxShape3D *box = Object::cast_to<BoxShape3D>(p_shape.ptr())) {
		r_bounds = AABB(-box->get_size() * 0.5, box->get_size());
	} else if (const HeightMapShape3D *height_map = Object::cast_to<HeightMapShape3D>(p_shape.ptr())) {
		const Vector3 size(height_map->get_map_width() - 1, height_map->get_max_height() - height_map->get_min_height(), height_map->get_map_depth() - 1);
		r_bounds = AABB(Vector3(-size.x * 0.5, height_map->get_min_height(), -size.z * 0.5), size);
	} else if (const SphereShape3D *sphere = Object::cast_to<SphereShape3D>(p_shape.ptr())) {
		r_bounds = AABB(Vector3(-1, -1, -1) * sphere->get_radius(), Vector3(2, 2, 2) * sphere->get_radius());
	} else if (const CylinderShape3D *cylinder = Object::cast_to<CylinderShape3D>(p_shape.ptr())) {
		r_bounds = AABB(Vector3(-cylinder->get_radius(), -cylinder->get_height() * 0.5, -cylinder->get_radius()), Vector3(cylinder->get_radius() * 2, cylinder->get_height(), cylinder->get_radius() * 2));
	} else if (const CapsuleShape3D *capsule = Object::cast_to<CapsuleShape3D>(p_shape.ptr())) {
		r_bounds = AABB(Vector3(-capsule->get_radius(), -capsule->get_height() * 0.5, -capsule->get_radius()), Vector3(capsule->get_radius() * 2, capsule->get_height(), capsule->get_radius() * 2));
	} else if (const ConvexPolygonShape3D *convex = Object::cast_to<ConvexPolygonShape3D>(p_shape.ptr())) {
		const Vector<Vector3> points = convex->get_points();
		for (int i = 0; i < points.size(); i++) {
			if (i == 0) {
				r_bounds = AABB(points[i], Vector3());
			} else {
				r_bounds.expand_to(points[i]);
			}
		}
	} else if (const ConcavePolygonShape3D *concave = Object::cast_to<ConcavePolygonShape3D>(p_shape.ptr())) {
		const Vector<Vector3> faces = concave->get_faces();
		for (int i = 0; i < faces.size(); i++) {
			if (i == 0) {
				r_bounds = AABB(faces[i], Vector3());
			} else {
				r_bounds.expand_to(faces[i]);
			}
		}
	} else {
		r_bounds = AABB();
	}
	return true;
}

// What can hold up a player: shapes of bodies that collide, flatter than
// they are wide (not the walls at the edge of the map), and terrains.
struct Ground {
	String node;
	String kind;
	Rect2 area;
	bool endless = false;
};

static void _find_grounds(const SceneNodes &p_scene, LocalVector<Ground> &r_grounds) {
	for (Node *node : p_scene.nodes) {
		if (const CollisionShape3D *shape_node = Object::cast_to<CollisionShape3D>(node)) {
			const CollisionObject3D *body = Object::cast_to<CollisionObject3D>(shape_node->get_parent());
			if (!body || body->get_collision_layer() == 0 || shape_node->is_disabled() || shape_node->get_shape().is_null()) {
				continue;
			}
			Ground ground;
			ground.node = _path_of(p_scene.root, shape_node);
			ground.kind = shape_node->get_shape()->get_class();
			AABB bounds;
			if (!_shape_bounds(shape_node->get_shape(), bounds)) {
				ground.endless = true;
				r_grounds.push_back(ground);
				continue;
			}
			const AABB placed = _transform_in_scene(p_scene.root, shape_node).xform(bounds);
			if (placed.size.y > MAX(placed.size.x, placed.size.z) * 0.5) {
				continue;
			}
			ground.area = Rect2(placed.position.x, placed.position.z, placed.size.x, placed.size.z);
			r_grounds.push_back(ground);
		} else if (node->is_class("EretheaTerrain3D") && uint32_t(node->get("collision_layer")) != 0) {
			// From modules/erethea_terrain, through its properties: this
			// module doesn't need that one.
			const Ref<Resource> data = node->get("data");
			if (data.is_null() || !data->has_method("get_size")) {
				continue;
			}
			const Vector2 size = data->call("get_size");
			const AABB placed = _transform_in_scene(p_scene.root, node).xform(AABB(Vector3(-size.x * 0.5, 0, -size.y * 0.5), Vector3(size.x, 0, size.y)));
			Ground ground;
			ground.node = _path_of(p_scene.root, node);
			ground.kind = node->get_class();
			ground.area = Rect2(placed.position.x, placed.position.z, placed.size.x, placed.size.z);
			r_grounds.push_back(ground);
		}
	}
}

static bool _is_on_ground(const LocalVector<Ground> &p_grounds, const Vector2 &p_point) {
	for (const Ground &ground : p_grounds) {
		if (ground.endless || ground.area.grow(0.001).has_point(p_point)) {
			return true;
		}
	}
	return false;
}

// One character of the contract that is in the scene.
struct FoundCharacter {
	String id;
	Node *model = nullptr;
	AnimationMixer *player = nullptr;
	Array required_animations;
};

static Dictionary _criterion(const String &p_id, const Dictionary &p_asks) {
	Dictionary criterion;
	criterion["id"] = p_id;
	if (p_asks.has(p_id)) {
		criterion["asks"] = p_asks[p_id];
	}
	return criterion;
}

static Dictionary _capture_call(const Vector3 &p_position, const String &p_file) {
	Dictionary arguments;
	arguments["camera_position"] = _json_point(p_position);
	arguments["camera_target"] = _json_point(Vector3());
	arguments["save_to"] = p_file;
	Dictionary call;
	call["tool"] = "take_screenshot";
	call["arguments"] = arguments;
	return call;
}

static void _check_characters(const SceneNodes &p_scene, const Dictionary &p_check, const Dictionary &p_asks, Array &r_criteria, LocalVector<FoundCharacter> &r_found) {
	// personagens_presentes
	Dictionary present = _criterion("personagens_presentes", p_asks);
	Array found;
	Array missing;
	Array not_made;
	for (const Variant &entry : _array(p_check.get("personagens", Variant()))) {
		const Dictionary character = _dictionary(entry);
		const String id = character.get("id", "");
		const String file = _project_file(character.get("arquivo", Variant()));
		if (!bool(character.get("feito", !file.is_empty())) || file.is_empty()) {
			not_made.push_back(id);
			continue;
		}
		const LocalVector<Node *> *instances = p_scene.instances.getptr(file);
		if (!instances || instances->is_empty()) {
			Dictionary absent;
			absent["id"] = id;
			absent["file"] = file;
			missing.push_back(absent);
			continue;
		}
		FoundCharacter character_found;
		character_found.id = id;
		character_found.model = (*instances)[0];
		character_found.required_animations = _array(character.get("animacoes_obrigatorias", Variant()));
		// Godot puts a model's animations in an AnimationPlayer inside it; a
		// scene made around the model may have its own.
		character_found.player = _first_of<AnimationPlayer>(character_found.model);
		if (!character_found.player && character_found.model->get_parent()) {
			character_found.player = _first_of<AnimationPlayer>(character_found.model->get_parent());
		}
		r_found.push_back(character_found);
		Dictionary there;
		there["id"] = id;
		there["file"] = file;
		there["node"] = _path_of(p_scene.root, character_found.model);
		there["instances"] = instances->size();
		found.push_back(there);
	}
	present["ok"] = missing.is_empty();
	present["found"] = found;
	present["missing"] = missing;
	if (!not_made.is_empty()) {
		present["not_made_yet"] = not_made;
	}
	if (!missing.is_empty()) {
		present["next"] = "Instance each missing model (or the character's scene made around it) with create_node {\"scene\": file}, or build the scenes with run_script and the Fornalha's montar.gd.";
	}
	r_criteria.push_back(present);

	// animacoes_ligadas
	Dictionary animations = _criterion("animacoes_ligadas", p_asks);
	Array characters;
	bool all_there = true;
	for (const FoundCharacter &character : r_found) {
		Dictionary checked;
		checked["id"] = character.id;
		Array lacking;
		if (character.player) {
			checked["player"] = _path_of(p_scene.root, character.player);
			LocalVector<StringName> names;
			character.player->get_animation_list(&names);
			Array has;
			for (const StringName &name : names) {
				has.push_back(String(name));
			}
			checked["animations"] = has;
			for (const Variant &name : character.required_animations) {
				if (!character.player->has_animation(StringName(String(name)))) {
					lacking.push_back(name);
				}
			}
		} else {
			checked["player"] = Variant();
			lacking = character.required_animations.duplicate();
		}
		checked["missing"] = lacking;
		all_there = all_there && lacking.is_empty();
		characters.push_back(checked);
	}
	animations["ok"] = all_there;
	animations["characters"] = characters;
	if (!all_there) {
		animations["next"] = "Make the missing animations with create_animation (or in the Fornalha), with exactly these names.";
	}
	r_criteria.push_back(animations);
}

static void _check_skeletons(const SceneNodes &p_scene, const Dictionary &p_contract, const Dictionary &p_check, const Dictionary &p_asks, const LocalVector<FoundCharacter> &p_found, Array &r_criteria) {
	Dictionary criterion = _criterion("esqueleto_bate", p_asks);
	const Dictionary skeletons = _dictionary(p_contract.get("esqueletos", Variant()));
	HashMap<String, String> skeleton_types;
	for (const Variant &entry : _array(p_check.get("personagens_no_disco", Variant()))) {
		const Dictionary on_disk = _dictionary(entry);
		skeleton_types[on_disk.get("id", "")] = on_disk.get("esqueleto", "");
	}
	bool ok = true;
	Array characters;
	for (const FoundCharacter &character : p_found) {
		Dictionary checked;
		checked["id"] = character.id;
		const String type = skeleton_types.has(character.id) ? skeleton_types[character.id] : String();
		checked["skeleton_type"] = type;
		Skeleton3D *skeleton = _first_of<Skeleton3D>(character.model);
		if (!skeleton) {
			checked["skeleton"] = Variant();
			if (!type.is_empty() && type != "sem_esqueleto") {
				checked["problem"] = "The model has no Skeleton3D.";
				ok = false;
			}
			characters.push_back(checked);
			continue;
		}
		checked["skeleton"] = _path_of(p_scene.root, skeleton);
		checked["bones"] = skeleton->get_bone_count();
		const Dictionary spec = _dictionary(skeletons.get(type, Variant()));
		Array missing_bones;
		for (const Variant &entry : _array(spec.get("ossos", Variant()))) {
			const String bone = _dictionary(entry).get("osso", "");
			if (!bone.is_empty() && skeleton->find_bone(bone) < 0) {
				missing_bones.push_back(bone);
			}
		}
		checked["missing_bones"] = missing_bones;
		ok = ok && missing_bones.is_empty();
		const Dictionary fingers = _dictionary(spec.get("dedos", Variant()));
		const int per_hand = fingers.get("por_mao", 0);
		if (per_hand > 0) {
			const int bones_per_finger = fingers.get("ossos_por_dedo", 3);
			Dictionary counted;
			static const char *SIDES[] = { "l", "r" };
			for (const char *side : SIDES) {
				int whole = 0;
				for (const Variant &name : _array(fingers.get("nomes", Variant()))) {
					bool has_all = true;
					for (int i = 1; i <= bones_per_finger; i++) {
						has_all = has_all && skeleton->find_bone(vformat("%s_%02d_%s", String(name), i, side)) >= 0;
					}
					whole += has_all ? 1 : 0;
				}
				counted[side] = whole;
				ok = ok && whole >= per_hand;
			}
			checked["fingers_per_hand"] = counted;
		}
		// The animations of its AnimationPlayer move only its bones.
		Array wrong;
		if (character.player) {
			Node *animated = character.player->get_node_or_null(character.player->get_root_node());
			LocalVector<StringName> names;
			character.player->get_animation_list(&names);
			for (const StringName &name : names) {
				const Ref<Animation> animation = character.player->get_animation(name);
				PackedStringArray unknown;
				for (int track = 0; animated && animation.is_valid() && track < animation->get_track_count(); track++) {
					const NodePath path = animation->track_get_path(track);
					if (path.get_subname_count() == 0) {
						continue;
					}
					const Skeleton3D *target = Object::cast_to<Skeleton3D>(animated->get_node_or_null(NodePath(path.get_names(), false)));
					const String bone = path.get_subname(0);
					if (target && target->find_bone(bone) < 0 && !unknown.has(bone)) {
						unknown.push_back(bone);
					}
				}
				if (!unknown.is_empty()) {
					Dictionary problem;
					problem["animation"] = String(name);
					problem["unknown_bones"] = unknown;
					wrong.push_back(problem);
				}
			}
		}
		checked["animations_with_unknown_bones"] = wrong;
		ok = ok && wrong.is_empty();
		characters.push_back(checked);
	}
	criterion["ok"] = ok;
	criterion["characters"] = characters;
	criterion["next"] = String(ok ? "" : "Fix the skeleton in the Fornalha, or the animations' tracks. ") + "Then the Fornalha's check_motion measures each animation made in the editor (fingers, jitter, feet on the ground).";
	r_criteria.push_back(criterion);
}

static void _check_objects(const SceneNodes &p_scene, const Dictionary &p_check, const Dictionary &p_asks, Array &r_criteria) {
	Dictionary criterion = _criterion("objetos_presentes", p_asks);
	Array found;
	Array missing;
	for (const Variant &entry : _array(p_check.get("objetos_no_disco", Variant()))) {
		const String file = _project_file(entry);
		if (file.is_empty()) {
			continue;
		}
		const LocalVector<Node *> *instances = p_scene.instances.getptr(file);
		if (!instances || instances->is_empty()) {
			missing.push_back(file);
			continue;
		}
		Dictionary there;
		there["file"] = file;
		there["node"] = _path_of(p_scene.root, (*instances)[0]);
		there["instances"] = instances->size();
		found.push_back(there);
	}
	criterion["ok"] = missing.is_empty();
	criterion["found"] = found;
	criterion["missing"] = missing;
	if (!missing.is_empty()) {
		criterion["next"] = "Instance each missing object with create_node {\"scene\": file}, in the scene or in the hand (a BoneAttachment3D) of whoever uses it.";
	}
	r_criteria.push_back(criterion);
}

static void _check_map(const SceneNodes &p_scene, const Dictionary &p_check, const Dictionary &p_asks, Array &r_criteria) {
	Dictionary criterion = _criterion("mapa_montado", p_asks);
	const Dictionary map = _dictionary(p_check.get("mapa", Variant()));
	const Variant size_value = map.get("tamanho_m", Variant());
	const double side = (size_value.get_type() == Variant::INT || size_value.get_type() == Variant::FLOAT) ? double(size_value) : 0.0;

	LocalVector<Ground> grounds;
	_find_grounds(p_scene, grounds);
	Array listed;
	Rect2 extent;
	bool has_extent = false;
	for (uint32_t i = 0; i < grounds.size(); i++) {
		if (i < uint32_t(MAX_LISTED_GROUNDS)) {
			Dictionary ground;
			ground["node"] = grounds[i].node;
			ground["shape"] = grounds[i].kind;
			if (grounds[i].endless) {
				ground["endless"] = true;
			} else {
				ground["size_m"] = Array{ Math::snapped(grounds[i].area.size.x, 0.01), Math::snapped(grounds[i].area.size.y, 0.01) };
			}
			listed.push_back(ground);
		}
		if (!grounds[i].endless) {
			extent = has_extent ? extent.merge(grounds[i].area) : grounds[i].area;
			has_extent = true;
		}
	}
	Dictionary ground_report;
	ground_report["grounds"] = listed;
	bool ok = !grounds.is_empty();
	if (side > 0.0) {
		// The map is a square of that side around the origin (the
		// Fornalha's montar.gd), measured a little inside its edge.
		const double half = side * 0.5 * 0.99;
		int covered = 0;
		Array holes;
		for (int i = 0; i < GROUND_SAMPLES; i++) {
			for (int j = 0; j < GROUND_SAMPLES; j++) {
				const Vector2 point(-half + 2.0 * half * i / (GROUND_SAMPLES - 1), -half + 2.0 * half * j / (GROUND_SAMPLES - 1));
				if (_is_on_ground(grounds, point)) {
					covered++;
				} else if (holes.size() < MAX_LISTED_HOLES) {
					holes.push_back(Array{ Math::snapped(point.x, 0.1), Math::snapped(point.y, 0.1) });
				}
			}
		}
		const double coverage = double(covered) / (GROUND_SAMPLES * GROUND_SAMPLES);
		ground_report["map_side_m"] = side;
		ground_report["covered"] = Math::snapped(coverage, 0.001);
		ground_report["holes_xz"] = holes;
		ok = covered == GROUND_SAMPLES * GROUND_SAMPLES;
	} else if (has_extent) {
		ground_report["extent_m"] = Array{ Math::snapped(extent.size.x, 0.01), Math::snapped(extent.size.y, 0.01) };
	}
	criterion["ground"] = ground_report;

	// The areas of the bible. On a map from the Fornalha they're painted on
	// its terrain, not nodes.
	const Array areas = _array(map.get("areas", Variant()));
	if (bool(map.get("existe", false))) {
		criterion["areas"] = "On the Fornalha's map, the areas and regioes_do_mapa are painted on its terrain: look at them from above.";
	} else if (!areas.is_empty()) {
		Array found;
		Array missing;
		for (const Variant &entry : areas) {
			const String id = _dictionary(entry).get("id", "");
			if (id.is_empty()) {
				continue;
			}
			bool there = false;
			for (const Node *node : p_scene.nodes) {
				const String name = String(node->get_name()).to_lower();
				if (name == id.to_lower() || node->get_scene_file_path().contains("/areas/" + id + ".")) {
					there = true;
					break;
				}
			}
			(there ? found : missing).push_back(id);
		}
		criterion["areas_found"] = found;
		criterion["areas_missing"] = missing;
		ok = ok && missing.is_empty();
	}
	criterion["ok"] = ok;
	const double height = side > 0.0 ? side * 0.9 : 60.0;
	Array next;
	next.push_back(_capture_call(Vector3(0, height, height * 0.25), String(CAPTURES_FOLDER) + "mapa_de_cima.png"));
	Dictionary test;
	test["tool"] = "run_test";
	test["why"] = "Nobody falls through a hole, and the player walks.";
	next.push_back(test);
	criterion["next"] = next;
	r_criteria.push_back(criterion);
}

EretheaMcpToolResult check_scene(const Dictionary &p_arguments) {
	String error;
	String contract_file = DEFAULT_CONTRACT;
	if (p_arguments.has("contract") && !EretheaMcpSceneTools::project_path(p_arguments["contract"], contract_file, error)) {
		return EretheaMcpToolResult::error(error);
	}
	if (!FileAccess::exists(contract_file)) {
		return EretheaMcpToolResult::error(vformat("%s doesn't exist. The Fornalha writes it in each of its projects (its MCP server also gives it, with get_engine_contract); check_scene measures a scene against it.", contract_file));
	}
	const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(contract_file));
	const Dictionary contract = _dictionary(parsed);
	const Dictionary check = _dictionary(contract.get("conferencia_da_cena", Variant()));
	if (check.is_empty()) {
		return EretheaMcpToolResult::error(vformat("%s has no \"conferencia_da_cena\": is it the Fornalha's ai/contrato_da_engine.json?", contract_file));
	}

	// The scene: the one being edited, or another one read from its file.
	Node *edited = EditorNode::get_singleton()->get_edited_scene();
	Node *root = edited;
	Node *read = nullptr;
	if (p_arguments.has("scene")) {
		String file;
		if (!EretheaMcpSceneTools::project_path(p_arguments["scene"], file, error)) {
			return EretheaMcpToolResult::error(error);
		}
		if (!edited || edited->get_scene_file_path() != file) {
			const Ref<PackedScene> packed = ResourceLoader::load(file, "PackedScene");
			if (packed.is_null()) {
				return EretheaMcpToolResult::error(vformat("%s isn't a scene that can be loaded.", file));
			}
			read = packed->instantiate();
			if (!read) {
				return EretheaMcpToolResult::error(vformat("%s couldn't be instanced.", file));
			}
			read->set_scene_file_path(file);
			root = read;
		}
	}
	if (!root) {
		return EretheaMcpToolResult::error("No scene is open. Open the game's scene with open_scene, or give scene, such as \"res://principal.tscn\".");
	}

	SceneNodes scene;
	scene.root = root;
	_collect(root, scene);

	Dictionary asks;
	Array contract_criteria = _array(check.get("criterios", Variant()));
	for (const Variant &entry : contract_criteria) {
		const Dictionary criterion = _dictionary(entry);
		asks[criterion.get("id", "")] = criterion.get("cobra", "");
	}

	Array criteria;
	LocalVector<FoundCharacter> characters;
	_check_characters(scene, check, asks, criteria, characters);
	_check_skeletons(scene, contract, check, asks, characters, criteria);
	_check_objects(scene, check, asks, criteria);
	_check_map(scene, check, asks, criteria);

	// What only a picture or a game run measures.
	const Dictionary style = _dictionary(check.get("estilo", Variant()));
	const String capture = String(CAPTURES_FOLDER) + "estilo.png";
	{
		Dictionary criterion = _criterion("estilo", asks);
		criterion["ok"] = Variant();
		criterion["render"] = style.get("render", Variant());
		criterion["palette"] = style.get("paleta", Variant());
		criterion["next"] = vformat("take_screenshot (target \"game\" while run_game plays it, or \"3d\") with save_to \"%s\", then the Fornalha's check_style with {\"arquivo\": \"%s\"}.", capture, capture.trim_prefix("res://"));
		criteria.push_back(criterion);
	}
	{
		Dictionary criterion = _criterion("referencia", asks);
		criterion["ok"] = Variant();
		criterion["next"] = vformat("When the bible has an approved reference: the Fornalha's compare_reference with the reference and {\"arquivo\": \"%s\"}.", capture.trim_prefix("res://"));
		criteria.push_back(criterion);
	}
	{
		Dictionary criterion = _criterion("sem_erros", asks);
		criterion["ok"] = Variant();
		criterion["next"] = "run_test with this scene: it plays the game and reports its errors and whether the player walks.";
		criteria.push_back(criterion);
	}
	// Criteria the Fornalha adds later: listed, with how it says to measure them.
	for (const Variant &entry : contract_criteria) {
		const Dictionary criterion = _dictionary(entry);
		bool known = false;
		for (const Variant &done : criteria) {
			known = known || Dictionary(done)["id"] == criterion.get("id", "");
		}
		if (!known) {
			Dictionary unknown = _criterion(criterion.get("id", ""), asks);
			unknown["ok"] = Variant();
			unknown["next"] = criterion.get("como_medir", "");
			criteria.push_back(unknown);
		}
	}

	PackedStringArray passed;
	PackedStringArray failed;
	PackedStringArray to_measure;
	for (const Variant &entry : criteria) {
		const Dictionary criterion = entry;
		const Variant ok = criterion["ok"];
		(ok.get_type() == Variant::NIL ? to_measure : (bool(ok) ? passed : failed)).push_back(criterion["id"]);
	}
	Dictionary result;
	result["contract"] = contract_file;
	result["scene"] = root->get_scene_file_path();
	result["passed"] = passed.size();
	result["failed"] = failed.size();
	result["to_measure"] = to_measure.size();
	String summary = vformat("%d of %d criteria pass.", passed.size(), criteria.size());
	if (!failed.is_empty()) {
		summary += vformat(" Failing: %s.", String(", ").join(failed));
	}
	if (!to_measure.is_empty()) {
		summary += vformat(" To measure with a screenshot or a game run: %s.", String(", ").join(to_measure));
	}
	result["summary"] = summary;
	result["criteria"] = criteria;
	if (read) {
		memdelete(read);
	}
	return EretheaMcpToolResult::object(result);
}

} // namespace EretheaMcpSceneCheck

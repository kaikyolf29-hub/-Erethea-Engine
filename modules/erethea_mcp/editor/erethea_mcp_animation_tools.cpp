/**************************************************************************/
/*  erethea_mcp_animation_tools.cpp                                       */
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

#include "erethea_mcp_animation_tools.h"

#include "erethea_mcp_scene_tools.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "editor/editor_node.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/animation/animation_player.h"
#include "scene/resources/3d/skin.h"
#include "scene/resources/animation_library.h"
#include "scene/resources/mesh.h"

#include "modules/modules_enabled.gen.h" // For gltf.

#ifdef MODULE_GLTF_ENABLED
#include "modules/gltf/gltf_document.h"
#include "modules/gltf/gltf_state.h"
#endif

namespace EretheaMcpAnimationTools {

static constexpr double MAX_SECONDS = 60.0;
static constexpr int MAX_KEYS = 240;
static constexpr real_t MAX_MOVE = 10.0;
// The frame rate of the Fornalha's animations, for the editor's timeline.
static constexpr double FRAMES_PER_SECOND = 30.0;
// Where the clips for other programs go: a hidden folder, which the editor
// doesn't import.
static const char *CLIPS_FOLDER = "res://.erethea/clips";

static EretheaMcpToolResult _error(const String &p_message) {
	return EretheaMcpToolResult::error(p_message);
}

static String _text(const Variant &p_value) {
	return p_value.get_type() == Variant::STRING || p_value.get_type() == Variant::STRING_NAME ? String(p_value).strip_edges() : String();
}

// 1 for a bone of the character's left side ("hand_l", "LeftHand",
// "mixamorig:LeftArm", "Arm.L"), -1 for the right side, 0 otherwise.
static int _side_of(const String &p_bone) {
	String name = p_bone.to_lower();
	const int colon = name.rfind_char(':');
	if (colon >= 0) {
		name = name.substr(colon + 1);
	}
	if (name.begins_with("left") || name.begins_with("l_")) {
		return 1;
	}
	if (name.begins_with("right") || name.begins_with("r_")) {
		return -1;
	}
	const char *separators[4] = { "_", ".", "-", " " };
	for (const char *separator : separators) {
		const String separator_text = separator;
		if (name.ends_with(separator_text + "l") || name.ends_with(separator_text + "left")) {
			return 1;
		}
		if (name.ends_with(separator_text + "r") || name.ends_with(separator_text + "right")) {
			return -1;
		}
	}
	return 0;
}

// A character of the scene being edited: its skeleton, the AnimationPlayer
// that moves it, if any, and its axes.
struct Character {
	Node *node = nullptr;
	Skeleton3D *skeleton = nullptr;
	AnimationPlayer *player = nullptr;
	// The node that the paths of the tracks start from.
	Node *track_root = nullptr;
	// Columns: the character's left, up and front, in the skeleton's space.
	Basis axes;
	bool axes_from_bones = false;
	// Skeleton units in a meter of the character's space.
	real_t units_per_meter = 1.0;
};

static void _collect(Node *p_node, LocalVector<Skeleton3D *> &r_skeletons, LocalVector<AnimationPlayer *> &r_players) {
	if (Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(p_node)) {
		r_skeletons.push_back(skeleton);
	}
	if (AnimationPlayer *player = Object::cast_to<AnimationPlayer>(p_node)) {
		r_players.push_back(player);
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_collect(p_node->get_child(i), r_skeletons, r_players);
	}
}

static bool _find_character(const Variant &p_path, Character &r_character, String &r_error) {
	Node *node = EretheaMcpSceneTools::find_node(p_path, r_error, true);
	if (!node) {
		return false;
	}
	LocalVector<Skeleton3D *> skeletons;
	LocalVector<AnimationPlayer *> players;
	_collect(node, skeletons, players);
	Skeleton3D *skeleton = nullptr;
	for (Skeleton3D *candidate : skeletons) {
		// The body's, rather than a weapon's or a cape's.
		if (!skeleton || candidate->get_bone_count() > skeleton->get_bone_count()) {
			skeleton = candidate;
		}
	}
	if (!skeleton || skeleton->get_bone_count() == 0) {
		r_error = vformat("\"%s\" has no Skeleton3D with bones, so there's nothing to animate. get_scene_tree with include_instances shows what's inside it.", _text(p_path));
		return false;
	}
	r_character.node = node;
	r_character.skeleton = skeleton;
	for (AnimationPlayer *player : players) {
		Node *root = player->get_node_or_null(player->get_root_node());
		if (root && (root == skeleton || root->is_ancestor_of(skeleton))) {
			r_character.player = player;
			r_character.track_root = root;
			break;
		}
	}
	if (!r_character.track_root) {
		r_character.track_root = node;
	}

	// The character's axes are its node's, unless the bones of its two sides
	// say where its left is.
	Basis to_skeleton;
	const Node3D *node_3d = Object::cast_to<Node3D>(node);
	if (node_3d && node_3d->is_inside_tree() && skeleton->is_inside_tree()) {
		to_skeleton = (node_3d->get_global_transform().affine_inverse() * skeleton->get_global_transform()).basis.inverse();
	}
	Vector3 up = to_skeleton.xform(Vector3(0, 1, 0));
	r_character.units_per_meter = MAX(up.length(), (real_t)CMP_EPSILON);
	up.normalize();
	Vector3 left = to_skeleton.xform(Vector3(1, 0, 0));
	Vector3 sums[2];
	int counts[2] = { 0, 0 };
	for (int i = 0; i < skeleton->get_bone_count(); i++) {
		const int side = _side_of(skeleton->get_bone_name(i));
		if (side != 0) {
			const int index = side > 0 ? 0 : 1;
			sums[index] += skeleton->get_bone_global_rest(i).origin;
			counts[index]++;
		}
	}
	if (counts[0] > 0 && counts[1] > 0) {
		Vector3 across = sums[0] / counts[0] - sums[1] / counts[1];
		across -= up * across.dot(up);
		if (across.length() > CMP_EPSILON) {
			left = across;
			r_character.axes_from_bones = true;
		}
	}
	left -= up * left.dot(up);
	if (left.length() < CMP_EPSILON) {
		left = up.get_any_perpendicular();
	}
	left.normalize();
	r_character.axes = Basis(left, up, left.cross(up));
	return true;
}

// The child that a bone points to: the next bone of the spine or neck, the
// middle finger of a hand, or its only child. -1 when there's no clear one,
// as for a head with a jaw and eyes, or a bone at the tip.
static int _main_child(const Skeleton3D *p_skeleton, int p_bone) {
	const Vector<int> children = p_skeleton->get_bone_children(p_bone);
	if (children.size() == 1) {
		return children[0];
	}
	const char *chains[5] = { "spine", "chest", "neck", "head", "middle" };
	for (const char *chain : chains) {
		for (int child : children) {
			if (p_skeleton->get_bone_name(child).to_lower().contains(chain)) {
				return child;
			}
		}
	}
	return -1;
}

static Quaternion _rest_rotation(const Skeleton3D *p_skeleton, int p_bone) {
	return p_skeleton->get_bone_rest(p_bone).basis.get_rotation_quaternion();
}

static Quaternion _global_rest_rotation(const Skeleton3D *p_skeleton, int p_bone) {
	return p_bone < 0 ? Quaternion() : p_skeleton->get_bone_global_rest(p_bone).basis.get_rotation_quaternion();
}

// What a key does to a bone.
struct BoneKey {
	double time = 0.0;
	enum Turn {
		TURN_REST,
		TURN_ROTATE,
		TURN_POINT,
	};
	Turn turn = TURN_REST;
	// In the character's axes.
	Quaternion rotate;
	Vector3 point;
	real_t twist = 0.0;
	bool moves = false;
	Vector3 move;
};

struct BoneKeyEarlier {
	bool operator()(const BoneKey &p_a, const BoneKey &p_b) const { return p_a.time < p_b.time; }
};

static bool _vector(const Variant &p_value, const String &p_what, Vector3 &r_vector, String &r_error) {
	if (p_value.get_type() != Variant::ARRAY || Array(p_value).size() != 3) {
		r_error = vformat("%s must be a list of 3 numbers.", p_what);
		return false;
	}
	const Array values = p_value;
	for (int i = 0; i < 3; i++) {
		if (values[i].get_type() != Variant::INT && values[i].get_type() != Variant::FLOAT) {
			r_error = vformat("%s must be a list of 3 numbers.", p_what);
			return false;
		}
		r_vector[i] = values[i];
	}
	return true;
}

static bool _parse_bone_key(const Variant &p_value, const String &p_what, BoneKey &r_key, String &r_error) {
	if (p_value.get_type() != Variant::DICTIONARY || Dictionary(p_value).is_empty()) {
		r_error = vformat("%s must be an object with rotate, point (and twist), move or rest.", p_what);
		return false;
	}
	const Dictionary value = p_value;
	for (const KeyValue<Variant, Variant> &entry : value) {
		const String name = entry.key;
		if (name != "rotate" && name != "point" && name != "twist" && name != "move" && name != "rest") {
			r_error = vformat("%s: \"%s\" isn't known. Use rotate, point (and twist), move or rest.", p_what, name);
			return false;
		}
	}
	const bool rest = value.get("rest", false).booleanize();
	if (int(value.has("rotate")) + int(value.has("point")) + int(rest) > 1) {
		r_error = vformat("%s: give only one of rotate, point and rest.", p_what);
		return false;
	}
	if (value.has("twist") && !value.has("point")) {
		r_error = vformat("%s: twist turns a bone around the direction given by point, so it needs point.", p_what);
		return false;
	}
	if (value.has("rotate")) {
		Vector3 degrees;
		if (!_vector(value["rotate"], p_what + ".rotate", degrees, r_error)) {
			return false;
		}
		// Around the character's X, then Y, then Z.
		r_key.turn = BoneKey::TURN_ROTATE;
		r_key.rotate = Quaternion(Vector3(0, 0, 1), Math::deg_to_rad(degrees.z)) * Quaternion(Vector3(0, 1, 0), Math::deg_to_rad(degrees.y)) * Quaternion(Vector3(1, 0, 0), Math::deg_to_rad(degrees.x));
	}
	if (value.has("point")) {
		if (!_vector(value["point"], p_what + ".point", r_key.point, r_error)) {
			return false;
		}
		if (r_key.point.length() < CMP_EPSILON) {
			r_error = vformat("%s.point is [0, 0, 0], which points nowhere.", p_what);
			return false;
		}
		r_key.turn = BoneKey::TURN_POINT;
		const Variant twist = value.get("twist", 0);
		if (twist.get_type() != Variant::INT && twist.get_type() != Variant::FLOAT) {
			r_error = vformat("%s.twist must be a number of degrees.", p_what);
			return false;
		}
		r_key.twist = Math::deg_to_rad(real_t(twist));
	}
	if (value.has("move")) {
		if (!_vector(value["move"], p_what + ".move", r_key.move, r_error)) {
			return false;
		}
		const Vector3 distance = r_key.move.abs();
		if (MAX(distance.x, MAX(distance.y, distance.z)) > MAX_MOVE) {
			r_error = vformat("%s.move goes more than %d m from the rest pose. Move the character's node instead.", p_what, int(MAX_MOVE));
			return false;
		}
		r_key.moves = true;
	}
	return true;
}

// Makes the tracks of the animation, from the bones nearest the root to the
// tips, so that each bone that points somewhere knows where its parent is.
class AnimationBuilder {
	const Character &character;
	const Skeleton3D *skeleton;
	Ref<Animation> animation;
	LocalVector<int> rotation_tracks;

	// The bone's rotation in the skeleton's space at p_time, from the tracks
	// made so far (and the rest pose for the bones without one).
	Quaternion _global_rotation_at(int p_bone, double p_time) const {
		Quaternion rotation;
		for (int bone = p_bone; bone >= 0; bone = skeleton->get_bone_parent(bone)) {
			Quaternion local = _rest_rotation(skeleton, bone);
			if (rotation_tracks[bone] >= 0) {
				animation->try_rotation_track_interpolate(rotation_tracks[bone], p_time, &local);
			}
			rotation = local * rotation;
		}
		return rotation;
	}

	bool _local_rotation(int p_bone, const BoneKey &p_key, Quaternion &r_rotation, String &r_error) const {
		const int parent = skeleton->get_bone_parent(p_bone);
		const Quaternion axes = character.axes.get_rotation_quaternion();
		switch (p_key.turn) {
			case BoneKey::TURN_REST: {
				r_rotation = _rest_rotation(skeleton, p_bone);
			} break;
			case BoneKey::TURN_ROTATE: {
				// The bone turns from its rest pose, in the character's axes,
				// on top of what its parent does.
				const Quaternion parent_rest = _global_rest_rotation(skeleton, parent);
				const Quaternion turn = axes * p_key.rotate * axes.inverse();
				r_rotation = parent_rest.inverse() * turn * _global_rest_rotation(skeleton, p_bone);
			} break;
			case BoneKey::TURN_POINT: {
				const int child = _main_child(skeleton, p_bone);
				if (child < 0) {
					r_error = vformat("%s has no child bone to point with (it's a tip, or it has several). Use rotate for it.", skeleton->get_bone_name(p_bone));
					return false;
				}
				const Vector3 rest_direction = skeleton->get_bone_global_rest(child).origin - skeleton->get_bone_global_rest(p_bone).origin;
				if (rest_direction.length() < CMP_EPSILON) {
					r_error = vformat("%s and its child %s are at the same place, so it doesn't point anywhere. Use rotate for it.", skeleton->get_bone_name(p_bone), skeleton->get_bone_name(child));
					return false;
				}
				// Where the bone points when it only follows its parent, and the
				// least turn from there to where it must point.
				const Quaternion parent_now = parent >= 0 ? _global_rotation_at(parent, p_key.time) : Quaternion();
				const Quaternion follow = parent_now * _global_rest_rotation(skeleton, parent).inverse();
				const Vector3 from = follow.xform(rest_direction.normalized());
				const Vector3 to = character.axes.xform(p_key.point).normalized();
				const Quaternion global = Quaternion(to, p_key.twist) * Quaternion(from, to) * follow * _global_rest_rotation(skeleton, p_bone);
				r_rotation = parent_now.inverse() * global;
			} break;
		}
		r_rotation.normalize();
		return true;
	}

public:
	AnimationBuilder(const Character &p_character, const Ref<Animation> &p_animation) :
			character(p_character), skeleton(p_character.skeleton), animation(p_animation) {
		rotation_tracks.resize(skeleton->get_bone_count());
		for (int &track : rotation_tracks) {
			track = -1;
		}
	}

	bool add_bone(int p_bone, const LocalVector<BoneKey> &p_keys, bool p_loop, String &r_error) {
		const NodePath path = NodePath(String(character.track_root->get_path_to(skeleton)) + ":" + skeleton->get_bone_name(p_bone));
		const int rotation_track = animation->add_track(Animation::TYPE_ROTATION_3D);
		animation->track_set_path(rotation_track, path);
		animation->track_set_interpolation_type(rotation_track, Animation::INTERPOLATION_CUBIC);
		bool moves = false;
		for (const BoneKey &key : p_keys) {
			moves = moves || key.moves;
		}
		int position_track = -1;
		if (moves) {
			position_track = animation->add_track(Animation::TYPE_POSITION_3D);
			animation->track_set_path(position_track, path);
			animation->track_set_interpolation_type(position_track, Animation::INTERPOLATION_CUBIC);
		}
		const Transform3D rest = skeleton->get_bone_rest(p_bone);
		const int parent = skeleton->get_bone_parent(p_bone);
		const Basis parent_rest = parent >= 0 ? skeleton->get_bone_global_rest(parent).basis : Basis();
		for (const BoneKey &key : p_keys) {
			Quaternion rotation;
			if (!_local_rotation(p_bone, key, rotation, r_error)) {
				return false;
			}
			animation->rotation_track_insert_key(rotation_track, key.time, rotation);
			if (position_track >= 0) {
				// The move is in the character's axes, from the rest pose, on top
				// of what the parent does.
				const Vector3 offset = key.moves ? parent_rest.inverse().xform(character.axes.xform(key.move) * character.units_per_meter) : Vector3();
				animation->position_track_insert_key(position_track, key.time, rest.origin + offset);
			}
		}
		// A cycle ends as it starts.
		const double length = animation->get_length();
		if (p_loop && p_keys[0].time < CMP_EPSILON && p_keys[p_keys.size() - 1].time < length - CMP_EPSILON) {
			animation->rotation_track_insert_key(rotation_track, length, animation->track_get_key_value(rotation_track, 0));
			if (position_track >= 0) {
				animation->position_track_insert_key(position_track, length, animation->track_get_key_value(position_track, 0));
			}
		}
		rotation_tracks[p_bone] = rotation_track;
		return true;
	}
};

// The bones from the roots to the tips.
static LocalVector<int> _bones_in_order(const Skeleton3D *p_skeleton) {
	LocalVector<int> order;
	for (int bone : p_skeleton->get_parentless_bones()) {
		order.push_back(bone);
	}
	for (uint32_t i = 0; i < order.size(); i++) {
		for (int child : p_skeleton->get_bone_children(order[i])) {
			order.push_back(child);
		}
	}
	return order;
}

static String _bone_list(const Skeleton3D *p_skeleton) {
	PackedStringArray names;
	for (int i = 0; i < p_skeleton->get_bone_count() && i < 120; i++) {
		names.push_back(p_skeleton->get_bone_name(i));
	}
	return String(", ").join(names);
}

#ifdef MODULE_GLTF_ENABLED
// Writes the animation as a glTF clip with the character's bones, for model
// programs and the Fornalha's apply_motion. The bones go with a small
// triangle bound to them, so that programs read them as an armature (a skin)
// and not as empty nodes.
static Error _write_clip(const Character &p_character, const Ref<Animation> &p_animation, const String &p_name, const String &p_path, String &r_error) {
	Node3D *root = memnew(Node3D);
	// Not the animation's name, which glTF names must not repeat.
	root->set_name("Armature");
	Skeleton3D *skeleton = memnew(Skeleton3D);
	skeleton->set_name("Skeleton3D");
	root->add_child(skeleton);
	skeleton->set_owner(root);
	const Skeleton3D *source = p_character.skeleton;
	for (int i = 0; i < source->get_bone_count(); i++) {
		skeleton->add_bone(source->get_bone_name(i));
	}
	for (int i = 0; i < source->get_bone_count(); i++) {
		skeleton->set_bone_parent(i, source->get_bone_parent(i));
		skeleton->set_bone_rest(i, source->get_bone_rest(i));
	}
	skeleton->reset_bone_poses();

	const int first_bone = source->get_parentless_bones().is_empty() ? 0 : source->get_parentless_bones()[0];
	const Vector3 corner = source->get_bone_global_rest(first_bone).origin;
	const real_t size = 0.01 * p_character.units_per_meter;
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = PackedVector3Array{ corner, corner + Vector3(size, 0, 0), corner + Vector3(0, size, 0) };
	arrays[Mesh::ARRAY_BONES] = PackedInt32Array{ first_bone, 0, 0, 0, first_bone, 0, 0, 0, first_bone, 0, 0, 0 };
	arrays[Mesh::ARRAY_WEIGHTS] = PackedFloat32Array{ 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	MeshInstance3D *bones = memnew(MeshInstance3D);
	bones->set_name("Bones");
	bones->set_mesh(mesh);
	skeleton->add_child(bones);
	bones->set_owner(root);
	bones->set_skin(skeleton->create_skin_from_rest_transforms());
	bones->set_skeleton_path(NodePath(".."));

	AnimationPlayer *player = memnew(AnimationPlayer);
	player->set_name("AnimationPlayer");
	root->add_child(player);
	player->set_owner(root);
	Ref<Animation> clip = p_animation->duplicate();
	for (int i = 0; i < clip->get_track_count(); i++) {
		const NodePath path = clip->track_get_path(i);
		clip->track_set_path(i, NodePath("Skeleton3D:" + path.get_concatenated_subnames()));
	}
	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation(p_name, clip);
	player->add_animation_library(StringName(), library);

	Ref<GLTFDocument> document;
	document.instantiate();
	Ref<GLTFState> state;
	state.instantiate();
	state->set_bake_fps(FRAMES_PER_SECOND);
	Error error = document->append_from_scene(root, state);
	if (error == OK) {
		const String folder = ProjectSettings::get_singleton()->globalize_path(p_path.get_base_dir());
		DirAccess::make_dir_recursive_absolute(folder);
		error = document->write_to_filesystem(state, ProjectSettings::get_singleton()->globalize_path(p_path));
	}
	if (error != OK) {
		r_error = vformat("The clip %s couldn't be written (%s).", p_path, error_names[error]);
	}
	memdelete(root);
	return error;
}
#endif

EretheaMcpToolResult create_animation(const Dictionary &p_arguments) {
	String error;
	Character character;
	if (!_find_character(p_arguments.get("character", Variant()), character, error)) {
		return _error(error);
	}
	const Skeleton3D *skeleton = character.skeleton;

	const String name = _text(p_arguments.get("name", Variant()));
	if (name.is_empty() || !AnimationLibrary::is_valid_animation_name(name)) {
		return _error("\"name\" must be the animation's name, without / : , or [, such as \"acenar\" or \"wave\".");
	}
	const Variant seconds_variant = p_arguments.get("seconds", Variant());
	if ((seconds_variant.get_type() != Variant::INT && seconds_variant.get_type() != Variant::FLOAT) || double(seconds_variant) < 0.1 || double(seconds_variant) > MAX_SECONDS) {
		return _error(vformat("\"seconds\" must be the animation's length, from 0.1 to %d seconds.", int(MAX_SECONDS)));
	}
	const double seconds = seconds_variant;
	const bool loop = p_arguments.get("loop", false).booleanize();

	const Variant keys_variant = p_arguments.get("keys", Variant());
	if (keys_variant.get_type() != Variant::ARRAY || Array(keys_variant).is_empty()) {
		return _error("\"keys\" must be a list of key poses: objects with time (seconds) and bones ({\"bone name\": {\"point\": [x, y, z]}, ...}).");
	}
	const Array keys = keys_variant;
	if (keys.size() > MAX_KEYS) {
		return _error(vformat("At most %d key poses; the animation moves smoothly between them.", MAX_KEYS));
	}
	HashMap<int, LocalVector<BoneKey>> bone_keys;
	PackedStringArray unknown;
	for (int i = 0; i < keys.size(); i++) {
		const String what = vformat("keys[%d]", i);
		if (keys[i].get_type() != Variant::DICTIONARY) {
			return _error(vformat("%s must be an object with time and bones.", what));
		}
		const Dictionary key = keys[i];
		const Variant time = key.get("time", Variant());
		if ((time.get_type() != Variant::INT && time.get_type() != Variant::FLOAT) || double(time) < 0.0 || double(time) > seconds + CMP_EPSILON) {
			return _error(vformat("%s.time must be a second from 0 to %s.", what, String::num(seconds)));
		}
		const Variant bones_variant = key.get("bones", Variant());
		if (bones_variant.get_type() != Variant::DICTIONARY || Dictionary(bones_variant).is_empty()) {
			return _error(vformat("%s.bones must be an object of bone names, such as {\"upperarm_r\": {\"point\": [0, 1, 0]}}.", what));
		}
		for (const KeyValue<Variant, Variant> &entry : Dictionary(bones_variant)) {
			const String bone_name = entry.key;
			const int bone = skeleton->find_bone(bone_name);
			if (bone < 0) {
				if (!unknown.has(bone_name)) {
					unknown.push_back(bone_name);
				}
				continue;
			}
			BoneKey bone_key;
			bone_key.time = MIN(double(time), seconds);
			if (!_parse_bone_key(entry.value, vformat("%s.bones.%s", what, bone_name), bone_key, error)) {
				return _error(error);
			}
			LocalVector<BoneKey> &list = bone_keys[bone];
			for (const BoneKey &other : list) {
				if (Math::is_equal_approx(other.time, bone_key.time)) {
					return _error(vformat("%s is given twice at %s s.", bone_name, String::num(bone_key.time)));
				}
			}
			list.push_back(bone_key);
		}
	}
	if (!unknown.is_empty()) {
		return _error(vformat("%s has no bone %s. Its bones: %s.", skeleton->get_name(), String(", ").join(unknown), _bone_list(skeleton)));
	}

	Ref<Animation> animation;
	animation.instantiate();
	animation->set_length(seconds);
	animation->set_loop_mode(loop ? Animation::LOOP_LINEAR : Animation::LOOP_NONE);
	animation->set_step(1.0 / FRAMES_PER_SECOND);
	AnimationBuilder builder(character, animation);
	Array moved;
	for (int bone : _bones_in_order(skeleton)) {
		if (!bone_keys.has(bone)) {
			continue;
		}
		LocalVector<BoneKey> &list = bone_keys[bone];
		list.sort_custom<BoneKeyEarlier>();
		if (!builder.add_bone(bone, list, loop, error)) {
			return _error(error);
		}
		moved.push_back(skeleton->get_bone_name(bone));
	}

	// The animation's file: next to the character's model or scene.
	Node *scene_root = EditorNode::get_singleton()->get_edited_scene();
	String file;
	if (p_arguments.has("file")) {
		if (!EretheaMcpSceneTools::project_path(p_arguments["file"], file, error)) {
			return _error(error);
		}
		const String extension = file.get_extension().to_lower();
		if (extension != "tres" && extension != "res") {
			return _error(vformat("\"%s\" isn't an animation file: use .tres (or .res).", file));
		}
	} else {
		String folder = character.node->get_scene_file_path().get_base_dir();
		if (folder.is_empty()) {
			folder = scene_root->get_scene_file_path().get_base_dir();
		}
		if (folder.is_empty()) {
			folder = "res://";
		}
		file = folder.path_join("animations").path_join(name + ".tres");
	}
	DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(file.get_base_dir()));
	animation->set_path(file, true);
	Error saved = ResourceSaver::save(animation, file);
	if (saved != OK) {
		return _error(vformat("The animation couldn't be saved to %s (%s).", file, error_names[saved]));
	}
	EditorFileSystem::get_singleton()->update_file(file);

	Dictionary result;
	result["animation"] = name;
	result["seconds"] = seconds;
	result["loop"] = loop;
	result["file"] = file;
	result["bones"] = moved;
	result["keys"] = keys.size();
	Dictionary where;
	where["node"] = String(scene_root->get_path_to(character.node));
	where["skeleton"] = String(scene_root->get_path_to(character.skeleton));
	where["player"] = character.player ? Variant(String(scene_root->get_path_to(character.player))) : Variant();
	where["axes"] = character.axes_from_bones ? "x to the character's left (found from the bones of its two sides), y up, z to its front" : "the axes of the character's node: x left, y up, z front";
	result["character"] = where;

	// In the character's AnimationPlayer, when it's saved with the scene.
	String not_added;
	if (!character.player) {
		not_added = "The character has no AnimationPlayer.";
	} else if (!EretheaMcpSceneTools::is_in_scene(scene_root, character.player)) {
		const Node *owner = character.player->get_owner();
		not_added = vformat("Its AnimationPlayer comes from %s, which the scene can't change.", owner ? owner->get_scene_file_path() : String("an instanced scene"));
	} else {
		Ref<AnimationLibrary> library = character.player->has_animation_library(StringName()) ? character.player->get_animation_library(StringName()) : Ref<AnimationLibrary>();
		const String library_path = library.is_valid() ? library->get_path() : String();
		if (library.is_valid() && !library_path.is_empty() && !library_path.begins_with(scene_root->get_scene_file_path() + "::")) {
			not_added = vformat("The AnimationPlayer's animations come from %s, which the scene can't change.", library_path.get_slice("::", 0));
		} else {
			EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
			undo_redo->create_action(vformat("%s: Animation %s of %s", String(EretheaMcpSceneTools::get_action_source()), name, character.node->get_name()), UndoRedo::MERGE_DISABLE, scene_root);
			if (library.is_null()) {
				library.instantiate();
				library->add_animation(name, animation);
				undo_redo->add_do_method(character.player, "add_animation_library", StringName(), library);
				undo_redo->add_undo_method(character.player, "remove_animation_library", StringName());
			} else if (library->has_animation(name)) {
				undo_redo->add_do_method(library.ptr(), "add_animation", name, animation);
				undo_redo->add_undo_method(library.ptr(), "add_animation", name, library->get_animation(name));
			} else {
				undo_redo->add_do_method(library.ptr(), "add_animation", name, animation);
				undo_redo->add_undo_method(library.ptr(), "remove_animation", name);
			}
			undo_redo->commit_action();
			result["added_to_player"] = true;
		}
	}
	if (!not_added.is_empty()) {
		result["added_to_player"] = false;
		result["not_added_because"] = not_added;
	}

	// The clip for other programs, by default for characters that come from a
	// model file, as the Fornalha's do.
	const String model = character.node->get_scene_file_path();
	const String model_extension = model.get_extension().to_lower();
	const bool from_model = !model.is_empty() && model_extension != "tscn" && model_extension != "scn";
	if (p_arguments.get("clip", from_model).booleanize()) {
#ifdef MODULE_GLTF_ENABLED
		const String owner_name = from_model ? model.get_file().get_basename() : String(character.node->get_name());
		const String clip = String(CLIPS_FOLDER).path_join(owner_name.validate_filename()).path_join(name + ".glb");
		if (_write_clip(character, animation, name, clip, error) != OK) {
			return _error(error);
		}
		const String clip_file = ProjectSettings::get_singleton()->globalize_path(clip);
		result["clip"] = clip;
		result["clip_file"] = clip_file;
		if (from_model) {
			const String model_file = ProjectSettings::get_singleton()->globalize_path(model);
			result["model_file"] = model_file;
			Dictionary clip_entry;
			clip_entry["id"] = clip_file;
			clip_entry["como"] = name;
			clip_entry["laco"] = loop;
			Dictionary arguments;
			arguments["arquivo"] = model_file;
			arguments["clipes"] = Array{ clip_entry };
			Dictionary fornalha;
			fornalha["tool"] = "apply_motion";
			fornalha["arguments"] = arguments;
			fornalha["then"] = "The Fornalha checks the animation (check_motion), fixes what it can and saves it in the model; the editor reimports the model by itself, and the animation is then in its AnimationPlayer with this name. show_motion shows it.";
			result["fornalha"] = fornalha;
		}
#else
		return _error("This editor was built without glTF, so it can't write clips.");
#endif
	}
	result["see"] = "take_screenshot with character and animation shows the pose at chosen seconds.";
	return EretheaMcpToolResult::object(result);
}

bool AnimationPose::setup(const Variant &p_character, const Variant &p_animation, String &r_error) {
	Character character;
	if (!_find_character(p_character, character, r_error)) {
		return false;
	}
	const String name = _text(p_animation);
	if (name.is_empty()) {
		r_error = "\"animation\" must be the name of an animation of the character, or an animation file (.tres, .res).";
		return false;
	}
	Ref<Animation> found;
	const String extension = name.get_extension().to_lower();
	if (name.begins_with("res://") || name.begins_with("uid://") || extension == "tres" || extension == "res") {
		String path;
		if (!EretheaMcpSceneTools::project_path(name, path, r_error)) {
			return false;
		}
		found = ResourceLoader::load(path);
		if (found.is_null()) {
			r_error = vformat("%s isn't an animation.", path);
			return false;
		}
	} else {
		if (!character.player) {
			r_error = vformat("%s has no AnimationPlayer. Pass the animation's file instead.", character.node->get_name());
			return false;
		}
		if (!character.player->has_animation(name)) {
			LocalVector<StringName> names;
			character.player->get_animation_list(&names);
			PackedStringArray list;
			for (const StringName &other : names) {
				list.push_back(other);
			}
			r_error = vformat("%s has no animation \"%s\". Its animations: %s.", character.node->get_name(), name, list.is_empty() ? String("none") : String(", ").join(list));
			return false;
		}
		found = character.player->get_animation(name);
	}

	Skeleton3D *skeleton_node = character.skeleton;
	track_bones.clear();
	bool any = false;
	for (int i = 0; i < found->get_track_count(); i++) {
		const Animation::TrackType type = found->track_get_type(i);
		int bone = -1;
		if (type == Animation::TYPE_POSITION_3D || type == Animation::TYPE_ROTATION_3D || type == Animation::TYPE_SCALE_3D) {
			bone = skeleton_node->find_bone(found->track_get_path(i).get_concatenated_subnames());
		}
		track_bones.push_back(bone);
		any = any || bone >= 0;
	}
	if (!any) {
		r_error = vformat("The animation moves none of the bones of %s.", skeleton_node->get_name());
		return false;
	}
	restore();
	saved.resize(skeleton_node->get_bone_count());
	for (int i = 0; i < skeleton_node->get_bone_count(); i++) {
		saved[i] = { skeleton_node->get_bone_pose_position(i), skeleton_node->get_bone_pose_rotation(i), skeleton_node->get_bone_pose_scale(i) };
	}
	skeleton = skeleton_node->get_instance_id();
	animation = found;
	description = vformat("%s of %s", name.get_file(), character.node->get_name());

	const Basis to_world = skeleton_node->get_global_transform().basis;
	front = to_world.xform(character.axes.get_column(2)).normalized();
	left = to_world.xform(character.axes.get_column(0)).normalized();
	up = to_world.xform(character.axes.get_column(1)).normalized();
	return true;
}

void AnimationPose::frame(const LocalVector<double> &p_times) {
	Skeleton3D *skeleton_node = ObjectDB::get_instance<Skeleton3D>(skeleton);
	if (!skeleton_node) {
		return;
	}
	// Every bone in every pose that will be shown, from three-quarters of the
	// character's front.
	AABB box;
	bool first = true;
	const Transform3D to_world = skeleton_node->get_global_transform();
	for (double time : p_times) {
		apply(time);
		for (int i = 0; i < skeleton_node->get_bone_count(); i++) {
			const Vector3 point = to_world.xform(skeleton_node->get_bone_global_pose(i).origin);
			if (first) {
				box = AABB(point, Vector3());
				first = false;
			} else {
				box.expand_to(point);
			}
		}
	}
	_put_back();
	const real_t size = MAX(box.get_longest_axis_size(), (real_t)0.1);
	framing_target = box.get_center();
	framing_position = framing_target + (front + left * 0.6 + up * 0.25).normalized() * size;
}

double AnimationPose::get_length() const {
	return animation.is_valid() ? animation->get_length() : 0.0;
}

void AnimationPose::apply(double p_time) {
	Skeleton3D *skeleton_node = ObjectDB::get_instance<Skeleton3D>(skeleton);
	if (!skeleton_node || animation.is_null()) {
		return;
	}
	for (uint32_t i = 0; i < track_bones.size(); i++) {
		const int bone = track_bones[i];
		if (bone < 0 || bone >= skeleton_node->get_bone_count()) {
			continue;
		}
		switch (animation->track_get_type(i)) {
			case Animation::TYPE_POSITION_3D: {
				Vector3 position;
				if (animation->try_position_track_interpolate(i, p_time, &position) == OK) {
					skeleton_node->set_bone_pose_position(bone, position);
				}
			} break;
			case Animation::TYPE_ROTATION_3D: {
				Quaternion rotation;
				if (animation->try_rotation_track_interpolate(i, p_time, &rotation) == OK) {
					skeleton_node->set_bone_pose_rotation(bone, rotation);
				}
			} break;
			case Animation::TYPE_SCALE_3D: {
				Vector3 scale;
				if (animation->try_scale_track_interpolate(i, p_time, &scale) == OK) {
					skeleton_node->set_bone_pose_scale(bone, scale);
				}
			} break;
			default:
				break;
		}
	}
}

void AnimationPose::_put_back() {
	Skeleton3D *skeleton_node = ObjectDB::get_instance<Skeleton3D>(skeleton);
	if (skeleton_node) {
		for (uint32_t i = 0; i < saved.size() && int(i) < skeleton_node->get_bone_count(); i++) {
			skeleton_node->set_bone_pose_position(i, saved[i].position);
			skeleton_node->set_bone_pose_rotation(i, saved[i].rotation);
			skeleton_node->set_bone_pose_scale(i, saved[i].scale);
		}
	}
}

void AnimationPose::restore() {
	_put_back();
	skeleton = ObjectID();
}

} // namespace EretheaMcpAnimationTools

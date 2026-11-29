/**************************************************************************/
/*  erethea_mcp_plugin.cpp                                                */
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

#include "erethea_mcp_plugin.h"

#include "../erethea_mcp_values.h"
#include "erethea_mcp_animation_tools.h"
#include "erethea_mcp_file_tools.h"
#include "erethea_mcp_scene_check.h"
#include "erethea_mcp_scene_tools.h"
#include "erethea_mcp_script_runner.h"

#include "core/config/project_settings.h"
#include "core/crypto/crypto_core.h"
#include "core/debugger/debugger_marshalls.h"
#include "core/debugger/remote_debugger.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "core/version.h"
#include "editor/debugger/editor_debugger_node.h"
#include "editor/debugger/script_editor_debugger.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/run/editor_run_bar.h"
#include "editor/scene/3d/node_3d_editor_plugin.h"
#include "editor/scene/3d/node_3d_editor_viewport.h"
#include "editor/settings/editor_settings.h"
#include "main/main.h"
#include "scene/main/viewport.h"
#include "servers/display/display_server.h"

#include "modules/modules_enabled.gen.h" // For erethea_export_checks, erethea_fornalha and erethea_agent_test.
#ifdef MODULE_ERETHEA_EXPORT_CHECKS_ENABLED
#include "editor/export/editor_export.h"

#include "modules/erethea_export_checks/erethea_export_checks.h"
#endif
#ifdef MODULE_ERETHEA_FORNALHA_ENABLED
#include "modules/erethea_fornalha/erethea_fornalha_import.h"
#endif

static const char *INSTRUCTIONS = "Erethea Engine editor (a fork of Godot 4). These tools act on the project open in this editor. "
								  "Usual flow: get_editor_state, then open_scene or create_scene, get_scene_tree, create_node and set_node_properties, "
								  "write_script and attach_script, save_scene, run_game, get_errors and take_screenshot, stop_game; check_export before exporting. "
								  "create_animation makes a character's animation from key poses, and take_screenshot with character and animation shows it. "
								  "list_files, read_file and edit_file read the project's files and change scripts and other text files. "
								  "In projects made with Fornalha, build_fornalha_scenes builds the game's scenes from game.project.json, "
								  "and check_scene measures a scene against the Fornalha's contract (characters, animations, bones, objects, ground). "
								  "Node paths are relative to the root of the scene being edited, which is \".\". "
#ifdef MODULE_ERETHEA_AGENT_TEST_ENABLED
								  "run_test plays the game for some seconds while pressing its controls, and reports its errors, frame rate and how far the player went. "
#endif
								  "Scene changes are undoable in the editor (Ctrl+Z), and the person can see them as you make them.";

struct EretheaMcpToolSpec {
	const char *name;
	const char *title;
	bool read_only;
	bool destructive;
	const char *description;
	const char *schema;
};

static const EretheaMcpToolSpec TOOL_SPECS[] = {
	{ "get_editor_state", "Editor state", true, false,
			"Shows what the Erethea editor has open: the project, the open scenes, the scene being edited (the one the other tools act on), whether the game is running, and whether the editor is importing files (most tools then answer that it's busy, to try again in a few seconds).",
			R"({"type": "object", "properties": {}})" },
	{ "get_scene_tree", "Scene tree", true, false,
			"Lists the nodes of the scene being edited: name, type, path, script and instanced scene. Paths are relative to the scene's root, which is \".\". Animation players list their animations and skeletons their bones. With include_instances, it also lists the nodes inside instanced scenes and 3D models, marked in_instance: they can be read with get_node_properties but not changed, such as a character's Skeleton3D and AnimationPlayer.",
			R"({"type": "object", "properties": {"max_depth": {"type": "integer", "minimum": 1, "description": "How many levels to list (default 12)."}, "include_instances": {"type": "boolean", "description": "Also list the nodes inside instanced scenes and models (default false)."}}})" },
	{ "get_node_properties", "Node properties", true, false,
			"Reads a node's properties: the ones you name, or all that the Inspector shows. It also reads the nodes inside instanced scenes and models that get_scene_tree lists with include_instances. Vectors, colors and transforms come as Godot literals such as \"Vector3(0, 1, 0)\", which set_node_properties accepts back; resources come as their path, or as {\"type\": ...} when they live in the scene.",
			R"({"type": "object", "properties": {"node": {"type": "string", "description": "Node path from get_scene_tree; \".\" is the root."}, "properties": {"type": "array", "items": {"type": "string"}, "description": "Property names, such as [\"position\", \"mesh\"]. Leave out for all."}}, "required": ["node"]})" },
	{ "list_files", "List files", true, false,
			"Lists the project's files, with their resource type, such as scenes, scripts, models and game.project.json. Hidden folders and the editor's own files are left out.",
			R"({"type": "object", "properties": {"folder": {"type": "string", "description": "Folder to list (default \"res://\")."}, "pattern": {"type": "string", "description": "Only file names that match, such as \"*.gd\" or \"boss*\" (default all)."}, "recursive": {"type": "boolean", "description": "Also list the subfolders' files (default true)."}}})" },
	{ "read_file", "Read file", true, false,
			"Reads a text file of the project, such as a script, a scene (.tscn), game.project.json or a shader, a part at a time for long files.",
			R"({"type": "object", "properties": {"path": {"type": "string", "description": "Such as \"res://scripts/enemy.gd\"."}, "from_line": {"type": "integer", "minimum": 1, "description": "First line (default 1)."}, "max_lines": {"type": "integer", "minimum": 1, "maximum": 2000, "description": "How many lines (default 400)."}}, "required": ["path"]})" },
	{ "open_scene", "Open scene", false, false,
			"Opens a scene file (.tscn or .scn) in the editor, or switches to it if it's open, and makes it the scene being edited.",
			R"({"type": "object", "properties": {"path": {"type": "string", "description": "Such as \"res://levels/forest.tscn\"."}}, "required": ["path"]})" },
	{ "create_scene", "Create scene", false, false,
			"Creates a scene file with a single root node, saves it and opens it. Fails if the file exists.",
			R"({"type": "object", "properties": {"path": {"type": "string", "description": "The new file, such as \"res://levels/forest.tscn\"."}, "root_type": {"type": "string", "description": "Class of the root node (default \"Node3D\"), or a script's class_name."}, "root_name": {"type": "string", "description": "Name of the root node (default: from the file name)."}}, "required": ["path"]})" },
	{ "create_node", "Create node", false, false,
			"Adds a node to the scene being edited: a new node of a class (type, such as \"MeshInstance3D\") or an instance of a scene (scene, such as \"res://characters/player.tscn\", or a 3D model such as \"res://items/chest.glb\", .gltf or .fbx), and can set its properties at once. One undoable action.",
			R"({"type": "object", "properties": {"parent": {"type": "string", "description": "Path of the parent (default \".\", the root)."}, "type": {"type": "string", "description": "Node class or script class_name."}, "scene": {"type": "string", "description": "Scene (.tscn, .scn) or 3D model (.glb, .gltf, .fbx) to instance, instead of a type."}, "name": {"type": "string", "description": "Node name, made unique among its siblings."}, "properties": {"type": "object", "description": "Properties to set, as in set_node_properties."}}})" },
	{ "set_node_properties", "Set node properties", false, false,
			"Sets properties of a node in the scene being edited, in one undoable action, and returns the new values. Values: numbers, booleans and strings; vectors as [x, y, z] or \"Vector3(x, y, z)\"; colors as \"#ff8800\", [r, g, b, a] or \"Color(r, g, b, a)\"; enums as a number or a name; a resource as a path (\"res://materials/grass.tres\"), or a new one as {\"type\": \"BoxMesh\", \"properties\": {\"size\": [2, 1, 1]}}; other types as Godot literals, such as \"Transform3D(...)\".",
			R"({"type": "object", "properties": {"node": {"type": "string", "description": "Node path; \".\" is the root."}, "properties": {"type": "object", "description": "Property names and values, such as {\"position\": [0, 1, 0], \"visible\": true}."}}, "required": ["node", "properties"]})" },
	{ "delete_node", "Delete node", false, true,
			"Removes a node and its children from the scene being edited. Undoable.",
			R"({"type": "object", "properties": {"node": {"type": "string", "description": "Node path."}}, "required": ["node"]})" },
	{ "write_script", "Write script", false, true,
			"Writes a script file (GDScript .gd, or another script language of the project), creating or replacing it, and checks it: the result lists errors and warnings with their line. The file is written even with errors, so that another write_script can fix them.",
			R"({"type": "object", "properties": {"path": {"type": "string", "description": "Such as \"res://scripts/enemy.gd\"."}, "source": {"type": "string", "description": "The whole code of the script."}}, "required": ["path", "source"]})" },
	{ "edit_file", "Edit file", false, true,
			"Changes part of a script or another text file (such as game.project.json): replaces old_text, copied exactly from read_file, with new_text. Scripts are checked as with write_script. With an empty old_text, creates a file that doesn't exist. Scenes and resources are changed with the scene tools instead.",
			R"({"type": "object", "properties": {"path": {"type": "string", "description": "Such as \"res://scripts/enemy.gd\"."}, "old_text": {"type": "string", "description": "Text to replace; it must be in the file exactly once, unless replace_all."}, "new_text": {"type": "string", "description": "The text to put in its place."}, "replace_all": {"type": "boolean", "description": "Replace every occurrence of old_text (default false)."}}, "required": ["path", "new_text"]})" },
	{ "attach_script", "Attach script", false, false,
			"Attaches a script file to a node of the scene being edited, replacing its script. Undoable.",
			R"({"type": "object", "properties": {"node": {"type": "string", "description": "Node path."}, "path": {"type": "string", "description": "Script file, such as \"res://scripts/enemy.gd\"."}}, "required": ["node", "path"]})" },
	{ "save_scene", "Save scene", false, false,
			"Saves the scene being edited to its file, or to another file with path.",
			R"({"type": "object", "properties": {"path": {"type": "string", "description": "Save as this file instead (.tscn or .scn)."}}})" },
	{ "run_game", "Run game", false, false,
			"Runs the game from the editor, as its Run buttons do, and returns at once. Then get_errors reads what it prints, take_screenshot shows it and stop_game stops it. The editor saves the open scenes first, as its settings ask by default.",
			R"({"type": "object", "properties": {"scene": {"type": "string", "description": "\"main\" for the project's main scene (default), \"current\" for the scene being edited, or a scene path."}, "headless": {"type": "boolean", "description": "Without a window and without drawing, for tests. Screenshots of the game then fail."}, "arguments": {"type": "array", "items": {"type": "string"}, "description": "More command line arguments for the game."}}})" },
	{ "stop_game", "Stop game", false, false,
			"Stops the game started from the editor.",
			R"({"type": "object", "properties": {}})" },
	{ "get_errors", "Errors and output", true, false,
			"Reads the errors and warnings of the editor and of the game run from it, oldest first, with their file and line when known. Pass the returned next as since to get only newer ones. With include_output, also returns what the game prints.",
			R"({"type": "object", "properties": {"since": {"type": "integer", "description": "Only entries after this id, such as the next of an earlier call."}, "include_output": {"type": "boolean", "description": "Also the game's prints (default false)."}, "limit": {"type": "integer", "minimum": 1, "description": "At most this many entries, the newest (default 100)."}}})" },
	{ "take_screenshot", "Screenshot", true, false,
			"Takes a screenshot as a PNG image: of the running game (target \"game\", the default while it runs), of the whole editor window (\"editor\"), or of the editor's 3D or 2D view (\"3d\", \"2d\", which switch the editor to that view). For the 3D view, camera_position and camera_target move its camera first, to look at something up close, such as a character's hair; the view stays there. With character and animation, the 3D view shows that character in the animation's pose at each of the given seconds, one image each (by default framed three-quarters from its front), and its pose is put back afterwards: to look at an animation made with create_animation before using it. save_to also writes each image to a PNG file of the project, at full size, for tools that read files, such as the Fornalha's check_style and compare_reference.",
			R"({"type": "object", "properties": {"target": {"type": "string", "enum": ["game", "editor", "3d", "2d"]}, "max_size": {"type": "integer", "minimum": 64, "maximum": 4096, "description": "Largest side in pixels (default 1280, or 640 with several seconds)."}, "camera_position": {"description": "Where the 3D view's camera goes, as [x, y, z] or \"Vector3(x, y, z)\" in meters (default: where it is). Implies target \"3d\"."}, "camera_target": {"description": "The point it looks at, as [x, y, z] or \"Vector3(x, y, z)\" (default: the point the view orbits). Implies target \"3d\"."}, "character": {"type": "string", "description": "Path of a character of the scene being edited, for animation."}, "animation": {"type": "string", "description": "Name of an animation of the character's AnimationPlayer, or an animation file (.tres, .res) such as the one create_animation writes. Implies target \"3d\"."}, "times": {"type": "array", "items": {"type": "number"}, "maxItems": 8, "description": "Seconds of the animation to show (default: 4, from its start to its end)."}, "save_to": {"type": "string", "description": "A .png file of the project to save the screenshot to, such as \"res://.erethea/capturas/vista.png\" (a folder starting with a dot isn't imported). With several seconds, each image gets the second in its name: vista_1.5s.png."}}})" },
	{ "run_script", "Run GDScript", false, true,
			"Runs GDScript with the editor's full access, as one undoable action (Ctrl+Z undoes it all). Three forms: plain lines of code (no extends), run as a function where scene is the scene being edited and return sends a value back; an EditorScript (extends EditorScript, with func _run(); get_scene() is the scene being edited); or a script that extends SceneTree with _init(), made for --script, such as the Fornalha's montar.gd, which runs in a separate headless process as on the command line (up to 55 seconds). Returns what it printed, its errors with their line, the returned value, and what it changed: files created, modified or deleted, and nodes added, removed, moved or changed in the scene being edited. Nodes it adds without an owner get the scene as owner, so they're saved. The undo covers the scene's nodes and the project's scenes, resources, scripts and text files up to 8 MB (other files it changes are listed as not undoable); changes made inside a resource that a node keeps aren't undone. Open scenes whose file it wrote are reloaded, unless they have unsaved changes. Code in the editor runs on its main thread: a script that never ends freezes the editor.",
			R"({"type": "object", "properties": {"source": {"type": "string", "description": "The code: plain lines, an EditorScript or a SceneTree script."}, "path": {"type": "string", "description": "Or a .gd file of the project to run, such as \"res://Scripts/fornalha/montar.gd\"."}}})" },
	{ "undo", "Undo", false, false,
			"Undoes the editor's last action, as Ctrl+Z does: the newest of the scene being edited and of the whole editor (such as the files that run_script wrote). Returns its name. The changes of the MCP tools are named \"MCP: ...\".",
			R"({"type": "object", "properties": {}})" },
	{ "redo", "Redo", false, false,
			"Does again the action that undo undid, as Ctrl+Shift+Z does, and returns its name.",
			R"({"type": "object", "properties": {}})" },
	{ "create_animation", "Create animation", false, false,
			"Makes an animation for a character's skeleton from a few key poses, moving smoothly between them, as an animator does: you say where the bones are at some seconds. Directions and turns are in the character's own axes: x to its left, y up, z to its front, in meters and degrees. For each bone of a key: point [x, y, z] aims the bone (from it toward its child: the upper arm toward the elbow) in that direction, with an optional twist in degrees around it; or rotate [x, y, z] turns it from its rest pose (degrees around the character's x, then y, then z), on top of what its parent does; move [x, y, z] shifts it from its rest place (the hips, to crouch or bob); rest puts it back. What a key leaves out of a bone it names is at rest at that time; a bone keeps its pose before its first key and after its last; bones that no key names stay at rest. A loop ends as it starts. Saves the animation to a .tres file (by default next to the character's model, in animations/) and adds it to the character's AnimationPlayer when the scene can change it (undoable). For a character from a model file, such as a Fornalha character (.glb), it also writes a clip (.glb) and returns the Fornalha's apply_motion call that checks the animation, fixes it and puts it in the model. take_screenshot with character and animation shows the poses. Bone names: get_scene_tree with include_instances lists them under the Skeleton3D.",
			R"({"type": "object", "properties": {"character": {"type": "string", "description": "Path of the character in the scene being edited (the node of its model, or any node with its Skeleton3D inside)."}, "name": {"type": "string", "description": "The animation's name, such as \"acenar\" (in Fornalha projects, a verb in Portuguese)."}, "seconds": {"type": "number", "minimum": 0.1, "maximum": 60, "description": "Its length."}, "loop": {"type": "boolean", "description": "Whether it repeats, as a walk does (default false)."}, "keys": {"type": "array", "description": "Key poses: objects with time (second) and bones, {\"bone name\": {\"point\": [x, y, z], \"twist\": degrees} or {\"rotate\": [x, y, z]} and/or {\"move\": [x, y, z]}, or {\"rest\": true}}.", "items": {"type": "object", "properties": {"time": {"type": "number"}, "bones": {"type": "object"}}, "required": ["time", "bones"]}}, "file": {"type": "string", "description": "Where to save it (.tres or .res; default next to the character's model or scene, in animations/)."}, "clip": {"type": "boolean", "description": "Also write a glTF clip (.glb) with the character's bones, for the Fornalha's apply_motion and model programs (default true for characters from a model file)."}}, "required": ["character", "name", "seconds", "keys"]})" },
	{ "rescan_files", "Rescan files", false, false,
			"Makes the editor look for files added or changed outside it, such as assets from Fornalha, and import them.",
			R"({"type": "object", "properties": {}})" },
	{ "check_scene", "Check the scene", true, false,
			"Checks a whole scene against the Fornalha's contract (res://ai/contrato_da_engine.json, its conferencia_da_cena), inside its instanced scenes too: each character made in the Fornalha is there with its model (personagens_presentes), its AnimationPlayer has the animations the game needs with these names (animacoes_ligadas), its skeleton has the contract's bones, five fingers per hand where the contract asks, and its animations move only bones it has (esqueleto_bate), the objects made (Items/, Weapons/) are there (objetos_presentes), and the ground covers the map without holes (mapa_montado). Each criterion has ok (true or false), what was found, what's missing and next, what to do. The criteria that only a picture or a game run measures (estilo, referencia, sem_erros) have ok null and next names the call: take_screenshot with save_to, then the Fornalha's check_style or compare_reference with that file; run_test. Use it after building a scene (run_script, create_node), fix what fails and check again.",
			R"({"type": "object", "properties": {"scene": {"type": "string", "description": "The scene to check, such as \"res://principal.tscn\" (default: the scene being edited). Another scene is read from its file, without opening it."}, "contract": {"type": "string", "description": "The contract (default res://ai/contrato_da_engine.json)."}}})" },
#ifdef MODULE_ERETHEA_AGENT_TEST_ENABLED
	{ "run_test", "Test the game", false, false,
			"Plays the game in test mode for some seconds and waits for its report: errors and warnings (with the script line), frame rate (average, minimum, 1% low), drawing numbers, and the player (the first node in the \"player\" group): where it started and ended and whether it fell off the world. While it plays, it presses the controls given in inputs, or, without them, each input action of the project in turn (in projects made with Fornalha, the Fornalha's walk: forward, jump, turn, attack). Saved files are tested, so the editor saves the open scenes first, as for run_game. In a window, it also takes screenshots at the given seconds and returns the last one; without a window (headless) nothing is drawn, so there are no screenshots and no drawing numbers, and the report says so.",
			R"({"type": "object", "properties": {"scene": {"type": "string", "description": "\"main\" for the project's main scene (default), \"current\" for the scene being edited, or a scene path."}, "seconds": {"type": "number", "minimum": 0.5, "maximum": 40, "description": "How long the game plays (default 10)."}, "headless": {"type": "boolean", "description": "Without a window, drawing nothing (default true, or false when screenshots are asked for). In a window, screenshots and drawing numbers too."}, "inputs": {"type": "array", "description": "Controls to press, in order: objects with at (second), for (seconds held, default 0.1) and one of action (an input action, with optional strength 0-1), key (such as \"W\" or \"Space\"), mouse_button (\"left\", \"right\", \"middle\") or mouse_motion ([x, y] pixels over the time held).", "items": {"type": "object"}}, "screenshots": {"type": "array", "items": {"type": "number"}, "description": "Seconds at which to take screenshots, in a window."}}})" },
#endif
#ifdef MODULE_ERETHEA_EXPORT_CHECKS_ENABLED
	{ "check_export", "Check for export", true, false,
			"Checks the project before export: models with too many triangles, textures that are too big, models with the wrong scale (such as centimeters instead of meters), and, in projects made with Fornalha, assets without a license receipt or made with a model that can't be sold. Errors are what shouldn't ship; warnings are worth fixing.",
			R"({"type": "object", "properties": {"preset": {"type": "string", "description": "Name of an export preset, to check only what it exports (default: every file of the project)."}}})" },
#endif
#ifdef MODULE_ERETHEA_FORNALHA_ENABLED
	{ "build_fornalha_scenes", "Build scenes from game.project.json", false, false,
			"In a project made with Fornalha, builds the game's scenes from game.project.json and the assets: one per character (the player with its camera, enemies with their AI), one per area of the blockout (World/areas/, with its enemies), the world and res://principal.tscn. A scene changed since it was built, or made elsewhere, is kept unless force is true; then a copy of the old one goes to res://.erethea/backup/. Call rescan_files first if Fornalha just added assets.",
			R"({"type": "object", "properties": {"force": {"type": "boolean", "description": "Also replace the scenes that were kept (default false)."}}})" },
#endif
};

Vector<EretheaMcpTool> EretheaMcpPlugin::get_tools() const {
	Vector<EretheaMcpTool> tools;
	for (const EretheaMcpToolSpec &spec : TOOL_SPECS) {
		EretheaMcpTool tool;
		tool.name = spec.name;
		tool.title = spec.title;
		tool.description = spec.description;
		tool.read_only = spec.read_only;
		tool.destructive = spec.destructive;
		tool.input_schema = JSON::parse_string(spec.schema);
		tools.push_back(tool);
	}
	return tools;
}

bool EretheaMcpPlugin::call_tool(const String &p_name, const Dictionary &p_arguments, bool p_can_wait, EretheaMcpToolResult &r_result, uint64_t &r_pending_id) {
	// A client of the server, while the assistant panel follows it.
	const bool observed = !in_local_call && server_call_before.is_valid();
	if (observed) {
		server_call_before.call(p_name, p_arguments);
	}
	const bool finished = _call_tool(p_name, p_arguments, p_can_wait, r_result, r_pending_id);
	if (observed) {
		if (finished) {
			if (server_call_after.is_valid()) {
				server_call_after.call(p_name, p_arguments, r_result.to_dictionary());
			}
		} else {
			observed_calls[r_pending_id] = ObservedCall{ p_name, p_arguments };
		}
	}
	return finished;
}

// Tools that only read what an import doesn't change, or stop the game.
static bool _works_while_importing(const String &p_name) {
	return p_name == "get_editor_state" || p_name == "get_errors" || p_name == "list_files" || p_name == "read_file" || p_name == "stop_game";
}

bool EretheaMcpPlugin::_call_tool(const String &p_name, const Dictionary &p_arguments, bool p_can_wait, EretheaMcpToolResult &r_result, uint64_t &r_pending_id) {
	print_verbose(vformat("Erethea MCP: %s", p_name));
	// While the editor imports files, its progress dialog runs the main loop,
	// and the server answers from inside the import. Scenes and resources are
	// then half updated, and starting another import is an error: the client
	// is told to wait instead.
	if (EditorFileSystem::get_singleton() && EditorFileSystem::get_singleton()->is_importing() && !_works_while_importing(p_name)) {
		r_result = EretheaMcpToolResult::error("The editor is busy importing files. Try again in a few seconds: get_editor_state says \"importing\": false when it's done.");
		Dictionary busy;
		busy["busy"] = "importing";
		busy["retry_after_seconds"] = 2;
		r_result.structured = busy;
		return true;
	}
	if (p_name == "take_screenshot") {
		return _take_screenshot(p_arguments, p_can_wait, r_result, r_pending_id);
	}
	if (p_name == "run_script") {
		if (script_runner->run(p_arguments, r_result)) {
			return true;
		}
		if (!p_can_wait) {
			// Left to finish, with nobody to tell.
			r_result = EretheaMcpToolResult::error("A SceneTree script runs in a separate process, which can't be waited for in a batch. It was started; get_errors and list_files show what it did.");
			script_call_id = 0;
			return true;
		}
		script_call_id = ++last_call_id;
		r_pending_id = script_call_id;
		return false;
	}
#ifdef MODULE_ERETHEA_AGENT_TEST_ENABLED
	if (p_name == "run_test") {
		return _run_test(p_arguments, p_can_wait, r_result, r_pending_id);
	}
#endif
	if (p_name == "get_editor_state") {
		r_result = _get_editor_state();
	} else if (p_name == "get_scene_tree") {
		r_result = EretheaMcpSceneTools::get_scene_tree(p_arguments);
	} else if (p_name == "check_scene") {
		r_result = EretheaMcpSceneCheck::check_scene(p_arguments);
	} else if (p_name == "get_node_properties") {
		r_result = EretheaMcpSceneTools::get_node_properties(p_arguments);
	} else if (p_name == "open_scene") {
		r_result = EretheaMcpSceneTools::open_scene(p_arguments);
	} else if (p_name == "create_scene") {
		r_result = EretheaMcpSceneTools::create_scene(p_arguments);
	} else if (p_name == "create_node") {
		r_result = EretheaMcpSceneTools::create_node(p_arguments);
	} else if (p_name == "set_node_properties") {
		r_result = EretheaMcpSceneTools::set_node_properties(p_arguments);
	} else if (p_name == "delete_node") {
		r_result = EretheaMcpSceneTools::delete_node(p_arguments);
	} else if (p_name == "write_script") {
		r_result = EretheaMcpSceneTools::write_script(p_arguments);
	} else if (p_name == "edit_file") {
		r_result = EretheaMcpFileTools::edit_file(p_arguments);
	} else if (p_name == "read_file") {
		r_result = EretheaMcpFileTools::read_file(p_arguments);
	} else if (p_name == "list_files") {
		r_result = EretheaMcpFileTools::list_files(p_arguments);
	} else if (p_name == "attach_script") {
		r_result = EretheaMcpSceneTools::attach_script(p_arguments);
	} else if (p_name == "save_scene") {
		r_result = EretheaMcpSceneTools::save_scene(p_arguments);
	} else if (p_name == "run_game") {
		r_result = _run_game(p_arguments);
	} else if (p_name == "stop_game") {
		r_result = _stop_game();
	} else if (p_name == "undo" || p_name == "redo") {
		r_result = _undo_redo(p_name == "redo");
	} else if (p_name == "get_errors") {
		r_result = _get_errors(p_arguments);
	} else if (p_name == "rescan_files") {
		r_result = EretheaMcpSceneTools::rescan_files(p_arguments);
	} else if (p_name == "create_animation") {
		r_result = EretheaMcpAnimationTools::create_animation(p_arguments);
#ifdef MODULE_ERETHEA_EXPORT_CHECKS_ENABLED
	} else if (p_name == "check_export") {
		r_result = _check_export(p_arguments);
#endif
#ifdef MODULE_ERETHEA_FORNALHA_ENABLED
	} else if (p_name == "build_fornalha_scenes") {
		const EretheaFornalhaImport::Report report = EretheaFornalhaImport::build(p_arguments.get("force", false));
		r_result = report.error.is_empty() ? EretheaMcpToolResult::object(report.to_dictionary()) : EretheaMcpToolResult::error(report.error);
#endif
	} else {
		r_result = EretheaMcpToolResult::error(vformat("Unknown tool: %s", p_name));
	}
	return true;
}

bool EretheaMcpPlugin::call_tool_local(const String &p_name, const Dictionary &p_arguments, const Callable &p_on_finished, EretheaMcpToolResult &r_result) {
	local_client = true;
	uint64_t pending_id = 0;
	in_local_call = true;
	const bool finished = call_tool(p_name, p_arguments, true, r_result, pending_id);
	in_local_call = false;
	if (finished) {
		return true;
	}
	local_calls[pending_id] = p_on_finished;
	return false;
}

Error EretheaMcpPlugin::ensure_server(uint16_t &r_port) {
	if (!server.is_listening()) {
		int port = EDITOR_GET(SETTING_PORT);
		const String port_environment = OS::get_singleton()->get_environment(PORT_ENVIRONMENT);
		if (port_environment.is_valid_int() && port_environment.to_int() > 0 && port_environment.to_int() <= 65535) {
			port = port_environment.to_int();
		}
		const Error error = server.start(port);
		if (error != OK) {
			return error;
		}
		print_line(vformat("Erethea MCP: server listening on http://127.0.0.1:%d%s, for the assistant panel.", port, EretheaMcpServer::ENDPOINT));
		_connect_debuggers();
	}
	r_port = server.get_port();
	return OK;
}

void EretheaMcpPlugin::set_server_call_observer(const Callable &p_before, const Callable &p_after) {
	server_call_before = p_before;
	server_call_after = p_after;
	observed_calls.clear();
}

void EretheaMcpPlugin::cancel_local_calls() {
	local_calls.clear();
}

void EretheaMcpPlugin::_finish_call(uint64_t p_call_id, const EretheaMcpToolResult &p_result) {
	HashMap<uint64_t, ObservedCall>::Iterator observed = observed_calls.find(p_call_id);
	if (observed) {
		const ObservedCall call = observed->value;
		observed_calls.remove(observed);
		if (server_call_after.is_valid()) {
			server_call_after.call(call.name, call.arguments, p_result.to_dictionary());
		}
	}
	HashMap<uint64_t, Callable>::Iterator local = local_calls.find(p_call_id);
	if (local) {
		const Callable callable = local->value;
		local_calls.remove(local);
		if (callable.is_valid()) {
			callable.call_deferred(p_result.to_dictionary());
		}
		return;
	}
	server.finish_call(p_call_id, p_result);
}

void EretheaMcpPlugin::_error_handler(void *p_self, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
	// An error while logging an error must not come back here.
	static thread_local bool inside = false;
	if (inside) {
		return;
	}
	inside = true;
	EretheaMcpPlugin *self = static_cast<EretheaMcpPlugin *>(p_self);
	const char *message = (p_message && p_message[0]) ? p_message : p_error;
	self->_add_log("editor", p_type == ERR_HANDLER_WARNING ? "warning" : "error", String::utf8(message), String::utf8(p_file), p_line, String::utf8(p_function));
	inside = false;
}

void EretheaMcpPlugin::_add_log(const String &p_source, const String &p_level, const String &p_message, const String &p_file, int p_line, const String &p_function) {
	MutexLock lock(log_mutex);
	LogEntry entry;
	entry.id = ++last_log_id;
	entry.source = p_source;
	entry.level = p_level;
	entry.message = p_message;
	entry.file = p_file;
	entry.line = p_line;
	entry.function = p_function;
	log.push_back(entry);
	while (log.size() > MAX_LOG_ENTRIES) {
		log.pop_front();
	}
}

static LocalVector<ScriptEditorDebugger *> _find_debuggers() {
	LocalVector<ScriptEditorDebugger *> debuggers;
	EditorDebuggerNode *debugger_node = EditorDebuggerNode::get_singleton();
	if (!debugger_node) {
		return debuggers;
	}
	// One per game instance.
	const TypedArray<Node> found = debugger_node->find_children("*", "ScriptEditorDebugger", true, false);
	for (const Variant &node : found) {
		ScriptEditorDebugger *debugger = Object::cast_to<ScriptEditorDebugger>(node);
		if (debugger) {
			debuggers.push_back(debugger);
		}
	}
	return debuggers;
}

void EretheaMcpPlugin::_connect_debuggers() {
	const Callable callable = callable_mp(this, &EretheaMcpPlugin::_debug_data);
	for (ScriptEditorDebugger *debugger : _find_debuggers()) {
		if (!debugger->is_connected(SNAME("debug_data"), callable)) {
			debugger->connect(SNAME("debug_data"), callable);
		}
	}
}

void EretheaMcpPlugin::_debug_data(const String &p_message, const Array &p_data) {
	if (p_message == "error") {
		DebuggerMarshalls::OutputError error;
		if (!error.deserialize(p_data)) {
			return;
		}
		String file = error.source_file;
		int line = error.source_line;
		// Script errors point at the script rather than at the engine's code.
		if (!file.begins_with("res://") && !error.callstack.is_empty()) {
			file = error.callstack[0].file;
			line = error.callstack[0].line;
		}
		_add_log("game", error.warning ? "warning" : "error", error.error_descr.is_empty() ? error.error : error.error_descr, file, line, error.source_func);
	} else if (p_message == "output") {
		if (p_data.size() != 2) {
			return;
		}
		const PackedStringArray strings = p_data[0];
		const PackedInt32Array types = p_data[1];
		for (int i = 0; i < MIN(strings.size(), types.size()); i++) {
			_add_log("game", types[i] == RemoteDebugger::MESSAGE_TYPE_ERROR ? "error" : "output", strings[i]);
		}
	} else if (p_message == "game_view:get_screenshot") {
		// The answer to "scene:rq_screenshot": [id, width, height, PNG path].
		if (p_data.size() != 4) {
			return;
		}
		const int64_t request_id = p_data[0];
		const String path = p_data[3];
		for (const PendingScreenshot &shot : screenshots) {
			if (shot.target == "game" && shot.request_id == request_id) {
				const Ref<Image> image = Image::load_from_file(path);
				DirAccess::remove_absolute(path);
				_finish_screenshot(shot.call_id, image, image.is_valid() ? String() : "The game's screenshot couldn't be read.");
				return;
			}
		}
	}
}

// Resized to fit max_size, as PNG.
static Ref<Image> _screenshot_image(const Ref<Image> &p_image) {
	Ref<Image> image = p_image->duplicate();
	if (image->is_compressed()) {
		image->decompress();
	}
	image->clear_mipmaps();
	if (image->get_format() != Image::FORMAT_RGBA8 && image->get_format() != Image::FORMAT_RGB8) {
		image->convert(Image::FORMAT_RGBA8);
	}
	return image;
}

static Vector<uint8_t> _screenshot_png(const Ref<Image> &p_image, int p_max_size) {
	Ref<Image> image = _screenshot_image(p_image);
	const int largest = MAX(image->get_width(), image->get_height());
	if (largest > p_max_size) {
		const double scale = double(p_max_size) / largest;
		image->resize(MAX(1, int(image->get_width() * scale)), MAX(1, int(image->get_height() * scale)), Image::INTERPOLATE_BILINEAR);
	}
	return image->save_png_to_buffer();
}

void EretheaMcpPlugin::_finish_screenshot(uint64_t p_call_id, const Ref<Image> &p_image, const String &p_failure) {
	PendingScreenshot shot;
	for (uint32_t i = 0; i < screenshots.size(); i++) {
		if (screenshots[i].call_id == p_call_id) {
			shot = screenshots[i];
			screenshots.remove_at(i);
			break;
		}
	}
	// The character's own pose comes back, whatever happened.
	shot.pose.restore();
	if (!p_failure.is_empty() || p_image.is_null() || p_image->is_empty()) {
		_finish_call(p_call_id, EretheaMcpToolResult::error(p_failure.is_empty() ? String("Nothing was drawn to capture.") : p_failure));
		return;
	}

	const String what = shot.target == "game" ? String("game") : shot.target == "editor" ? String("editor window")
																						 : vformat("editor's %s view", shot.target.to_upper());
	Vector<Ref<Image>> images = shot.images;
	if (images.is_empty()) {
		images.push_back(p_image);
	}
	String text = vformat("Screenshot of the %s, %dx%d%s.", what, images[0]->get_width(), images[0]->get_height(), shot.camera);
	PackedStringArray seconds;
	if (!shot.pose_times.is_empty()) {
		for (double time : shot.pose_times) {
			const String second = String::num(time, 3);
			seconds.push_back(second.ends_with(".0") ? second.trim_suffix(".0") : second);
		}
		text = vformat("Screenshots of the %s%s: %s at %s s, one image each, in that order. The character's pose was put back afterwards.", what, shot.camera, shot.pose_description, String(", ").join(seconds));
	}
	if (!shot.save_to.is_empty()) {
		PackedStringArray saved;
		PackedStringArray failed;
		for (int i = 0; i < images.size(); i++) {
			const String file = images.size() > 1 && i < seconds.size() ? vformat("%s_%ss.png", shot.save_to.get_basename(), seconds[i]) : shot.save_to;
			const String absolute = ProjectSettings::get_singleton()->globalize_path(file);
			DirAccess::make_dir_recursive_absolute(absolute.get_base_dir());
			if (_screenshot_image(images[i])->save_png(absolute) == OK) {
				saved.push_back(vformat("%s (%s)", file, absolute));
			} else {
				failed.push_back(file);
			}
		}
		if (!saved.is_empty()) {
			text += vformat(" Saved at full size to %s.", String(", ").join(saved));
		}
		if (!failed.is_empty()) {
			text += vformat(" Couldn't write %s.", String(", ").join(failed));
		}
	}
	EretheaMcpToolResult result = EretheaMcpToolResult::text(text);
	for (const Ref<Image> &image : images) {
		if (image.is_valid() && !image->is_empty()) {
			const Vector<uint8_t> png = _screenshot_png(image, shot.max_size);
			result.add_image(CryptoCore::b64_encode_str(png.ptr(), png.size()));
		}
	}
	_finish_call(p_call_id, result);
}

void EretheaMcpPlugin::_process_screenshots() {
	if (screenshots.is_empty()) {
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	const bool playing = EditorRunBar::get_singleton()->is_playing();
	// _finish_screenshot() changes the list.
	const LocalVector<PendingScreenshot> current(screenshots);
	for (const PendingScreenshot &shot : current) {
		if (shot.target == "game") {
			if (!playing) {
				_finish_screenshot(shot.call_id, Ref<Image>(), "The game stopped before sending its screenshot.");
			} else if (now > shot.deadline_msec) {
				_finish_screenshot(shot.call_id, Ref<Image>(), "The game didn't send a screenshot in time. A game run with headless draws nothing.");
			}
			continue;
		}
		bool ready = false;
		for (PendingScreenshot &live : screenshots) {
			if (live.call_id == shot.call_id) {
				live.frames_left--;
				ready = live.frames_left <= 0;
			}
		}
		if (!ready) {
			continue;
		}
		Viewport *viewport = nullptr;
		if (shot.target == "editor") {
			viewport = EditorNode::get_singleton()->get_viewport();
		} else if (shot.target == "3d") {
			viewport = EditorInterface::get_singleton()->get_editor_viewport_3d(0);
		} else {
			viewport = EditorInterface::get_singleton()->get_editor_viewport_2d();
		}
		Ref<Image> image;
		if (viewport && viewport->get_texture().is_valid()) {
			image = viewport->get_texture()->get_image();
		}
		if (!shot.pose_times.is_empty() && image.is_valid() && !image->is_empty()) {
			// One image for each second of the animation, then the next pose.
			bool more = false;
			for (PendingScreenshot &live : screenshots) {
				if (live.call_id == shot.call_id) {
					live.images.push_back(image);
					if (live.images.size() < (int)live.pose_times.size()) {
						live.pose.apply(live.pose_times[live.images.size()]);
						live.frames_left = SCREENSHOT_FRAMES;
						more = true;
					}
				}
			}
			if (more) {
				continue;
			}
		}
		_finish_screenshot(shot.call_id, image, String());
	}
}

// Puts the camera of the editor's first 3D view at camera_position, looking at
// camera_target, as the view's orbit cursor stores it: the point it orbits, the
// two angles and the distance. On failure, fills r_result and returns false.
bool EretheaMcpPlugin::_move_3d_camera(const Dictionary &p_arguments, String &r_description, EretheaMcpToolResult &r_result) {
	Node3DEditor *editor_3d = Node3DEditor::get_singleton();
	Node3DEditorViewport *viewport = editor_3d ? editor_3d->get_editor_viewport(0) : nullptr;
	if (!viewport || viewport->get_controller().is_null()) {
		r_result = EretheaMcpToolResult::error("The editor has no 3D view.");
		return false;
	}
	if (viewport->get_state().has("previewing")) {
		r_result = EretheaMcpToolResult::error("The 3D view is looking through a Camera3D of the scene (its Preview button is on), so its own camera can't move. Turn the preview off, or leave out camera_position and camera_target.");
		return false;
	}
	const Ref<View3DController> controller = viewport->get_controller();
	Vector3 position = controller->to_camera_transform().origin;
	Vector3 look_at = Vector3(controller->cursor.pos_x, controller->cursor.pos_y, controller->cursor.pos_z);
	const char *names[2] = { "camera_position", "camera_target" };
	Vector3 *values[2] = { &position, &look_at };
	for (int i = 0; i < 2; i++) {
		if (!p_arguments.has(names[i])) {
			continue;
		}
		Variant value;
		String error;
		if (!EretheaMcpValues::from_json(p_arguments[names[i]], PropertyInfo(Variant::VECTOR3, names[i]), value, error)) {
			r_result = EretheaMcpToolResult::error(vformat("%s: %s", names[i], error));
			return false;
		}
		*values[i] = value;
	}
	const Vector3 offset = position - look_at;
	const real_t distance = offset.length();
	if (distance < 0.001) {
		r_result = EretheaMcpToolResult::error("camera_position and camera_target are the same point, so there's no direction to look.");
		return false;
	}
	// The controller puts the camera at the cursor, turned by -x_rot around X
	// and then -y_rot around Y, and moved back by the distance, so it sits at
	// cursor + (-sin(y) cos(x), sin(x), cos(y) cos(x)) * distance.
	const Vector3 direction = offset / distance;
	Dictionary state;
	state["position"] = look_at;
	state["x_rotation"] = Math::asin(CLAMP(direction.y, (real_t)-1.0, (real_t)1.0));
	state["y_rotation"] = Math::atan2(-direction.x, direction.z);
	state["distance"] = distance;
	viewport->set_state(state);
	// Without the smoothing that the view uses when moved by hand.
	controller->update_camera(0);
	r_description = vformat(", from %s looking at %s", EretheaMcpValues::to_json(position), EretheaMcpValues::to_json(look_at));
	return true;
}

bool EretheaMcpPlugin::_take_screenshot(const Dictionary &p_arguments, bool p_can_wait, EretheaMcpToolResult &r_result, uint64_t &r_pending_id) {
	const bool playing = EditorRunBar::get_singleton()->is_playing();
	const bool moves_camera = p_arguments.has("camera_position") || p_arguments.has("camera_target");
	const bool poses = p_arguments.has("animation");
	const String target = p_arguments.get("target", (moves_camera || poses) ? "3d" : (playing ? "game" : "editor"));
	if (target != "game" && target != "editor" && target != "3d" && target != "2d") {
		r_result = EretheaMcpToolResult::error("\"target\" must be \"game\", \"editor\", \"3d\" or \"2d\".");
		return true;
	}
	if (moves_camera && target != "3d") {
		r_result = EretheaMcpToolResult::error("camera_position and camera_target move the editor's 3D view, so they need target \"3d\". The game's camera is the game's.");
		return true;
	}
	if (poses && target != "3d") {
		r_result = EretheaMcpToolResult::error("character and animation pose a character in the editor's 3D view, so they need target \"3d\".");
		return true;
	}
	if (!p_can_wait) {
		r_result = EretheaMcpToolResult::error("take_screenshot can't run in a batch.");
		return true;
	}

	PendingScreenshot shot;
	shot.target = target;
	shot.max_size = CLAMP(int(p_arguments.get("max_size", poses ? 640 : 1280)), 64, 4096);
	if (p_arguments.has("save_to")) {
		String error;
		if (!EretheaMcpSceneTools::project_path(p_arguments["save_to"], shot.save_to, error)) {
			r_result = EretheaMcpToolResult::error(error);
			return true;
		}
		if (shot.save_to.get_extension().to_lower() != "png") {
			r_result = EretheaMcpToolResult::error("save_to must be a .png file, such as \"res://.erethea/capturas/vista.png\".");
			return true;
		}
	}
	shot.deadline_msec = OS::get_singleton()->get_ticks_msec() + SCREENSHOT_TIMEOUT_MSEC;

	if (target == "game") {
		if (!playing) {
			r_result = EretheaMcpToolResult::error("The game isn't running. Start it with run_game, or capture the editor with target \"editor\".");
			return true;
		}
		_connect_debuggers();
		ScriptEditorDebugger *session = nullptr;
		for (ScriptEditorDebugger *debugger : _find_debuggers()) {
			if (!session && debugger->is_session_active()) {
				session = debugger;
			}
		}
		if (!session) {
			r_result = EretheaMcpToolResult::error("The game hasn't connected to the editor yet. Try again in a moment.");
			return true;
		}
		// Far from the ids of the editor's own Game view, which share the message.
		shot.request_id = (int64_t(1) << 40) + (++last_screenshot_request);
		session->send_message("scene:rq_screenshot", Array{ shot.request_id });
	} else {
		if (DisplayServer::get_singleton()->get_name() == "headless") {
			r_result = EretheaMcpToolResult::error("The editor runs with --headless and draws nothing, so there's nothing to capture.");
			return true;
		}
		if (target == "3d") {
			Dictionary camera = p_arguments.duplicate();
			if (poses) {
				String error;
				if (!shot.pose.setup(p_arguments.get("character", Variant()), p_arguments["animation"], error)) {
					r_result = EretheaMcpToolResult::error(error);
					return true;
				}
				const double length = shot.pose.get_length();
				const Variant times = p_arguments.get("times", Variant());
				if (times.get_type() == Variant::ARRAY && !Array(times).is_empty()) {
					if (Array(times).size() > MAX_POSE_SCREENSHOTS) {
						r_result = EretheaMcpToolResult::error(vformat("At most %d seconds in times.", MAX_POSE_SCREENSHOTS));
						return true;
					}
					for (const Variant &time : Array(times)) {
						if (time.get_type() != Variant::INT && time.get_type() != Variant::FLOAT) {
							r_result = EretheaMcpToolResult::error("\"times\" must be a list of seconds.");
							return true;
						}
						shot.pose_times.push_back(CLAMP(double(time), 0.0, length));
					}
				} else if (times.get_type() != Variant::NIL) {
					r_result = EretheaMcpToolResult::error("\"times\" must be a list of seconds.");
					return true;
				} else {
					for (int i = 0; i < 4; i++) {
						shot.pose_times.push_back(length * i / 3.0);
					}
				}
				shot.pose_description = shot.pose.get_description();
				if (!moves_camera) {
					shot.pose.frame(shot.pose_times);
					camera["camera_position"] = EretheaMcpValues::to_json(shot.pose.get_framing_position());
					camera["camera_target"] = EretheaMcpValues::to_json(shot.pose.get_framing_target());
				}
			}
			if ((moves_camera || poses) && !_move_3d_camera(camera, shot.camera, r_result)) {
				shot.pose.restore();
				return true;
			}
			if (poses) {
				shot.pose.apply(shot.pose_times[0]);
			}
			EditorInterface::get_singleton()->set_main_screen_editor("3D");
		} else if (target == "2d") {
			EditorInterface::get_singleton()->set_main_screen_editor("2D");
		}
		shot.frames_left = SCREENSHOT_FRAMES;
	}

	shot.call_id = ++last_call_id;
	screenshots.push_back(shot);
	r_pending_id = shot.call_id;
	return false;
}

void EretheaMcpPlugin::_process_tests() {
	if (tests.is_empty()) {
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	// _finish_test() changes the list.
	const LocalVector<PendingTest> current(tests);
	for (const PendingTest &test : current) {
		const bool running = OS::get_singleton()->is_process_running(test.pid);
		if (running && now <= test.deadline_msec) {
			continue;
		}
		if (running) {
			OS::get_singleton()->kill(test.pid);
		}
		_finish_test(test, running);
	}
}

void EretheaMcpPlugin::_finish_test(const PendingTest &p_test, bool p_timed_out) {
	for (uint32_t i = 0; i < tests.size(); i++) {
		if (tests[i].call_id == p_test.call_id) {
			tests.remove_at(i);
			break;
		}
	}
	const String text = FileAccess::get_file_as_string(p_test.folder.path_join("report.json"));
	Ref<JSON> json;
	json.instantiate();
	if (text.is_empty() || json->parse(text) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		const String why = p_timed_out ? String("It was still running at the time limit and was stopped.") : vformat("It exited with code %d before writing it; it may have crashed. get_errors or a run_game may show why.", OS::get_singleton()->get_process_exit_code(p_test.pid));
		_finish_call(p_test.call_id, EretheaMcpToolResult::error("The game didn't write its test report. " + why));
		return;
	}
	Dictionary report = json->get_data();
	if (p_timed_out) {
		report["stopped_by_editor"] = true;
	}
	report["report_file"] = p_test.folder.path_join("report.json");
	if (p_test.headless) {
		report["note"] = "Played without a window (headless), so nothing was drawn: there are no screenshots and no drawing numbers. To see the game, pass screenshots with the seconds to capture (and headless false).";
	}
	EretheaMcpToolResult result = EretheaMcpToolResult::object(report);
	// The last screenshot, for the agent to see the game.
	const Array screenshot_files = report.get("screenshots", Array());
	if (!screenshot_files.is_empty()) {
		Ref<Image> image;
		image.instantiate();
		if (image->load(screenshot_files[screenshot_files.size() - 1]) == OK) {
			const int largest = MAX(image->get_width(), image->get_height());
			if (largest > 1280) {
				image->resize(image->get_width() * 1280 / largest, image->get_height() * 1280 / largest, Image::INTERPOLATE_LANCZOS);
			}
			const Vector<uint8_t> png = image->save_png_to_buffer();
			result.add_image(CryptoCore::b64_encode_str(png.ptr(), png.size()));
		}
	}
	_finish_call(p_test.call_id, result);
}

bool EretheaMcpPlugin::_run_test(const Dictionary &p_arguments, bool p_can_wait, EretheaMcpToolResult &r_result, uint64_t &r_pending_id) {
	if (!p_can_wait) {
		r_result = EretheaMcpToolResult::error("run_test can't run in a batch.");
		return true;
	}
	if (!tests.is_empty()) {
		r_result = EretheaMcpToolResult::error("A test is already running. Wait for its report.");
		return true;
	}

	String scene_path;
	const String scene = p_arguments.get("scene", "main");
	if (scene == "main") {
		scene_path = GLOBAL_GET("application/run/main_scene");
		if (scene_path.is_empty()) {
			r_result = EretheaMcpToolResult::error("The project has no main scene. Pass scene \"current\" or a scene path, or set application/run/main_scene.");
			return true;
		}
	} else if (scene == "current") {
		Node *root = EditorNode::get_singleton()->get_edited_scene();
		if (!root || root->get_scene_file_path().is_empty()) {
			r_result = EretheaMcpToolResult::error("No saved scene is being edited. Save it with save_scene, or pass a scene path.");
			return true;
		}
		scene_path = root->get_scene_file_path();
	} else {
		String error;
		if (!EretheaMcpSceneTools::project_path(scene, scene_path, error)) {
			r_result = EretheaMcpToolResult::error(error);
			return true;
		}
		if (!FileAccess::exists(scene_path)) {
			r_result = EretheaMcpToolResult::error(vformat("%s doesn't exist.", scene_path));
			return true;
		}
	}

	const double seconds = CLAMP(double(p_arguments.get("seconds", 10.0)), 0.5, double(TEST_MAX_SECONDS));
	PendingTest test;
	test.folder = OS::get_singleton()->get_user_data_dir().path_join("erethea_agent_test").path_join(Time::get_singleton()->get_datetime_string_from_system().replace(":", "-").replace("T", "_"));
	DirAccess::make_dir_recursive_absolute(test.folder);
	DirAccess::remove_absolute(test.folder.path_join("report.json"));

	List<String> arguments;
	arguments.push_back("--path");
	arguments.push_back(ProjectSettings::get_singleton()->get_resource_path());
	arguments.push_back(scene_path);
	arguments.push_back("--audio-driver");
	arguments.push_back("Dummy");
	const Variant inputs = p_arguments.get("inputs", Variant());
	const Variant screenshot_times = p_arguments.get("screenshots", Variant());
	// Screenshots need a window, so asking for them asks for one.
	const bool wants_screenshots = screenshot_times.get_type() == Variant::ARRAY && !Array(screenshot_times).is_empty();
	test.headless = bool(p_arguments.get("headless", !wants_screenshots));
	if (test.headless) {
		arguments.push_back("--headless");
	}
	arguments.push_back("--agent-test=" + test.folder);
	arguments.push_back("--agent-test-seconds=" + rtos(seconds));

	if (inputs.get_type() != Variant::NIL || screenshot_times.get_type() != Variant::NIL) {
		if ((inputs.get_type() != Variant::NIL && inputs.get_type() != Variant::ARRAY) || (screenshot_times.get_type() != Variant::NIL && screenshot_times.get_type() != Variant::ARRAY)) {
			r_result = EretheaMcpToolResult::error("inputs and screenshots must be lists.");
			return true;
		}
		Dictionary script;
		script["steps"] = inputs.get_type() == Variant::ARRAY ? inputs : Variant(Array());
		if (screenshot_times.get_type() == Variant::ARRAY) {
			script["screenshots"] = screenshot_times;
		}
		const String inputs_file = test.folder.path_join("inputs.json");
		Ref<FileAccess> file = FileAccess::open(inputs_file, FileAccess::WRITE);
		if (file.is_null()) {
			r_result = EretheaMcpToolResult::error(vformat("Couldn't write %s.", inputs_file));
			return true;
		}
		file->store_string(JSON::stringify(script));
		file.unref();
		arguments.push_back("--agent-test-inputs=" + inputs_file);
	}

	// The test plays the files, so they have to be saved, as the Run buttons do.
	if (EDITOR_GET("run/auto_save/save_before_running")) {
		EditorInterface::get_singleton()->save_all_scenes();
	}
	if (OS::get_singleton()->create_process(OS::get_singleton()->get_executable_path(), arguments, &test.pid) != OK) {
		r_result = EretheaMcpToolResult::error("The game didn't start.");
		return true;
	}
	// The server gives up on a call after a minute.
	test.deadline_msec = OS::get_singleton()->get_ticks_msec() + TEST_DEADLINE_MSEC;
	test.call_id = ++last_call_id;
	tests.push_back(test);
	r_pending_id = test.call_id;
	return false;
}

EretheaMcpToolResult EretheaMcpPlugin::_get_editor_state() {
	EditorInterface *editor = EditorInterface::get_singleton();
	EditorRunBar *run_bar = EditorRunBar::get_singleton();
	Node *root = EditorNode::get_singleton()->get_edited_scene();

	Dictionary state;
	state["engine"] = "Erethea Engine";
	state["version"] = GODOT_VERSION_FULL_BUILD;
	state["project_name"] = GLOBAL_GET("application/config/name");
	state["project_path"] = ProjectSettings::get_singleton()->get_resource_path();
	state["main_scene"] = GLOBAL_GET("application/run/main_scene");
	state["renderer"] = GLOBAL_GET("rendering/renderer/rendering_method");
	state["open_scenes"] = EretheaMcpValues::to_json(editor->get_open_scenes());
	state["unsaved_scenes"] = EretheaMcpValues::to_json(editor->get_unsaved_scenes());
	state["edited_scene"] = root ? Variant(root->get_scene_file_path()) : Variant();
	state["playing"] = run_bar->is_playing();
	state["playing_scene"] = run_bar->is_playing() ? Variant(run_bar->get_playing_scene()) : Variant();
	state["headless"] = DisplayServer::get_singleton()->get_name() == "headless";
	state["scanning"] = EditorFileSystem::get_singleton()->is_scanning();
	state["importing"] = EditorFileSystem::get_singleton()->is_importing();
	return EretheaMcpToolResult::object(state);
}

EretheaMcpToolResult EretheaMcpPlugin::_run_game(const Dictionary &p_arguments) {
	EditorRunBar *run_bar = EditorRunBar::get_singleton();
	Vector<String> run_arguments;
	if (bool(p_arguments.get("headless", false))) {
		run_arguments.push_back("--headless");
	}
	const Variant extra = p_arguments.get("arguments", Array());
	if (extra.get_type() == Variant::ARRAY) {
		for (const Variant &argument : Array(extra)) {
			run_arguments.push_back(String(argument));
		}
	}

	const uint64_t log_since = last_log_id;
	const String scene = p_arguments.get("scene", "main");
	if (scene == "main") {
		if (String(GLOBAL_GET("application/run/main_scene")).is_empty()) {
			return EretheaMcpToolResult::error("The project has no main scene. Pass scene \"current\" or a scene path, or set application/run/main_scene.");
		}
		run_bar->play_main_scene(false, run_arguments);
	} else if (scene == "current") {
		Node *root = EditorNode::get_singleton()->get_edited_scene();
		if (!root || root->get_scene_file_path().is_empty()) {
			return EretheaMcpToolResult::error("No saved scene is being edited. Save it with save_scene, or pass a scene path.");
		}
		run_bar->play_current_scene(false, run_arguments);
	} else {
		String path;
		String error;
		if (!EretheaMcpSceneTools::project_path(scene, path, error)) {
			return EretheaMcpToolResult::error(error);
		}
		if (!FileAccess::exists(path)) {
			return EretheaMcpToolResult::error(vformat("%s doesn't exist.", path));
		}
		run_bar->play_custom_scene(path, run_arguments);
	}
	if (!run_bar->is_playing()) {
		return EretheaMcpToolResult::error("The game didn't start. get_errors may say why.");
	}
	_connect_debuggers();

	Dictionary result;
	result["playing"] = true;
	result["scene"] = run_bar->get_playing_scene();
	// get_errors with this since reads only what this run says.
	result["errors_since"] = int64_t(log_since);
	return EretheaMcpToolResult::object(result);
}

#ifdef MODULE_ERETHEA_EXPORT_CHECKS_ENABLED
EretheaMcpToolResult EretheaMcpPlugin::_check_export(const Dictionary &p_arguments) {
	Ref<EditorExportPreset> preset;
	const Variant preset_name = p_arguments.get("preset", Variant());
	if (preset_name.get_type() == Variant::STRING && !String(preset_name).is_empty()) {
		PackedStringArray names;
		for (int i = 0; i < EditorExport::get_singleton()->get_export_preset_count(); i++) {
			const Ref<EditorExportPreset> candidate = EditorExport::get_singleton()->get_export_preset(i);
			names.push_back(candidate->get_name());
			if (candidate->get_name() == String(preset_name)) {
				preset = candidate;
			}
		}
		if (preset.is_null()) {
			return EretheaMcpToolResult::error(names.is_empty() ? String("The project has no export presets.") : vformat("No export preset \"%s\". The presets are: %s.", String(preset_name), String(", ").join(names)));
		}
	}
	const Vector<String> files = preset.is_valid() ? EretheaExportChecks::get_files_to_export(preset) : EretheaExportChecks::get_project_files();
	const EretheaExportChecks::Report report = EretheaExportChecks::check_files(files, EretheaExportCheckSettings::from_project_settings());
	return EretheaMcpToolResult::object(report.to_dictionary());
}
#endif

EretheaMcpToolResult EretheaMcpPlugin::_undo_redo(bool p_redo) {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	String action = p_redo ? String() : undo_redo->get_current_action_name();
	if (!(p_redo ? undo_redo->redo() : undo_redo->undo())) {
		return EretheaMcpToolResult::error(p_redo ? "Nothing to redo." : "Nothing to undo.");
	}
	if (p_redo) {
		action = undo_redo->get_current_action_name();
	}
	Dictionary result;
	result[p_redo ? "redone" : "undone"] = action;
	result["can_undo"] = undo_redo->has_undo();
	result["can_redo"] = undo_redo->has_redo();
	return EretheaMcpToolResult::object(result);
}

EretheaMcpToolResult EretheaMcpPlugin::_stop_game() {
	EditorRunBar *run_bar = EditorRunBar::get_singleton();
	const bool was_playing = run_bar->is_playing();
	run_bar->stop_playing();
	_process_screenshots();
	Dictionary result;
	result["playing"] = false;
	result["was_playing"] = was_playing;
	return EretheaMcpToolResult::object(result);
}

EretheaMcpToolResult EretheaMcpPlugin::_get_errors(const Dictionary &p_arguments) {
	const uint64_t since = MAX(int64_t(0), int64_t(p_arguments.get("since", 0)));
	const bool include_output = p_arguments.get("include_output", false);
	const int limit = CLAMP(int(p_arguments.get("limit", 100)), 1, MAX_LOG_ENTRIES);

	MutexLock lock(log_mutex);
	LocalVector<const LogEntry *> matching;
	for (const LogEntry &entry : log) {
		if (entry.id > since && (include_output || entry.level != "output")) {
			matching.push_back(&entry);
		}
	}
	Array entries;
	int errors = 0;
	int warnings = 0;
	const uint32_t first = matching.size() > uint32_t(limit) ? matching.size() - limit : 0;
	for (uint32_t i = first; i < matching.size(); i++) {
		const LogEntry &entry = *matching[i];
		Dictionary item;
		item["id"] = int64_t(entry.id);
		item["source"] = entry.source;
		item["level"] = entry.level;
		item["message"] = entry.message;
		if (!entry.file.is_empty()) {
			item["file"] = entry.file;
			item["line"] = entry.line;
		}
		if (!entry.function.is_empty()) {
			item["function"] = entry.function;
		}
		errors += entry.level == "error";
		warnings += entry.level == "warning";
		entries.push_back(item);
	}
	Dictionary result;
	result["entries"] = entries;
	result["errors"] = errors;
	result["warnings"] = warnings;
	result["omitted"] = int(first);
	result["next"] = int64_t(last_log_id);
	return EretheaMcpToolResult::object(result);
}

Dictionary EretheaMcpPlugin::_get_status() {
	Dictionary status;
	status["name"] = "erethea";
	status["version"] = GODOT_VERSION_FULL_BUILD;
	status["project"] = GLOBAL_GET("application/config/name");
	status["project_path"] = ProjectSettings::get_singleton()->get_resource_path();
	status["ready"] = EditorFileSystem::get_singleton() && !EditorFileSystem::get_singleton()->is_scanning() && !EditorFileSystem::get_singleton()->is_importing();
	status["importing"] = EditorFileSystem::get_singleton() && EditorFileSystem::get_singleton()->is_importing();
	status["playing"] = EditorRunBar::get_singleton() && EditorRunBar::get_singleton()->is_playing();
	return status;
}

void EretheaMcpPlugin::_apply_settings() {
	bool enabled = EDITOR_GET(SETTING_ENABLED);
#ifdef MODULE_ERETHEA_FORNALHA_ENABLED
	// The AGENTS.md that the Fornalha writes in its projects tells the AI to
	// use this server, so it starts there without being turned on by hand. Not
	// in a command line run such as the Fornalha's --import, which may run
	// while the editor that has the port is open.
	if (!enabled && !Main::is_cmdline_tool() && EretheaFornalhaImport::is_fornalha_project() && bool(GLOBAL_GET(EretheaFornalhaImport::SETTING_MCP_SERVER))) {
		enabled = true;
	}
#endif
	int port = EDITOR_GET(SETTING_PORT);
	const String port_environment = OS::get_singleton()->get_environment(PORT_ENVIRONMENT);
	if (!port_environment.is_empty()) {
		if (port_environment.is_valid_int() && port_environment.to_int() > 0 && port_environment.to_int() <= 65535) {
			enabled = true;
			port = port_environment.to_int();
		} else {
			print_error(vformat("Erethea MCP: %s must be a port number, not \"%s\".", PORT_ENVIRONMENT, port_environment));
		}
	}

	if (server.is_listening() && (!enabled || server.get_port() != port)) {
		server.stop();
		print_line("Erethea MCP: server stopped.");
	}
	if (enabled && !server.is_listening()) {
		const Error error = server.start(port);
		if (error == OK) {
			print_line(vformat("Erethea MCP: server listening on http://127.0.0.1:%d%s", port, EretheaMcpServer::ENDPOINT));
			_connect_debuggers();
		} else {
			print_error(vformat("Erethea MCP: couldn't listen on port %d (%s). Change the port in Editor Settings > Erethea > MCP.", port, error_names[error]));
		}
	}
}

void EretheaMcpPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_INTERNAL_PROCESS: {
			if (!start_attempted && EditorNode::get_singleton()->is_editor_ready()) {
				start_attempted = true;
				_apply_settings();
			}
			if (server.is_listening() || local_client) {
				const uint64_t now = OS::get_singleton()->get_ticks_msec();
				if (now - last_debugger_scan_msec >= 1000) {
					// Game instances get their debugger when they start.
					last_debugger_scan_msec = now;
					_connect_debuggers();
				}
				if (server.is_listening()) {
					server.poll();
				}
				_process_screenshots();
				_process_tests();
				if (script_runner->is_running()) {
					EretheaMcpToolResult script_result;
					if (script_runner->process(script_result) && script_call_id != 0) {
						_finish_call(script_call_id, script_result);
						script_call_id = 0;
					}
				}
			}
		} break;

		case EditorSettings::NOTIFICATION_EDITOR_SETTINGS_CHANGED: {
			if (start_attempted && EditorSettings::get_singleton()->check_changed_settings_in_group("erethea/mcp")) {
				_apply_settings();
			}
		} break;

		case NOTIFICATION_EXIT_TREE: {
			server.stop();
		} break;
	}
}

EretheaMcpPlugin::EretheaMcpPlugin() {
	EDITOR_DEF_BASIC(SETTING_ENABLED, false);
	EDITOR_DEF_BASIC(SETTING_PORT, int(EretheaMcpServer::DEFAULT_PORT));
	EditorSettings::get_singleton()->add_property_hint(PropertyInfo(Variant::INT, SETTING_PORT, PROPERTY_HINT_RANGE, "1024,65535,1"));

	server.get_protocol().setup(this, "erethea", "Erethea Engine", GODOT_VERSION_FULL_BUILD, INSTRUCTIONS);
	server.set_status_callable(callable_mp(this, &EretheaMcpPlugin::_get_status));

	error_handler.errfunc = _error_handler;
	error_handler.userdata = this;
	add_error_handler(&error_handler);

	script_runner = memnew(EretheaMcpScriptRunner);

	set_process_internal(true);
	singleton = this;
}

EretheaMcpPlugin::~EretheaMcpPlugin() {
	if (singleton == this) {
		singleton = nullptr;
	}
	remove_error_handler(&error_handler);
	server.stop();
	memdelete(script_runner);
}

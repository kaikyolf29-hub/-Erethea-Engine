/**************************************************************************/
/*  erethea_mcp_script_runner.h                                           */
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

#include "../erethea_mcp_protocol.h"

#include "core/object/object.h"
#include "core/os/process_id.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "scene/resources/packed_scene.h"

class Node;

// The run_script tool: runs GDScript with the editor's access, and makes what
// it changed one action of the undo history.
//
// An EditorScript, or lines of code (the body of a function of an
// EditorScript, where `scene` is the scene being edited), runs at once inside
// the editor. A script that extends SceneTree, made for `--script` like the
// Fornalha's montar.gd, runs in a separate headless process, as on the command
// line, and the call ends when it exits.
//
// For the undo, the project's text and resource files (up to a size) are read
// before the run, and the nodes of the scene being edited are noted. Then the
// files it wrote, created or deleted, and the nodes it added, removed, moved
// or changed, are undone and redone together.
class EretheaMcpScriptRunner : public Object {
	GDCLASS(EretheaMcpScriptRunner, Object);

public:
	// Files bigger than this aren't kept for the undo.
	static constexpr uint64_t MAX_KEPT_FILE_BYTES = 8 * 1024 * 1024;
	static constexpr uint64_t MAX_KEPT_TOTAL_BYTES = 256 * 1024 * 1024;
	// The server gives up on a call after a minute.
	static constexpr uint64_t PROCESS_DEADLINE_MSEC = 55000;

	// Returns true with the result when the run is over, or false while a
	// separate process runs: process() then gives the result.
	bool run(const Dictionary &p_arguments, EretheaMcpToolResult &r_result);
	bool is_running() const { return process_id != 0; }
	// Call every frame while is_running(). Returns true with the result when
	// the process exited or was stopped at the time limit.
	bool process(EretheaMcpToolResult &r_result);

protected:
	static void _bind_methods();

private:
	struct FileState {
		uint64_t modified_time = 0;
		bool undoable_type = false;
		bool kept = false;
		Vector<uint8_t> content;
	};
	typedef HashMap<String, FileState> FileSnapshot;

	struct NodeState {
		ObjectID id;
		ObjectID parent;
		int index = -1;
		StringName name;
		NodePath path;
		// Owned by the scene's root, which it loses when taken out.
		bool owned = false;
		HashMap<StringName, Variant> properties;
	};
	struct SceneSnapshot {
		ObjectID root;
		LocalVector<NodeState> nodes;
		HashMap<ObjectID, uint32_t> by_id;
		// Every node under the root, saved or not, to tell new ones.
		HashSet<ObjectID> all_nodes;
		// To make again the nodes that the script freed.
		Ref<PackedScene> packed;
	};

	struct Changes {
		Dictionary do_files;
		Dictionary undo_files;
		Array files;
		Array not_undoable;
		Array added;
		Array removed;
		Array moved;
		Array changed;
		int owners_set = 0;
		String scene_problem;
		Ref<PackedScene> packed;
	};

	// The separate process of a SceneTree script.
	ProcessID process_id = 0;
	uint64_t process_deadline_msec = 0;
	String process_log;
	String process_script;
	FileSnapshot process_files;
	int64_t process_start_time = 0;

	static FileSnapshot _snapshot_files();
	static void _diff_files(const FileSnapshot &p_before, int64_t p_start_time, Changes &r_changes);
	static SceneSnapshot _snapshot_scene(Node *p_root);
	static void _snapshot_node(Node *p_root, Node *p_node, SceneSnapshot &r_snapshot);
	void _diff_scene(const SceneSnapshot &p_before, Node *p_root, Changes &r_changes);
	// Registers the changes as one undo action, already done. Returns its name,
	// or an empty string when nothing changed.
	String _commit(const Changes &p_changes, Node *p_root);
	Dictionary _changes_to_json(const Changes &p_changes, const String &p_action) const;

	bool _run_in_editor(const String &p_source, const String &p_path, bool p_lines, EretheaMcpToolResult &r_result);
	bool _start_process(const String &p_source, const String &p_path, EretheaMcpToolResult &r_result);

	// Undo and redo.
	void _write_files(const Dictionary &p_files);
	void _refresh(const Array &p_paths);
	void _place_node(Object *p_node, Object *p_parent, int p_index, const StringName &p_name, const Array &p_owned);
	void _detach_node(Object *p_node);
	void _restore_from_snapshot(const Ref<PackedScene> &p_packed, const NodePath &p_path, int p_index);
	void _remove_at_path(const NodePath &p_path);
};

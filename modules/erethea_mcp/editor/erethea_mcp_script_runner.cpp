/**************************************************************************/
/*  erethea_mcp_script_runner.cpp                                         */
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

#include "erethea_mcp_script_runner.h"

#include "../erethea_mcp_values.h"
#include "erethea_mcp_scene_tools.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/editor_language.h"
#include "core/object/script_language.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/string/print_string.h"
#include "editor/editor_data.h"
#include "editor/editor_node.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/script/editor_script.h"
#include "editor/script/script_editor_plugin.h"
#include "scene/resources/packed_scene.h"

// Files that scripts write and that the undo keeps: scenes, resources, scripts
// and text. Imported assets (images, models, sounds) aren't kept.
static const char *UNDOABLE_EXTENSIONS[] = { "tscn", "scn", "tres", "res", "gd", "gdshader", "gdshaderinc", "json", "cfg", "txt", "csv", "md", "godot", "xml", "yaml", "yml", "ini", nullptr };
// The script of a run from source, and the log of a separate process.
static const char *RUN_FOLDER = "res://.godot/erethea_mcp";
// What a run returns of its output.
static constexpr int MAX_OUTPUT_CHARS = 64 * 1024;
static constexpr int MAX_REPORTED_ERRORS = 100;

static bool _is_undoable_type(const String &p_path) {
	const String extension = p_path.get_extension().to_lower();
	for (int i = 0; UNDOABLE_EXTENSIONS[i]; i++) {
		if (extension == UNDOABLE_EXTENSIONS[i]) {
			return true;
		}
	}
	return false;
}

// The project's files, as the FileSystem dock shows them: without hidden
// files and folders (such as .godot) and folders with a .gdignore.
static void _list_files(const String &p_dir, LocalVector<String> &r_files) {
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null() || dir->file_exists(".gdignore")) {
		return;
	}
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (name.begins_with(".")) {
			continue;
		}
		const String path = p_dir.path_join(name);
		if (dir->current_is_dir()) {
			_list_files(path, r_files);
		} else {
			r_files.push_back(path);
		}
	}
	dir->list_dir_end();
}

static bool _read_file(const String &p_path, uint64_t p_max_bytes, Vector<uint8_t> &r_content) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		return false;
	}
	const uint64_t length = file->get_length();
	if (length > p_max_bytes) {
		return false;
	}
	r_content.resize(length);
	return length == 0 || file->get_buffer(r_content.ptrw(), length) == length;
}

static Dictionary _file_entry(const String &p_path, const char *p_change) {
	Dictionary entry;
	entry["path"] = p_path;
	entry["change"] = p_change;
	return entry;
}

// The nodes saved with the scene, as in the scene tools.
static bool _is_in_scene(const Node *p_root, const Node *p_node) {
	if (p_node == p_root || p_node->get_owner() == p_root) {
		return true;
	}
	Node *owner = p_node->get_owner();
	return owner && p_root->is_editable_instance(owner) && _is_in_scene(p_root, owner);
}

static Variant _copy_value(const Variant &p_value) {
	// Arrays and dictionaries are shared: a script that changes one in place
	// would change the noted value too.
	if (p_value.get_type() == Variant::ARRAY || p_value.get_type() == Variant::DICTIONARY) {
		return p_value.duplicate(true);
	}
	return p_value;
}

EretheaMcpScriptRunner::FileSnapshot EretheaMcpScriptRunner::_snapshot_files() {
	FileSnapshot snapshot;
	LocalVector<String> files;
	_list_files("res://", files);
	uint64_t total = 0;
	for (const String &path : files) {
		FileState state;
		state.modified_time = FileAccess::get_modified_time(path);
		state.undoable_type = _is_undoable_type(path);
		if (state.undoable_type && total < MAX_KEPT_TOTAL_BYTES && _read_file(path, MIN(MAX_KEPT_FILE_BYTES, MAX_KEPT_TOTAL_BYTES - total), state.content)) {
			state.kept = true;
			total += state.content.size();
		} else {
			state.content.clear();
		}
		snapshot.insert(path, state);
	}
	return snapshot;
}

void EretheaMcpScriptRunner::_diff_files(const FileSnapshot &p_before, int64_t p_start_time, Changes &r_changes) {
	LocalVector<String> files;
	_list_files("res://", files);
	files.sort();
	HashSet<String> present;
	for (const String &path : files) {
		present.insert(path);
		const FileState *before = p_before.getptr(path);
		const uint64_t modified_time = FileAccess::get_modified_time(path);
		if (!before) {
			r_changes.files.push_back(_file_entry(path, "created"));
			Vector<uint8_t> content;
			if (_is_undoable_type(path) && _read_file(path, MAX_KEPT_FILE_BYTES, content)) {
				r_changes.do_files[path] = content;
				r_changes.undo_files[path] = Variant();
			} else {
				r_changes.not_undoable.push_back(path);
			}
			continue;
		}
		// Times are in seconds: a file written in the second the run started
		// may keep its time.
		const bool may_have_changed = modified_time != before->modified_time || int64_t(modified_time) >= p_start_time - 1;
		if (!may_have_changed) {
			continue;
		}
		if (before->kept) {
			Vector<uint8_t> content;
			const bool read = _read_file(path, MAX_KEPT_FILE_BYTES, content);
			if (read && content == before->content) {
				continue;
			}
			r_changes.files.push_back(_file_entry(path, "modified"));
			if (read) {
				r_changes.do_files[path] = content;
				r_changes.undo_files[path] = before->content;
			} else {
				r_changes.not_undoable.push_back(path);
			}
		} else if (modified_time != before->modified_time) {
			r_changes.files.push_back(_file_entry(path, "modified"));
			r_changes.not_undoable.push_back(path);
		}
	}
	LocalVector<String> deleted;
	for (const KeyValue<String, FileState> &E : p_before) {
		if (!present.has(E.key)) {
			deleted.push_back(E.key);
		}
	}
	deleted.sort();
	for (const String &path : deleted) {
		r_changes.files.push_back(_file_entry(path, "deleted"));
		const FileState &before = p_before[path];
		if (before.kept) {
			r_changes.do_files[path] = Variant();
			r_changes.undo_files[path] = before.content;
		} else {
			r_changes.not_undoable.push_back(path);
		}
	}
}

void EretheaMcpScriptRunner::_snapshot_node(Node *p_root, Node *p_node, SceneSnapshot &r_snapshot) {
	r_snapshot.all_nodes.insert(p_node->get_instance_id());
	if (_is_in_scene(p_root, p_node)) {
		NodeState state;
		state.id = p_node->get_instance_id();
		if (p_node != p_root) {
			state.parent = p_node->get_parent()->get_instance_id();
			state.index = p_node->get_index(false);
			state.owned = p_node->get_owner() == p_root;
		}
		state.name = p_node->get_name();
		state.path = p_root->get_path_to(p_node);
		List<PropertyInfo> properties;
		p_node->get_property_list(&properties);
		for (const PropertyInfo &property : properties) {
			if (property.usage & PROPERTY_USAGE_STORAGE) {
				state.properties[property.name] = _copy_value(p_node->get(property.name));
			}
		}
		r_snapshot.by_id[state.id] = r_snapshot.nodes.size();
		r_snapshot.nodes.push_back(state);
	}
	for (int i = 0; i < p_node->get_child_count(false); i++) {
		_snapshot_node(p_root, p_node->get_child(i, false), r_snapshot);
	}
}

EretheaMcpScriptRunner::SceneSnapshot EretheaMcpScriptRunner::_snapshot_scene(Node *p_root) {
	SceneSnapshot snapshot;
	if (!p_root) {
		return snapshot;
	}
	snapshot.root = p_root->get_instance_id();
	_snapshot_node(p_root, p_root, snapshot);
	snapshot.packed.instantiate();
	if (snapshot.packed->pack(p_root) != OK) {
		snapshot.packed.unref();
	}
	return snapshot;
}

// Nodes that the run added under the scene without an owner wouldn't be saved:
// they get the scene's, as the editor gives to the nodes it adds.
static void _own_new_nodes(Node *p_root, Node *p_node, const HashSet<ObjectID> &p_old_nodes, int &r_count) {
	for (int i = 0; i < p_node->get_child_count(false); i++) {
		Node *child = p_node->get_child(i, false);
		if (!p_old_nodes.has(child->get_instance_id()) && !child->get_owner()) {
			child->set_owner(p_root);
			r_count++;
		}
		_own_new_nodes(p_root, child, p_old_nodes, r_count);
	}
}

// The nodes under p_node, itself included, that the scene's root owns.
static Array _owned_by_root(Node *p_root, Node *p_node) {
	Array owned;
	if (p_node->get_owner() == p_root) {
		owned.push_back(p_node);
	}
	for (int i = 0; i < p_node->get_child_count(false); i++) {
		owned.append_array(_owned_by_root(p_root, p_node->get_child(i, false)));
	}
	return owned;
}

void EretheaMcpScriptRunner::_diff_scene(const SceneSnapshot &p_before, Node *p_root, Changes &r_changes) {
	if (p_before.root.is_null()) {
		return;
	}
	if (!p_root || p_root->get_instance_id() != p_before.root) {
		r_changes.scene_problem = "The scene being edited was closed or changed during the run, so its nodes aren't part of the undo.";
		return;
	}
	r_changes.packed = p_before.packed;
	_own_new_nodes(p_root, p_root, p_before.all_nodes, r_changes.owners_set);
	SceneSnapshot after;
	after.root = p_root->get_instance_id();
	_snapshot_node(p_root, p_root, after);

	// Added: the topmost of the new nodes, with what's under them.
	HashSet<ObjectID> added;
	for (const NodeState &state : after.nodes) {
		if (!p_before.by_id.has(state.id)) {
			added.insert(state.id);
		}
	}
	for (const NodeState &state : after.nodes) {
		if (!added.has(state.id) || added.has(state.parent)) {
			continue;
		}
		Node *node = ObjectDB::get_instance<Node>(state.id);
		Dictionary change;
		change["node"] = node;
		change["parent"] = ObjectDB::get_instance(state.parent);
		change["index"] = state.index;
		change["name"] = state.name;
		change["owned"] = _owned_by_root(p_root, node);
		change["path"] = String(state.path);
		r_changes.added.push_back(change);
	}

	// Removed: the topmost of the nodes that are gone, freed or taken out.
	HashSet<ObjectID> removed;
	for (const NodeState &state : p_before.nodes) {
		if (state.id != p_before.root && !after.by_id.has(state.id)) {
			removed.insert(state.id);
		}
	}
	for (const NodeState &state : p_before.nodes) {
		if (!removed.has(state.id) || removed.has(state.parent)) {
			continue;
		}
		Dictionary change;
		change["path"] = String(state.path);
		change["index"] = state.index;
		Node *node = ObjectDB::get_instance<Node>(state.id);
		if (node) {
			// Still alive: the same node goes back. Its owner may have been
			// cleared when it left the scene.
			const String prefix = String(state.path) + "/";
			Array owned;
			for (const NodeState &inner : p_before.nodes) {
				if (inner.owned && (inner.id == state.id || String(inner.path).begins_with(prefix))) {
					if (Node *inner_node = ObjectDB::get_instance<Node>(inner.id)) {
						owned.push_back(inner_node);
					}
				}
			}
			change["node"] = node;
			change["parent"] = ObjectDB::get_instance(state.parent);
			change["name"] = state.name;
			change["owned"] = owned;
		} else if (p_before.packed.is_null()) {
			r_changes.scene_problem = vformat("%s was freed and the scene couldn't be noted before the run, so it can't come back with the undo.", String(state.path));
			continue;
		}
		r_changes.removed.push_back(change);
	}

	// Moved or renamed, and changed properties.
	for (const NodeState &state : after.nodes) {
		const uint32_t *before_index = p_before.by_id.getptr(state.id);
		if (!before_index) {
			continue;
		}
		const NodeState &before = p_before.nodes[*before_index];
		Node *node = ObjectDB::get_instance<Node>(state.id);
		if (state.id != after.root && (before.parent != state.parent || before.name != state.name)) {
			Dictionary change;
			change["node"] = node;
			change["old_parent"] = ObjectDB::get_instance(before.parent);
			change["old_index"] = before.index;
			change["old_name"] = before.name;
			change["new_parent"] = ObjectDB::get_instance(state.parent);
			change["new_index"] = state.index;
			change["new_name"] = state.name;
			change["owned"] = _owned_by_root(p_root, node);
			change["from"] = String(before.path);
			change["path"] = String(state.path);
			r_changes.moved.push_back(change);
		}
		Array names;
		Array old_values;
		Array new_values;
		for (const KeyValue<StringName, Variant> &E : state.properties) {
			const Variant *old_value = before.properties.getptr(E.key);
			if (old_value && *old_value == E.value) {
				continue;
			}
			names.push_back(E.key);
			old_values.push_back(old_value ? *old_value : Variant());
			new_values.push_back(E.value);
		}
		if (!names.is_empty()) {
			Dictionary change;
			change["node"] = node;
			change["path"] = String(state.path);
			change["properties"] = names;
			change["old_values"] = old_values;
			change["new_values"] = new_values;
			r_changes.changed.push_back(change);
		}
	}
}

String EretheaMcpScriptRunner::_commit(const Changes &p_changes, Node *p_root) {
	const bool scene_changed = !p_changes.added.is_empty() || !p_changes.removed.is_empty() || !p_changes.moved.is_empty() || !p_changes.changed.is_empty();
	if (!scene_changed && p_changes.do_files.is_empty()) {
		return String();
	}
	const String name = vformat("%s: run_script", EretheaMcpSceneTools::get_action_source());
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	// In the scene's history when the scene changed, else in the global one.
	undo_redo->create_action(name, UndoRedo::MERGE_DISABLE, scene_changed ? (Object *)p_root : (Object *)this);

	// Redo, in this order: files, nodes taken out, moved, added, properties.
	if (!p_changes.do_files.is_empty()) {
		undo_redo->add_do_method(this, "_write_files", p_changes.do_files);
	}
	for (const Variant &item : p_changes.removed) {
		const Dictionary change = item;
		if (change.has("node")) {
			undo_redo->add_do_method(this, "_detach_node", change["node"]);
		} else {
			undo_redo->add_do_method(this, "_remove_at_path", NodePath(String(change["path"])));
		}
	}
	for (const Variant &item : p_changes.moved) {
		const Dictionary change = item;
		undo_redo->add_do_method(this, "_place_node", change["node"], change["new_parent"], change["new_index"], change["new_name"], change["owned"]);
	}
	for (const Variant &item : p_changes.added) {
		const Dictionary change = item;
		undo_redo->add_do_method(this, "_place_node", change["node"], change["parent"], change["index"], change["name"], change["owned"]);
		undo_redo->add_do_reference(change["node"]);
	}
	for (const Variant &item : p_changes.changed) {
		const Dictionary change = item;
		const Array names = change["properties"];
		const Array values = change["new_values"];
		for (int i = 0; i < names.size(); i++) {
			undo_redo->add_do_property(change["node"], names[i], values[i]);
		}
	}

	// Undo, in this order: files, properties, added, moved, taken out.
	if (!p_changes.undo_files.is_empty()) {
		undo_redo->add_undo_method(this, "_write_files", p_changes.undo_files);
	}
	for (const Variant &item : p_changes.changed) {
		const Dictionary change = item;
		const Array names = change["properties"];
		const Array values = change["old_values"];
		for (int i = 0; i < names.size(); i++) {
			undo_redo->add_undo_property(change["node"], names[i], values[i]);
		}
	}
	for (const Variant &item : p_changes.added) {
		const Dictionary change = item;
		undo_redo->add_undo_method(this, "_detach_node", change["node"]);
	}
	for (const Variant &item : p_changes.moved) {
		const Dictionary change = item;
		undo_redo->add_undo_method(this, "_place_node", change["node"], change["old_parent"], change["old_index"], change["old_name"], change["owned"]);
	}
	for (const Variant &item : p_changes.removed) {
		const Dictionary change = item;
		if (change.has("node")) {
			undo_redo->add_undo_method(this, "_place_node", change["node"], change["parent"], change["index"], change["name"], change["owned"]);
			undo_redo->add_undo_reference(change["node"]);
		} else {
			undo_redo->add_undo_method(this, "_restore_from_snapshot", p_changes.packed, NodePath(String(change["path"])), change["index"]);
		}
	}
	undo_redo->commit_action(false);
	return name;
}

Dictionary EretheaMcpScriptRunner::_changes_to_json(const Changes &p_changes, const String &p_action) const {
	Dictionary result;
	result["files"] = p_changes.files;
	if (!p_changes.not_undoable.is_empty()) {
		result["files_not_undoable"] = p_changes.not_undoable;
	}
	Dictionary nodes;
	Array added;
	for (const Variant &item : p_changes.added) {
		added.push_back(Dictionary(item)["path"]);
	}
	Array removed;
	for (const Variant &item : p_changes.removed) {
		removed.push_back(Dictionary(item)["path"]);
	}
	Array moved;
	for (const Variant &item : p_changes.moved) {
		const Dictionary change = item;
		Dictionary entry;
		entry["from"] = change["from"];
		entry["to"] = change["path"];
		moved.push_back(entry);
	}
	Array changed;
	for (const Variant &item : p_changes.changed) {
		const Dictionary change = item;
		Dictionary entry;
		entry["node"] = change["path"];
		entry["properties"] = change["properties"];
		changed.push_back(entry);
	}
	nodes["added"] = added;
	nodes["removed"] = removed;
	nodes["moved"] = moved;
	nodes["changed"] = changed;
	if (p_changes.owners_set > 0) {
		nodes["owners_set"] = p_changes.owners_set;
	}
	result["nodes"] = nodes;
	if (!p_changes.scene_problem.is_empty()) {
		result["scene_problem"] = p_changes.scene_problem;
	}
	result["undo"] = p_action.is_empty() ? Variant() : Variant(p_action);

	// Open scenes whose file the run wrote: reloaded, unless they have unsaved
	// changes (then the editor asks when its window gets the focus).
	Array reloaded;
	Array kept_unsaved;
	EditorData &editor_data = EditorNode::get_editor_data();
	for (const Variant &item : p_changes.files) {
		const Dictionary entry = item;
		if (String(entry["change"]) != "modified") {
			continue;
		}
		for (int i = 0; i < editor_data.get_edited_scene_count(); i++) {
			if (editor_data.get_scene_path(i) == String(entry["path"])) {
				if (EditorUndoRedoManager::get_singleton()->is_history_unsaved(editor_data.get_scene_history_id(i))) {
					kept_unsaved.push_back(entry["path"]);
				} else {
					reloaded.push_back(entry["path"]);
				}
			}
		}
	}
	if (!reloaded.is_empty()) {
		result["scenes_reloaded"] = reloaded;
	}
	if (!kept_unsaved.is_empty()) {
		result["scenes_with_unsaved_changes"] = kept_unsaved;
	}
	return result;
}

// What a run in the editor prints and its errors, while it runs.
struct EretheaMcpRunCapture {
	Mutex mutex;
	String output;
	bool output_cut = false;
	Array errors;
	Array warnings;
	String script_path;
	int line_offset = 0;

	void add_output(const String &p_text) {
		MutexLock lock(mutex);
		if (output.length() + p_text.length() > MAX_OUTPUT_CHARS) {
			output_cut = true;
			return;
		}
		output += p_text;
	}
};

static void _capture_print(void *p_capture, const String &p_string, bool p_error, bool p_rich) {
	static_cast<EretheaMcpRunCapture *>(p_capture)->add_output(p_string + "\n");
}

static void _capture_error(void *p_capture, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
	static thread_local bool inside = false;
	if (inside) {
		return;
	}
	inside = true;
	EretheaMcpRunCapture *capture = static_cast<EretheaMcpRunCapture *>(p_capture);
	const char *message = (p_message && p_message[0]) ? p_message : p_error;
	String file = String::utf8(p_file);
	int line = p_line;
	if (!file.begins_with("res://")) {
		// Raised by the engine: where the script was.
		for (const Ref<ScriptBacktrace> &backtrace : ScriptServer::capture_script_backtraces(false)) {
			if (backtrace.is_valid() && backtrace->get_frame_count() > 0) {
				file = backtrace->get_frame_file(0);
				line = backtrace->get_frame_line(0);
				break;
			}
		}
	}
	Dictionary entry;
	entry["message"] = String::utf8(message);
	if (file == capture->script_path) {
		entry["line"] = line - capture->line_offset;
	} else if (file.begins_with("res://")) {
		entry["file"] = file;
		entry["line"] = line;
	}
	{
		MutexLock lock(capture->mutex);
		Array &list = p_type == ERR_HANDLER_WARNING ? capture->warnings : capture->errors;
		if (list.size() < MAX_REPORTED_ERRORS) {
			list.push_back(entry);
		}
	}
	inside = false;
}

static Array _script_errors(const List<EditorLanguage::ScriptError> &p_errors, const String &p_path, int p_line_offset) {
	Array list;
	for (const EditorLanguage::ScriptError &error : p_errors) {
		Dictionary entry;
		entry["line"] = error.start_line - p_line_offset;
		entry["column"] = error.start_column;
		entry["message"] = error.message;
		if (!error.path.is_empty() && error.path != p_path) {
			entry["file"] = error.path;
			entry["line"] = error.start_line;
		}
		list.push_back(entry);
	}
	return list;
}

static ScriptLanguage *_gdscript() {
	for (int i = 0; i < ScriptServer::get_language_count(); i++) {
		if (ScriptServer::get_language(i)->get_extension() == "gd") {
			return ScriptServer::get_language(i);
		}
	}
	return nullptr;
}

// The class a script extends, from its text: "SceneTree" for `extends
// SceneTree`, or empty when it has no extends line (plain lines of code).
static String _extends_of(const String &p_source) {
	for (const String &raw_line : p_source.split("\n")) {
		const String line = raw_line.strip_edges();
		if (line.begins_with("extends ") || line.begins_with("extends\t")) {
			return line.substr(8).strip_edges().get_slicec(' ', 0).get_slicec('#', 0).strip_edges();
		}
		if (line.begins_with("func ") || line.begins_with("var ") || line.begins_with("const ")) {
			break;
		}
	}
	return String();
}

static bool _has_tool_annotation(const String &p_source) {
	for (const String &raw_line : p_source.split("\n")) {
		const String line = raw_line.strip_edges();
		if (line.begins_with("@tool")) {
			return true;
		}
		if (line.begins_with("extends") || line.begins_with("func ")) {
			break;
		}
	}
	return false;
}

bool EretheaMcpScriptRunner::run(const Dictionary &p_arguments, EretheaMcpToolResult &r_result) {
	if (is_running()) {
		r_result = EretheaMcpToolResult::error("A script is already running in a separate process. Wait for its result.");
		return true;
	}
	const Variant source_value = p_arguments.get("source", Variant());
	const Variant path_value = p_arguments.get("path", Variant());
	if ((source_value.get_type() == Variant::STRING) == (path_value.get_type() == Variant::STRING)) {
		r_result = EretheaMcpToolResult::error("Pass either \"source\" (the code) or \"path\" (a .gd file of the project, such as \"res://Scripts/fornalha/montar.gd\").");
		return true;
	}
	String source;
	String path;
	if (path_value.get_type() == Variant::STRING) {
		String error;
		if (!EretheaMcpSceneTools::project_path(path_value, path, error)) {
			r_result = EretheaMcpToolResult::error(error);
			return true;
		}
		if (path.get_extension().to_lower() != "gd") {
			r_result = EretheaMcpToolResult::error(vformat("%s isn't a GDScript file (.gd).", path));
			return true;
		}
		if (!FileAccess::exists(path)) {
			r_result = EretheaMcpToolResult::error(vformat("%s doesn't exist.", path));
			return true;
		}
		source = FileAccess::get_file_as_string(path);
	} else {
		source = source_value;
	}
	if (source.strip_edges().is_empty()) {
		r_result = EretheaMcpToolResult::error("The script is empty.");
		return true;
	}

	const String base = _extends_of(source);
	if (base == "SceneTree" || base == "MainLoop") {
		return _start_process(source, path, r_result);
	}
	return _run_in_editor(source, path, base.is_empty(), r_result);
}

bool EretheaMcpScriptRunner::_run_in_editor(const String &p_source, const String &p_path, bool p_lines, EretheaMcpToolResult &r_result) {
	ScriptLanguage *language = _gdscript();
	if (!language) {
		r_result = EretheaMcpToolResult::error("GDScript isn't available in this build.");
		return true;
	}
	const String script_path = p_path.is_empty() ? String(RUN_FOLDER).path_join("run_script.gd") : p_path;
	String code;
	int line_offset = 0;
	if (p_lines) {
		// The lines become the body of a function, indented as they are.
		String indent = "\t";
		for (const String &line : p_source.split("\n")) {
			if (line.begins_with(" ")) {
				indent = "    ";
				break;
			}
			if (line.begins_with("\t")) {
				break;
			}
		}
		code = "@tool\nextends EditorScript\n\n\nfunc _mcp_run(scene):\n";
		line_offset = 5;
		bool has_statement = false;
		for (const String &line : p_source.split("\n")) {
			code += line.strip_edges().is_empty() ? String() : indent + line;
			code += "\n";
			has_statement = has_statement || (!line.strip_edges().is_empty() && !line.strip_edges().begins_with("#"));
		}
		if (!has_statement) {
			code += indent + "pass\n";
		}
	} else if (!_has_tool_annotation(p_source)) {
		// Only tool scripts run in the editor.
		code = "@tool\n" + p_source;
		line_offset = 1;
	} else {
		code = p_source;
	}

	List<EditorLanguage::ScriptError> compile_errors;
	List<EditorLanguage::Warning> compile_warnings;
	language->get_editor_language()->validate(code, script_path, &compile_errors, &compile_warnings, nullptr, nullptr);
	Array warnings;
	for (const EditorLanguage::Warning &warning : compile_warnings) {
		Dictionary entry;
		entry["line"] = warning.start_line - line_offset;
		entry["code"] = warning.string_code;
		entry["message"] = warning.message;
		warnings.push_back(entry);
	}
	if (!compile_errors.is_empty()) {
		Dictionary result;
		result["ran"] = false;
		result["errors"] = _script_errors(compile_errors, script_path, line_offset);
		result["warnings"] = warnings;
		r_result = EretheaMcpToolResult::object(result);
		r_result.is_error = true;
		return true;
	}

	Ref<Script> script = Object::cast_to<Script>(ClassDB::instantiate(language->get_type()));
	if (script.is_null()) {
		r_result = EretheaMcpToolResult::error("GDScript isn't available in this build.");
		return true;
	}
	script->set_source_code(code);
	script->set_path_cache(script_path);
	if (script->reload() != OK) {
		r_result = EretheaMcpToolResult::error("The script didn't compile; get_errors shows why.");
		return true;
	}
	const StringName base = script->get_instance_base_type();
	if (!ClassDB::is_parent_class(base, "EditorScript")) {
		r_result = EretheaMcpToolResult::error(vformat("This script extends %s. run_script runs an EditorScript (extends EditorScript, with func _run()), a script that extends SceneTree (as with --script, in a separate process), or plain lines of code (without extends).", base));
		return true;
	}
	if (!p_lines && !script->has_method("_run")) {
		r_result = EretheaMcpToolResult::error("An EditorScript runs its func _run(), and this one has none.");
		return true;
	}
	Ref<EditorScript> editor_script = Object::cast_to<EditorScript>(ClassDB::instantiate(base));
	if (editor_script.is_null()) {
		r_result = EretheaMcpToolResult::error(vformat("%s can't be created.", base));
		return true;
	}
	editor_script->set_script(script);
	if (!editor_script->get_script_instance() || editor_script->get_script_instance()->is_placeholder()) {
		r_result = EretheaMcpToolResult::error("The script couldn't run in the editor.");
		return true;
	}

	Node *root = EditorNode::get_singleton()->get_edited_scene();
	const SceneSnapshot scene_before = _snapshot_scene(root);
	const FileSnapshot files_before = _snapshot_files();
	const int64_t start_time = OS::get_singleton()->get_unix_time();

	EretheaMcpRunCapture capture;
	capture.script_path = script_path;
	capture.line_offset = line_offset;
	PrintHandlerList print_handler;
	print_handler.printfunc = _capture_print;
	print_handler.userdata = &capture;
	add_print_handler(&print_handler);
	ErrorHandlerList error_handler;
	error_handler.errfunc = _capture_error;
	error_handler.userdata = &capture;
	add_error_handler(&error_handler);

	Variant returned;
	if (p_lines) {
		const Variant scene = root;
		const Variant *arguments[1] = { &scene };
		Callable::CallError call_error;
		returned = editor_script->callp("_mcp_run", arguments, 1, call_error);
	} else {
		editor_script->run();
	}

	remove_error_handler(&error_handler);
	remove_print_handler(&print_handler);

	Changes changes;
	_diff_scene(scene_before, EditorNode::get_singleton()->get_edited_scene(), changes);
	_diff_files(files_before, start_time, changes);
	const String action = _commit(changes, EditorNode::get_singleton()->get_edited_scene());
	Dictionary result = _changes_to_json(changes, action);
	Array changed_paths;
	for (const Variant &item : changes.files) {
		changed_paths.push_back(Dictionary(item)["path"]);
	}
	if (!changed_paths.is_empty()) {
		callable_mp(this, &EretheaMcpScriptRunner::_refresh).call_deferred(changed_paths);
	}

	result["ran"] = true;
	result["form"] = p_lines ? "lines" : "editor_script";
	if (p_lines) {
		result["returned"] = EretheaMcpValues::to_json(returned);
	}
	result["output"] = capture.output;
	if (capture.output_cut) {
		result["output_cut"] = true;
	}
	result["errors"] = capture.errors;
	warnings.append_array(capture.warnings);
	result["warnings"] = warnings;
	r_result = EretheaMcpToolResult::object(result);
	r_result.is_error = !capture.errors.is_empty();
	return true;
}

bool EretheaMcpScriptRunner::_start_process(const String &p_source, const String &p_path, EretheaMcpToolResult &r_result) {
	const String folder = ProjectSettings::get_singleton()->globalize_path(RUN_FOLDER);
	DirAccess::make_dir_recursive_absolute(folder);
	process_script = p_path;
	if (process_script.is_empty()) {
		// Code given as text: the process reads it from a file.
		process_script = String(RUN_FOLDER).path_join("run_script.gd");
		Ref<FileAccess> file = FileAccess::open(process_script, FileAccess::WRITE);
		if (file.is_null()) {
			r_result = EretheaMcpToolResult::error(vformat("Couldn't write %s.", process_script));
			return true;
		}
		file->store_string(p_source);
	}
	process_log = folder.path_join("run_script.log");
	DirAccess::remove_absolute(process_log);
	process_files = _snapshot_files();
	process_start_time = OS::get_singleton()->get_unix_time();

	List<String> arguments;
	arguments.push_back("--headless");
	arguments.push_back("--path");
	arguments.push_back(ProjectSettings::get_singleton()->get_resource_path());
	arguments.push_back("--script");
	arguments.push_back(process_script);
	arguments.push_back("--log-file");
	arguments.push_back(process_log);
	arguments.push_back("--audio-driver");
	arguments.push_back("Dummy");
	ProcessID pid = 0;
	if (OS::get_singleton()->create_process(OS::get_singleton()->get_executable_path(), arguments, &pid) != OK) {
		process_files.clear();
		r_result = EretheaMcpToolResult::error("The separate process for the script didn't start.");
		return true;
	}
	process_id = pid;
	process_deadline_msec = OS::get_singleton()->get_ticks_msec() + PROCESS_DEADLINE_MSEC;
	return false;
}

bool EretheaMcpScriptRunner::process(EretheaMcpToolResult &r_result) {
	if (!is_running()) {
		return false;
	}
	const bool running = OS::get_singleton()->is_process_running(process_id);
	const bool timed_out = running && OS::get_singleton()->get_ticks_msec() > process_deadline_msec;
	if (running && !timed_out) {
		return false;
	}
	if (timed_out) {
		OS::get_singleton()->kill(process_id);
	}
	const int exit_code = timed_out ? -1 : OS::get_singleton()->get_process_exit_code(process_id);
	process_id = 0;

	// The log: prints, and errors as "ERROR:" or "SCRIPT ERROR:" lines with
	// an "at:" line after them.
	String log = FileAccess::get_file_as_string(process_log);
	Array errors;
	Array warnings;
	const Vector<String> lines = log.split("\n");
	for (int i = 0; i < lines.size(); i++) {
		const String line = lines[i].strip_edges();
		Array *list = nullptr;
		String message;
		if (line.begins_with("SCRIPT ERROR:")) {
			list = &errors;
			message = line.substr(13).strip_edges();
		} else if (line.begins_with("ERROR:")) {
			list = &errors;
			message = line.substr(6).strip_edges();
		} else if (line.begins_with("WARNING:")) {
			list = &warnings;
			message = line.substr(8).strip_edges();
		}
		if (!list || list->size() >= MAX_REPORTED_ERRORS) {
			continue;
		}
		Dictionary entry;
		entry["message"] = message;
		if (i + 1 < lines.size() && lines[i + 1].strip_edges().begins_with("at:")) {
			entry["at"] = lines[i + 1].strip_edges().substr(3).strip_edges();
		}
		list->push_back(entry);
	}
	bool output_cut = false;
	if (log.length() > MAX_OUTPUT_CHARS) {
		log = log.substr(log.length() - MAX_OUTPUT_CHARS);
		output_cut = true;
	}

	Changes changes;
	_diff_files(process_files, process_start_time, changes);
	process_files.clear();
	const String action = _commit(changes, nullptr);
	Dictionary result = _changes_to_json(changes, action);
	Array changed_paths;
	for (const Variant &item : changes.files) {
		changed_paths.push_back(Dictionary(item)["path"]);
	}
	if (!changed_paths.is_empty()) {
		callable_mp(this, &EretheaMcpScriptRunner::_refresh).call_deferred(changed_paths);
	}
	result["ran"] = true;
	result["form"] = "scene_tree";
	result["script"] = process_script;
	result["exit_code"] = exit_code;
	if (timed_out) {
		result["stopped_at_time_limit"] = true;
	}
	result["output"] = log;
	if (output_cut) {
		result["output_cut"] = true;
	}
	result["log_file"] = process_log;
	result["errors"] = errors;
	result["warnings"] = warnings;
	r_result = EretheaMcpToolResult::object(result);
	r_result.is_error = timed_out || exit_code != 0 || !errors.is_empty();
	return true;
}

void EretheaMcpScriptRunner::_write_files(const Dictionary &p_files) {
	Array paths;
	for (const Variant &key : p_files.keys()) {
		const String path = key;
		const Variant content = p_files[key];
		if (content.get_type() == Variant::NIL) {
			if (FileAccess::exists(path)) {
				DirAccess::remove_absolute(ProjectSettings::get_singleton()->globalize_path(path));
			}
		} else {
			DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(path.get_base_dir()));
			Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
			ERR_CONTINUE_MSG(file.is_null(), vformat("Couldn't write %s for the undo of run_script.", path));
			const PackedByteArray bytes = content;
			file->store_buffer(bytes);
		}
		paths.push_back(path);
	}
	// After the undo or redo, which may be changing a scene's history.
	callable_mp(this, &EretheaMcpScriptRunner::_refresh).call_deferred(paths);
}

void EretheaMcpScriptRunner::_refresh(const Array &p_paths) {
	// Scripts already loaded take their new code.
	bool scripts_changed = false;
	for (const Variant &item : p_paths) {
		const String path = item;
		if (path.get_extension().to_lower() == "gd" && ResourceCache::has(path) && FileAccess::exists(path)) {
			Ref<Script> script = ResourceCache::get_ref(path);
			if (script.is_valid()) {
				script->set_source_code(FileAccess::get_file_as_string(path));
				script->reload(true);
				scripts_changed = true;
			}
		}
	}
	if (scripts_changed) {
		ScriptEditor::get_singleton()->reload_scripts();
	}
	// Open scenes without unsaved changes show their new file.
	EditorData &editor_data = EditorNode::get_editor_data();
	Vector<String> scenes;
	for (int i = 0; i < editor_data.get_edited_scene_count(); i++) {
		const String scene_path = editor_data.get_scene_path(i);
		if (!scene_path.is_empty() && p_paths.has(scene_path) && FileAccess::exists(scene_path) && !EditorUndoRedoManager::get_singleton()->is_history_unsaved(editor_data.get_scene_history_id(i))) {
			scenes.push_back(scene_path);
		}
	}
	for (const String &scene_path : scenes) {
		EditorNode::get_singleton()->reload_scene(scene_path);
	}
	EditorFileSystem::get_singleton()->scan_changes();
}

void EretheaMcpScriptRunner::_place_node(Object *p_node, Object *p_parent, int p_index, const StringName &p_name, const Array &p_owned) {
	Node *node = Object::cast_to<Node>(p_node);
	Node *parent = Object::cast_to<Node>(p_parent);
	ERR_FAIL_NULL(node);
	ERR_FAIL_NULL(parent);
	if (node->get_parent() != parent) {
		if (node->get_parent()) {
			node->get_parent()->remove_child(node);
		}
		parent->add_child(node, true);
	}
	if (node->get_name() != p_name) {
		node->set_name(p_name);
	}
	if (p_index >= 0 && p_index < parent->get_child_count(false)) {
		parent->move_child(node, p_index);
	}
	Node *root = EditorNode::get_singleton()->get_edited_scene();
	for (const Variant &item : p_owned) {
		Node *owned = Object::cast_to<Node>(item);
		if (root && owned && owned != root && root->is_ancestor_of(owned)) {
			owned->set_owner(root);
		}
	}
}

void EretheaMcpScriptRunner::_detach_node(Object *p_node) {
	Node *node = Object::cast_to<Node>(p_node);
	ERR_FAIL_NULL(node);
	if (node->get_parent()) {
		node->get_parent()->remove_child(node);
	}
}

void EretheaMcpScriptRunner::_restore_from_snapshot(const Ref<PackedScene> &p_packed, const NodePath &p_path, int p_index) {
	Node *root = EditorNode::get_singleton()->get_edited_scene();
	ERR_FAIL_NULL(root);
	ERR_FAIL_COND(p_packed.is_null());
	const String path = String(p_path);
	const int slash = path.rfind("/");
	Node *parent = slash < 0 ? root : root->get_node_or_null(NodePath(path.substr(0, slash)));
	ERR_FAIL_NULL_MSG(parent, vformat("The parent of %s is gone, so the undo can't put it back.", path));
	Node *copy_root = p_packed->instantiate(PackedScene::GEN_EDIT_STATE_MAIN);
	ERR_FAIL_NULL(copy_root);
	Node *copy = copy_root->get_node_or_null(p_path);
	if (copy && copy != copy_root) {
		// Owners outside the moved branch are cleared when it moves.
		const Array owned = _owned_by_root(copy_root, copy);
		copy->get_parent()->remove_child(copy);
		parent->add_child(copy, true);
		if (p_index >= 0 && p_index < parent->get_child_count(false)) {
			parent->move_child(copy, p_index);
		}
		for (const Variant &item : owned) {
			Object::cast_to<Node>(item)->set_owner(root);
		}
	}
	memdelete(copy_root);
}

void EretheaMcpScriptRunner::_remove_at_path(const NodePath &p_path) {
	Node *root = EditorNode::get_singleton()->get_edited_scene();
	ERR_FAIL_NULL(root);
	Node *node = root->get_node_or_null(p_path);
	if (node && node != root) {
		node->get_parent()->remove_child(node);
		node->queue_free();
	}
}

void EretheaMcpScriptRunner::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_write_files", "files"), &EretheaMcpScriptRunner::_write_files);
	ClassDB::bind_method(D_METHOD("_place_node", "node", "parent", "index", "name", "owned"), &EretheaMcpScriptRunner::_place_node);
	ClassDB::bind_method(D_METHOD("_detach_node", "node"), &EretheaMcpScriptRunner::_detach_node);
	ClassDB::bind_method(D_METHOD("_restore_from_snapshot", "packed", "path", "index"), &EretheaMcpScriptRunner::_restore_from_snapshot);
	ClassDB::bind_method(D_METHOD("_remove_at_path", "path"), &EretheaMcpScriptRunner::_remove_at_path);
}

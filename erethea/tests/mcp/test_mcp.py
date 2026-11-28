#!/usr/bin/env python3
"""End-to-end test of the MCP server inside the Erethea editor (modules/erethea_mcp).

Starts the editor on a copy of the empty project next to this script, with the
server on through ERETHEA_MCP_PORT, and drives it as an MCP client such as
Claude Code would: it creates scenes, nodes and a script, saves, runs the game,
reads the game's errors and prints, and takes screenshots.

    python erethea/tests/mcp/test_mcp.py <editor executable> [--window] [--out <folder>]

Without --window the editor runs with --headless, so screenshots must fail with
a clear message. With --window (on a desktop, or under xvfb-run) they must be
PNG images, which are saved in the --out folder with the editor's log.
"""

import argparse
import base64
import http.client
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent

EXPECTED_TOOLS = {
    "get_editor_state",
    "get_scene_tree",
    "get_node_properties",
    "open_scene",
    "create_scene",
    "create_node",
    "set_node_properties",
    "delete_node",
    "write_script",
    "attach_script",
    "save_scene",
    "run_game",
    "stop_game",
    "get_errors",
    "take_screenshot",
    "rescan_files",
    "check_export",
    "build_fornalha_scenes",
    "run_test",
    "list_files",
    "read_file",
    "edit_file",
    "run_script",
    "undo",
    "redo",
}

# run_script: lines of code, run in the editor with the scene being edited.
RUN_LINES = """var box = scene.get_node("Box")
box.position.y = 2.0
var marker = Marker3D.new()
marker.name = "Marker"
scene.add_child(marker)
scene.get_node("ToFree").free()
var file = FileAccess.open("res://mcp_test/notes.txt", FileAccess.WRITE)
file.store_string("written by run_script")
file = null
file = FileAccess.open("res://mcp_test/data.json", FileAccess.WRITE)
file.store_string("{\\"version\\": 2}")
file = null
DirAccess.remove_absolute(ProjectSettings.globalize_path("res://mcp_test/old.txt"))
print("ERETHEA_RUN_LINES ", box.position.y)
return {"children": scene.get_child_count()}
"""

# An EditorScript without @tool, with an error on line 5.
RUN_EDITOR_SCRIPT = """extends EditorScript

func _run():
    print("ERETHEA_EDITOR_SCRIPT ", get_scene().name)
    var nothing = null
    nothing.call("missing")
"""

# A script for --script, as the Fornalha's montar.gd: it builds a scene file.
RUN_SCENE_TREE = """extends SceneTree


func _init() -> void:
\tvar root := Node3D.new()
\troot.name = "Built"
\tvar mesh := MeshInstance3D.new()
\tmesh.name = "Mesh"
\tmesh.mesh = BoxMesh.new()
\troot.add_child(mesh)
\tmesh.owner = root
\tvar packed := PackedScene.new()
\tpacked.pack(root)
\tResourceSaver.save(packed, "res://mcp_test/built.tscn")
\troot.free()
\tprint("ERETHEA_SCENE_TREE_SCRIPT done")
\tquit(0)
"""

BOX_SCRIPT = """extends MeshInstance3D


func _ready() -> void:
	print("ERETHEA_MCP_GAME_STARTED")
	push_error("ERETHEA_MCP_GAME_ERROR")


func _process(delta: float) -> void:
	rotate_y(delta)
"""

BROKEN_SCRIPT = """extends Node3D

func _ready(:
	pass
"""


class Failure(Exception):
    pass


def check(condition, message):
    if not condition:
        raise Failure(message)
    print(f"  ok: {message}")


class Mcp:
    def __init__(self, port):
        self.port = port
        self.session = None
        self.last_id = 0

    def http(self, method, path, body=None, headers=None, timeout=60):
        connection = http.client.HTTPConnection("127.0.0.1", self.port, timeout=timeout)
        all_headers = {"Content-Type": "application/json", "Accept": "application/json, text/event-stream"}
        if self.session:
            all_headers["Mcp-Session-Id"] = self.session
        all_headers.update(headers or {})
        data = None if body is None else (body if isinstance(body, bytes) else json.dumps(body).encode())
        connection.request(method, path, body=data, headers=all_headers)
        response = connection.getresponse()
        payload = response.read()
        result_headers = {name.lower(): value for name, value in response.getheaders()}
        connection.close()
        return response.status, result_headers, payload

    def rpc(self, method, params=None, timeout=60):
        self.last_id += 1
        message = {"jsonrpc": "2.0", "id": self.last_id, "method": method, "params": params or {}}
        status, headers, payload = self.http("POST", "/mcp", message, timeout=timeout)
        if status != 200:
            raise Failure(f"{method}: HTTP {status}: {payload[:500]!r}")
        reply = json.loads(payload)
        if reply.get("id") != self.last_id:
            raise Failure(f"{method}: the answer has id {reply.get('id')!r}, expected {self.last_id}")
        if method == "initialize":
            self.session = headers.get("mcp-session-id")
        return reply

    def call(self, tool, arguments=None, expect_error=False, timeout=60):
        reply = self.rpc("tools/call", {"name": tool, "arguments": arguments or {}}, timeout=timeout)
        if "error" in reply:
            raise Failure(f"{tool}: JSON-RPC error {reply['error']}")
        result = reply["result"]
        text = next((block.get("text", "") for block in result["content"] if block.get("type") == "text"), "")
        if result["isError"] != expect_error:
            raise Failure(f"{tool} {'succeeded' if expect_error else 'failed'}: {text[:1000]}")
        return result, text

    def data(self, tool, arguments=None, expect_error=False):
        result, text = self.call(tool, arguments, expect_error)
        return result.get("structuredContent") or json.loads(text)


class KeptAlive:
    """Sends every request on one connection, as .NET, Node and most HTTP clients do."""

    def __init__(self, mcp):
        self.mcp = mcp
        self.connection = http.client.HTTPConnection("127.0.0.1", mcp.port, timeout=60)
        self.headers = {}

    def rpc(self, method, params=None):
        self.mcp.last_id += 1
        message = {"jsonrpc": "2.0", "id": self.mcp.last_id, "method": method, "params": params or {}}
        headers = {
            "Content-Type": "application/json",
            "Accept": "application/json, text/event-stream",
            "Mcp-Session-Id": self.mcp.session,
        }
        try:
            self.connection.request("POST", "/mcp", body=json.dumps(message).encode(), headers=headers)
            response = self.connection.getresponse()
            payload = response.read()
        except (http.client.HTTPException, ConnectionError) as error:
            raise Failure(f"{method}: the server dropped the kept-alive connection ({error!r})")
        self.headers = {name.lower(): value for name, value in response.getheaders()}
        if response.status != 200:
            raise Failure(f"{method}: HTTP {response.status}: {payload[:500]!r}")
        if self.headers.get("connection", "").lower() == "close":
            raise Failure(f"{method}: the server closed the kept-alive connection")
        return json.loads(payload)

    def call(self, tool, arguments=None):
        reply = self.rpc("tools/call", {"name": tool, "arguments": arguments or {}})
        if "error" in reply:
            raise Failure(f"{tool}: JSON-RPC error {reply['error']}")
        return reply["result"]

    def close(self):
        self.connection.close()


def write_noise_png(path, size):
    """An RGB image of random pixels, which takes the editor a while to import."""

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    rows = b"".join(b"\x00" + os.urandom(size * 3) for _ in range(size))
    header = struct.pack(">IIBBBBB", size, size, 8, 2, 0, 0, 0)
    path.write_bytes(
        b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows, 1)) + chunk(b"IEND", b"")
    )


def triangle_gltf():
    """A glTF model with one triangle, its buffer inside the file, as text."""
    positions = struct.pack("<9f", 0, 0, 0, 1, 0, 0, 0, 1, 0)
    model = {
        "asset": {"version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"name": "Triangle", "mesh": 0}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}}]}],
        "buffers": [
            {
                "byteLength": len(positions),
                "uri": "data:application/octet-stream;base64," + base64.b64encode(positions).decode(),
            }
        ],
        "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": len(positions)}],
        "accessors": [
            {
                "bufferView": 0,
                "componentType": 5126,
                "count": 3,
                "type": "VEC3",
                "min": [0, 0, 0],
                "max": [1, 1, 0],
            }
        ],
    }
    return json.dumps(model, indent=1)


def write_triangle_gltf(path):
    path.write_text(triangle_gltf(), encoding="utf-8")


def write_character_gltf(path):
    """A skinned triangle with a bone, Hips, and an animation, walk: what
    get_scene_tree must show inside an instanced character."""
    data = b"".join([
        struct.pack("<9f", 0, 0, 0, 1, 0, 0, 0, 1, 0),  # Positions.
        struct.pack("<12B", *([0, 0, 0, 0] * 3)),  # Joints.
        struct.pack("<12f", *([1, 0, 0, 0] * 3)),  # Weights.
        struct.pack("<2f", 0, 1),  # Times.
        struct.pack("<6f", 0, 0, 0, 0, 0.5, 0),  # Hips' translations.
    ])
    views = [(0, 36), (36, 12), (48, 48), (96, 8), (104, 24)]
    model = {
        "asset": {"version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [
            {"name": "Lyra", "children": [1, 2]},
            {"name": "Hips"},
            {"name": "Body", "mesh": 0, "skin": 0},
        ],
        "skins": [{"joints": [1]}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "JOINTS_0": 1, "WEIGHTS_0": 2}}]}],
        "animations": [
            {
                "name": "walk",
                "channels": [{"sampler": 0, "target": {"node": 1, "path": "translation"}}],
                "samplers": [{"input": 3, "output": 4}],
            }
        ],
        "buffers": [
            {"byteLength": len(data), "uri": "data:application/octet-stream;base64," + base64.b64encode(data).decode()}
        ],
        "bufferViews": [{"buffer": 0, "byteOffset": offset, "byteLength": length} for offset, length in views],
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0, 0, 0], "max": [1, 1, 0]},
            {"bufferView": 1, "componentType": 5121, "count": 3, "type": "VEC4"},
            {"bufferView": 2, "componentType": 5126, "count": 3, "type": "VEC4"},
            {"bufferView": 3, "componentType": 5126, "count": 2, "type": "SCALAR", "min": [0], "max": [1]},
            {"bufferView": 4, "componentType": 5126, "count": 2, "type": "VEC3"},
        ],
    }
    path.write_text(json.dumps(model, indent=1), encoding="utf-8")


def decode_png(png):
    """Width, height, channels and pixel bytes of an 8-bit RGB or RGBA PNG, as
    the MCP server writes them."""
    position = 8
    header = None
    compressed = b""
    while position < len(png):
        (length,) = struct.unpack(">I", png[position : position + 4])
        kind = png[position + 4 : position + 8]
        body = png[position + 8 : position + 8 + length]
        position += 12 + length
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            compressed += body
    width, height, depth, color, _, _, interlace = header
    if depth != 8 or color not in (2, 6) or interlace:
        raise Failure(f"unexpected PNG format: depth {depth}, color {color}, interlace {interlace}")
    channels = 3 if color == 2 else 4
    raw = zlib.decompress(compressed)
    stride = width * channels
    pixels = bytearray(stride * height)
    previous = bytearray(stride)
    for y in range(height):
        start = y * (stride + 1)
        kind = raw[start]
        row = bytearray(raw[start + 1 : start + 1 + stride])
        for x in range(stride):
            left = row[x - channels] if x >= channels else 0
            up = previous[x]
            up_left = previous[x - channels] if x >= channels else 0
            if kind == 1:
                row[x] = (row[x] + left) & 255
            elif kind == 2:
                row[x] = (row[x] + up) & 255
            elif kind == 3:
                row[x] = (row[x] + (left + up) // 2) & 255
            elif kind == 4:
                guess = left + up - up_left
                distances = (abs(guess - left), abs(guess - up), abs(guess - up_left))
                row[x] = (row[x] + (left, up, up_left)[distances.index(min(distances))]) & 255
        pixels[y * stride : (y + 1) * stride] = row
        previous = row
    return width, height, channels, bytes(pixels)


def image_of(result):
    images = [block for block in result["content"] if block.get("type") == "image"]
    return decode_png(base64.b64decode(images[0]["data"]))


def image_difference(first, second):
    """Mean difference of two images of the same size, from 0 to 255."""
    width, height, channels, pixels = first
    check((width, height) == second[:2], f"both screenshots are {width}x{height}")
    other = second[3]
    other_channels = second[2]
    total = 0
    samples = 0
    for y in range(0, height, 4):
        for x in range(0, width, 4):
            a = (y * width + x) * channels
            b = (y * width + x) * other_channels
            total += sum(abs(pixels[a + i] - other[b + i]) for i in range(3))
            samples += 3
    return total / samples


def find_type(tree, type_name):
    if tree.get("type") == type_name:
        return tree
    for child in tree.get("children", []):
        found = find_type(child, type_name)
        if found:
            return found
    return None


def check_file_being_written(mcp, project):
    print("Files still being written")
    # As Fornalha or Blender write a big model: half now, the rest a second
    # later. The editor must wait for the file to stop changing instead of
    # importing half a model.
    since = mcp.data("get_errors", {"limit": 1})["next"]
    model = project / "mcp_test" / "growing.gltf"
    text = triangle_gltf()
    half = len(text) // 2
    with model.open("w", encoding="utf-8") as file:
        file.write(text[:half])
    mcp.data("rescan_files")
    time.sleep(1.0)
    with model.open("a", encoding="utf-8") as file:
        file.write(text[half:])
    deadline = time.time() + 60
    imported = False
    while time.time() < deadline and not imported:
        time.sleep(0.25)
        state = mcp.data("get_editor_state")
        imported = (project / "mcp_test" / "growing.gltf.import").exists() and not (
            state["scanning"] or state["importing"]
        )
    check(imported, "the model was imported once it was whole")
    errors = [entry for entry in mcp.data("get_errors", {"since": since})["entries"] if entry["level"] == "error"]
    check(not errors, f"without import errors ({errors[0]['message'] if errors else ''})")
    model_node = mcp.data("create_node", {"scene": "res://mcp_test/growing.gltf"})
    check(model_node["type"] == "Node3D", "and it's instanced")


def wait_until_idle(mcp, timeout=60):
    deadline = time.time() + timeout
    while time.time() < deadline:
        state = mcp.data("get_editor_state")
        if not (state["scanning"] or state["importing"]):
            return
        time.sleep(0.05)
    raise Failure(f"the editor still scans or imports after {timeout} s")


def check_file_added_in_the_second_of_a_scan(mcp, project):
    print("A file added in the same second as a scan of its folder")
    # Folder times count whole seconds. A model added to a folder just after a
    # scan of it, in the same second, left the folder's time as the scan saw
    # it, and every later scan skipped the folder: the model was never
    # imported, even after rescan_files.
    folder = project / "mcp_test" / "same_second"
    folder.mkdir()
    mcp.data("rescan_files")
    wait_until_idle(mcp)
    time.sleep(3.0)  # Until the editor stops looking again at the new folder.
    wait_until_idle(mcp)
    model = folder / "late.gltf"
    for attempt in range(10):
        # Start right after a second begins, so that the rest fits in it.
        time.sleep(1.05 - time.time() % 1.0)
        (folder / f"before_{attempt}.txt").write_text("", encoding="utf-8")
        second = int(folder.stat().st_mtime)
        mcp.data("rescan_files")
        wait_until_idle(mcp, 10)
        if time.time() < second + 0.7:
            model.write_text(triangle_gltf(), encoding="utf-8")
            break
    check(model.exists(), "a scan fits in a second")
    check(int(folder.stat().st_mtime) == second, "the model was added in the same second as the scan")
    mcp.data("rescan_files")
    deadline = time.time() + 30
    imported = False
    while time.time() < deadline and not imported:
        time.sleep(0.25)
        state = mcp.data("get_editor_state")
        imported = (folder / "late.gltf.import").exists() and not (state["scanning"] or state["importing"])
    check(imported, "the model was found and imported")


def check_connections_and_imports(mcp, project, window):
    print("Kept-alive connection and imports")
    kept = KeptAlive(mcp)
    for _ in range(300):
        kept.rpc("ping")
    check(True, "300 requests on one connection, none dropped")
    check(kept.headers.get("keep-alive") == "timeout=110", "the server says how long it keeps idle connections")

    # Textures that take some seconds to import, while tools are called. With a
    # window, the editor's progress dialog keeps the server answering during
    # the import, and the tools that need the editor's files answer that it's
    # busy. Headless, the editor prints its progress instead, and the requests
    # wait for the import to end. Either way, no connection is dropped.
    folder = project / "mcp_test" / "noise"
    folder.mkdir(parents=True)
    count = 16
    for index in range(count):
        write_noise_png(folder / f"noise_{index}.png", 1024)
    write_triangle_gltf(project / "mcp_test" / "triangle.gltf")
    write_character_gltf(project / "mcp_test" / "character.gltf")
    kept.call("rescan_files")
    busy = 0
    importing_seen = False
    imported = False
    deadline = time.time() + 180
    while time.time() < deadline:
        result = kept.call("get_scene_tree")
        if result["isError"]:
            text = result["content"][0]["text"]
            if (result.get("structuredContent") or {}).get("busy") != "importing":
                raise Failure(f"get_scene_tree failed during the import: {text[:500]}")
            busy += 1
        state = kept.call("get_editor_state")["structuredContent"]
        importing_seen = importing_seen or state["importing"]
        imported = (
            (project / "mcp_test" / "triangle.gltf.import").exists()
            and (project / "mcp_test" / "character.gltf.import").exists()
            and all((folder / f"noise_{index}.png.import").exists() for index in range(count))
        )
        if imported and not state["importing"] and not state["scanning"] and not result["isError"]:
            break
        time.sleep(0.05)
    check(imported, f"the {count} textures and two models were imported")
    if window:
        check(importing_seen, "get_editor_state said the editor was importing")
        check(busy > 0, f"get_scene_tree answered {busy} times that the editor was busy importing")
    check(not kept.call("get_scene_tree")["isError"], "after the import, the tools work again")
    kept.close()

    print("3D models")
    model = mcp.data("create_node", {"scene": "res://mcp_test/triangle.gltf", "properties": {"position": [0, 0, -3]}})
    check(model["node"] == "Triangle" and model["type"] == "Node3D", "a glTF model is instanced as a scene")
    check(
        find_node(mcp.data("get_scene_tree")["root"], "Triangle")["scene"] == "res://mcp_test/triangle.gltf",
        "the tree shows the model's file",
    )
    _, text = mcp.call("create_node", {"scene": "res://mcp_test/noise/noise_0.png"}, expect_error=True)
    check("CompressedTexture2D" in text, "a texture isn't instanced, and the error says what it is")
    write_triangle_gltf(project / "mcp_test" / "late.gltf")
    _, text = mcp.call("create_node", {"scene": "res://mcp_test/late.gltf"}, expect_error=True)
    check("rescan_files" in text, "a model not imported yet asks for rescan_files")

    print("Inside an instanced character")
    character = mcp.data(
        "create_node", {"scene": "res://mcp_test/character.gltf", "properties": {"position": [3, 0, -3]}}
    )
    lyra = find_node(mcp.data("get_scene_tree")["root"], character["node"])
    check("children" not in lyra, "by default, the tree doesn't list what's inside the model")
    tree = mcp.data("get_scene_tree", {"include_instances": True})
    lyra = find_node(tree["root"], character["node"])
    player = find_type(lyra, "AnimationPlayer")
    skeleton = find_type(lyra, "Skeleton3D")
    check(player is not None and skeleton is not None, "include_instances lists its AnimationPlayer and Skeleton3D")
    check(player.get("in_instance") is True and "in_instance" not in lyra, "marked in_instance, unlike the instance")
    check("walk" in player.get("animations", []), f"with the animation names ({player.get('animations')})")
    check("Hips" in skeleton.get("bones", []), f"and the bone names ({skeleton.get('bones')})")
    properties = mcp.data(
        "get_node_properties", {"node": player["path"], "properties": ["playback_default_blend_time"]}
    )
    check("playback_default_blend_time" in properties["properties"], "get_node_properties reads a node inside it")
    _, text = mcp.call(
        "set_node_properties", {"node": player["path"], "properties": {"speed_scale": 2}}, expect_error=True
    )
    check("instanced scene" in text, "but set_node_properties doesn't change it")


def node_property(mcp, node, name):
    return mcp.data("get_node_properties", {"node": node, "properties": [name]})["properties"][name]


def check_run_script(mcp, project):
    print("Scripts run by the agent")
    mcp.data("create_node", {"type": "Node3D", "name": "ToFree"})
    (project / "mcp_test" / "data.json").write_text('{"version": 1}', encoding="utf-8")
    (project / "mcp_test" / "old.txt").write_text("old", encoding="utf-8")
    time.sleep(1.1)

    result, text = mcp.call("run_script", {"source": RUN_LINES})
    run = result.get("structuredContent") or json.loads(text)
    check(run["form"] == "lines" and run["errors"] == [], "plain lines of code ran without errors")
    check(run["returned"] == {"children": run["returned"]["children"]}, f"and returned a value ({run['returned']})")
    check("ERETHEA_RUN_LINES 2" in run["output"], "the result has what it printed")
    nodes = run["nodes"]
    check(nodes["added"] == ["Marker"] and nodes.get("owners_set") == 1, "the added node got the scene as owner")
    check(nodes["removed"] == ["ToFree"], "the freed node is listed")
    check(
        any(entry["node"] == "Box" and "transform" in entry["properties"] for entry in nodes["changed"]),
        f"Box's transform changed ({nodes['changed']})",
    )
    files = {entry["path"]: entry["change"] for entry in run["files"]}
    check(
        files
        == {
            "res://mcp_test/notes.txt": "created",
            "res://mcp_test/data.json": "modified",
            "res://mcp_test/old.txt": "deleted",
        },
        f"the files it created, changed and deleted ({files})",
    )
    check(run["undo"] == "MCP: run_script", "all of it is one undoable action")
    check(node_property(mcp, "Box", "position") == "Vector3(0, 2, 0)", "Box moved up")

    undone = mcp.data("undo")
    check(undone["undone"] == "MCP: run_script", "undo undoes the script")
    check(node_property(mcp, "Box", "position") == "Vector3(0, 0.5, 0)", "Box is back")
    tree = mcp.data("get_scene_tree")["root"]
    check(find_node(tree, "Marker") is None and find_node(tree, "ToFree") is not None, "Marker is gone, ToFree is back")
    check(not (project / "mcp_test" / "notes.txt").exists(), "notes.txt is gone")
    check(
        (project / "mcp_test" / "data.json").read_text(encoding="utf-8") == '{"version": 1}', "data.json is as before"
    )
    check((project / "mcp_test" / "old.txt").read_text(encoding="utf-8") == "old", "old.txt is back")
    redone = mcp.data("redo")
    check(redone["redone"] == "MCP: run_script", "redo does it again")
    tree = mcp.data("get_scene_tree")["root"]
    check(find_node(tree, "Marker") is not None and find_node(tree, "ToFree") is None, "Marker is back, ToFree gone")
    check(node_property(mcp, "Box", "position") == "Vector3(0, 2, 0)", "Box is up again")
    check(
        (project / "mcp_test" / "notes.txt").exists() and not (project / "mcp_test" / "old.txt").exists(), "files too"
    )
    mcp.data("undo")

    result, text = mcp.call("run_script", {"source": RUN_EDITOR_SCRIPT}, expect_error=True)
    run = result.get("structuredContent") or json.loads(text)
    check(run["form"] == "editor_script" and "ERETHEA_EDITOR_SCRIPT Main" in run["output"], "an EditorScript ran")
    check(
        run["errors"] and run["errors"][0].get("line") == 6,
        f"its error points at its own line 6 ({run['errors'][:1]})",
    )
    check(run["undo"] is None, "it changed nothing, so there's nothing to undo")
    result, text = mcp.call("run_script", {"source": "var = 1"}, expect_error=True)
    run = result.get("structuredContent") or json.loads(text)
    check(run["ran"] is False and run["errors"][0]["line"] == 1, "code that doesn't compile doesn't run")
    _, text = mcp.call("run_script", {"source": "extends Node\nfunc _ready():\n\tpass\n"}, expect_error=True)
    check("EditorScript" in text, "a script of another kind is refused, and the error says which kinds run")

    # A SceneTree script, run as with --script, writes an open scene's file:
    # the editor reloads it.
    mcp.data("create_scene", {"path": "res://mcp_test/built.tscn"})
    mcp.data("write_script", {"path": "res://mcp_test/montar.gd", "source": RUN_SCENE_TREE})
    time.sleep(1.1)
    result, text = mcp.call("run_script", {"path": "res://mcp_test/montar.gd"}, timeout=90)
    run = result.get("structuredContent") or json.loads(text)
    check(run["form"] == "scene_tree" and run["exit_code"] == 0, "a SceneTree script ran in a separate process")
    check("ERETHEA_SCENE_TREE_SCRIPT done" in run["output"], "with its output")
    files = {entry["path"]: entry["change"] for entry in run["files"]}
    check(files == {"res://mcp_test/built.tscn": "modified"}, f"it wrote built.tscn ({files})")
    check(run.get("scenes_reloaded") == ["res://mcp_test/built.tscn"], "which the editor reloads")
    deadline = time.time() + 20
    built = None
    while time.time() < deadline and not built:
        time.sleep(0.5)
        built = find_node(mcp.data("get_scene_tree")["root"], "Mesh")
    check(built is not None, "the open scene shows what the script built")
    check(mcp.data("undo")["undone"] == "MCP: run_script", "and undo puts the file back")
    check("Mesh" not in (project / "mcp_test" / "built.tscn").read_text(encoding="utf-8"), "as it was")
    mcp.data("open_scene", {"path": "res://mcp_test/main.tscn"})


def wait_until_ready(mcp, editor, timeout):
    deadline = time.time() + timeout
    while time.time() < deadline:
        if editor.poll() is not None:
            raise Failure(f"the editor exited with code {editor.returncode} before its MCP server answered")
        try:
            status, _, payload = mcp.http("GET", "/status", timeout=5)
            if status == 200 and json.loads(payload).get("ready"):
                return json.loads(payload)
        except OSError:
            pass
        time.sleep(1)
    raise Failure(f"the MCP server didn't answer within {timeout} s")


def find_node(tree, name):
    if tree.get("name") == name:
        return tree
    for child in tree.get("children", []):
        found = find_node(child, name)
        if found:
            return found
    return None


def save_screenshot(result, out, name):
    images = [block for block in result["content"] if block.get("type") == "image"]
    check(len(images) == 1 and images[0]["mimeType"] == "image/png", f"{name}: one PNG image")
    png = base64.b64decode(images[0]["data"])
    check(png.startswith(b"\x89PNG\r\n\x1a\n"), f"{name}: valid PNG data ({len(png)} bytes)")
    (out / f"{name}.png").write_bytes(png)


def run_checks(mcp, project, window, out):
    print("Security")
    status, _, _ = mcp.http("POST", "/mcp", {"jsonrpc": "2.0", "id": 1, "method": "ping"}, {"Host": "example.com"})
    check(status == 403, "a request for another host is refused")
    status, _, _ = mcp.http(
        "POST", "/mcp", {"jsonrpc": "2.0", "id": 1, "method": "ping"}, {"Origin": "https://example.com"}
    )
    check(status == 403, "a request from a web page is refused")
    status, _, _ = mcp.http("GET", "/mcp")
    check(status == 405, "GET /mcp is refused (no server-sent events)")

    print("Session")
    reply = mcp.rpc(
        "initialize",
        {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "test_mcp.py", "version": "1"}},
    )
    check(reply["result"]["serverInfo"]["name"] == "erethea", "the server is Erethea")
    check(reply["result"]["protocolVersion"] == "2025-06-18", "protocol version 2025-06-18")
    check(mcp.session and len(mcp.session) == 32, "a session id")
    status, _, _ = mcp.http("POST", "/mcp", {"jsonrpc": "2.0", "method": "notifications/initialized"})
    check(status == 202, "notifications are accepted")
    tools = {tool["name"] for tool in mcp.rpc("tools/list")["result"]["tools"]}
    check(tools == EXPECTED_TOOLS, f"{len(tools)} tools")
    status, _, payload = mcp.http(
        "POST",
        "/mcp",
        [
            {"jsonrpc": "2.0", "id": 100, "method": "ping"},
            {"jsonrpc": "2.0", "id": 101, "method": "tools/call", "params": {"name": "get_editor_state"}},
        ],
    )
    check(status == 200 and len(json.loads(payload)) == 2, "a batch gets two answers")

    print("Editor state")
    state = mcp.data("get_editor_state")
    check(state["project_name"] == "Erethea MCP Test", "the test project is open")
    check(state["playing"] is False, "the game isn't running")
    check(state["headless"] is (not window), f"headless is {not window}")

    print("Scenes")
    mcp.data("create_scene", {"path": "res://mcp_test/enemy.tscn", "root_type": "CharacterBody3D"})
    created = mcp.data("create_scene", {"path": "mcp_test/main.tscn"})
    check(
        created["scene"] == "res://mcp_test/main.tscn" and created["root"] == "Main",
        "main.tscn created with its root Main",
    )
    mcp.call("create_scene", {"path": "res://mcp_test/main.tscn"}, expect_error=True)
    print("  ok: an existing scene isn't overwritten")
    mcp.call("open_scene", {"path": "res://mcp_test/nothing.tscn"}, expect_error=True)
    print("  ok: a missing scene can't be opened")
    check(
        mcp.data("open_scene", {"path": "res://mcp_test/main.tscn"})["scene"] == "res://mcp_test/main.tscn",
        "main.tscn is open",
    )

    print("Nodes")
    box = mcp.data(
        "create_node",
        {
            "type": "MeshInstance3D",
            "name": "Box",
            "properties": {"mesh": {"type": "BoxMesh", "properties": {"size": [2, 1, 1]}}, "position": [0, 1, 0]},
        },
    )
    check(box["node"] == "Box" and box["type"] == "MeshInstance3D", "Box created")
    mcp.data(
        "create_node",
        {"type": "Camera3D", "name": "Camera", "properties": {"position": [0, 2, 5], "rotation_degrees": [-15, 0, 0]}},
    )
    mcp.data("create_node", {"type": "DirectionalLight3D", "properties": {"rotation_degrees": "Vector3(-45, 30, 0)"}})
    changed = mcp.data(
        "set_node_properties",
        {
            "node": "Box",
            "properties": {"position": "Vector3(0, 0.5, 0)", "rotation_degrees": [0, 45, 0], "visible": True},
        },
    )
    check(changed["properties"]["position"] == "Vector3(0, 0.5, 0)", "set_node_properties returns the new values")
    _, text = mcp.call("set_node_properties", {"node": "Box", "properties": {"nope": 1}}, expect_error=True)
    check("nope" in text, "an unknown property is refused")
    _, text = mcp.call("set_node_properties", {"node": "Box", "properties": {"position": [1, 2]}}, expect_error=True)
    check("Vector3" in text, "a wrong value is refused with an example")
    properties = mcp.data("get_node_properties", {"node": "Box", "properties": ["position", "mesh"]})["properties"]
    check(properties["position"] == "Vector3(0, 0.5, 0)", "get_node_properties reads the position")
    check(properties["mesh"] == {"type": "BoxMesh"}, "the mesh is a BoxMesh")
    enemy = mcp.data("create_node", {"scene": "res://mcp_test/enemy.tscn", "properties": {"position": [3, 0, 0]}})
    check(enemy["node"] == "Enemy" and enemy["type"] == "CharacterBody3D", "enemy.tscn instanced")
    mcp.data("create_node", {"type": "Node3D", "name": "Temporary"})
    mcp.data("delete_node", {"node": "Temporary"})
    mcp.call("delete_node", {"node": "."}, expect_error=True)
    print("  ok: the root can't be deleted")
    mcp.call("create_node", {"type": "EditorPlugin"}, expect_error=True)
    print("  ok: editor classes can't be added")
    tree = mcp.data("get_scene_tree")
    check(find_node(tree["root"], "Temporary") is None, "Temporary was deleted")
    check(
        find_node(tree["root"], "Enemy")["scene"] == "res://mcp_test/enemy.tscn", "the tree shows the instanced scene"
    )

    print("Scripts")
    result, _ = mcp.call(
        "write_script", {"path": "res://mcp_test/broken.gd", "source": BROKEN_SCRIPT}, expect_error=True
    )
    errors = result["structuredContent"]["errors"]
    check(
        errors and errors[0]["line"] == 3,
        f"the broken script's error is on line 3 ({errors[0]['message'] if errors else ''})",
    )
    written = mcp.data("write_script", {"path": "res://mcp_test/box.gd", "source": BOX_SCRIPT})
    check(written["valid"] is True, "box.gd has no errors")
    mcp.data("attach_script", {"node": "Box", "path": "res://mcp_test/box.gd"})
    mcp.call("attach_script", {"node": "Camera", "path": "res://mcp_test/box.gd"}, expect_error=True)
    print("  ok: a script for another type is refused")
    check(
        find_node(mcp.data("get_scene_tree")["root"], "Box").get("script") == "res://mcp_test/box.gd", "Box has box.gd"
    )

    print("Saving")
    mcp.data("save_scene")
    saved = (project / "mcp_test" / "main.tscn").read_text(encoding="utf-8")
    check(
        "BoxMesh" in saved and "box.gd" in saved and "enemy.tscn" in saved,
        "main.tscn on disk has the mesh, the script and the instance",
    )
    check((project / "mcp_test" / "box.gd").read_text(encoding="utf-8") == BOX_SCRIPT, "box.gd on disk")

    check_connections_and_imports(mcp, project, window)
    check_file_being_written(mcp, project)
    check_file_added_in_the_second_of_a_scan(mcp, project)
    check_run_script(mcp, project)

    print("Checks before export")
    report = mcp.data("check_export")
    check(
        report["fornalha_project"] is False and report["errors"] == 0 and report["warnings"] == 0,
        "nothing to fix in a plain project with no assets",
    )
    mcp.call("check_export", {"preset": "Windows"}, expect_error=True)
    print("  ok: an unknown export preset is refused")

    print("Scenes from game.project.json")
    _, text = mcp.call("build_fornalha_scenes", {}, expect_error=True)
    check("game.project.json" in text, "a plain project has none to build")

    print("Game")
    mcp.call("run_game", {}, expect_error=True)
    print("  ok: without a main scene, run_game asks for one")
    if not window:
        mcp.call("take_screenshot", {"target": "editor"}, expect_error=True)
        print("  ok: a headless editor has nothing to capture")
    run = mcp.data("run_game", {"scene": "res://mcp_test/main.tscn", "headless": not window})
    check(run["playing"] is True, "the game runs")
    started = False
    game_error = None
    deadline = time.time() + 90
    while time.time() < deadline and not (started and game_error):
        log = mcp.data("get_errors", {"since": run["errors_since"], "include_output": True})
        for entry in log["entries"]:
            if entry["source"] == "game" and "ERETHEA_MCP_GAME_STARTED" in entry["message"]:
                started = True
            if entry["source"] == "game" and entry["level"] == "error" and "ERETHEA_MCP_GAME_ERROR" in entry["message"]:
                game_error = entry
        time.sleep(0.5)
    check(started, "get_errors has the game's print")
    check(game_error is not None, "get_errors has the game's error")
    check(
        game_error.get("file") == "res://mcp_test/box.gd" and game_error.get("line") == 6,
        f"the error points at box.gd:6 ({game_error.get('file')}:{game_error.get('line')})",
    )
    only_errors = mcp.data("get_errors", {"since": run["errors_since"]})
    check(all(entry["level"] != "output" for entry in only_errors["entries"]), "without include_output, no prints")

    if window:
        time.sleep(2)
        result, _ = mcp.call("take_screenshot", {"target": "game", "max_size": 800}, timeout=30)
        save_screenshot(result, out, "game")
        result, _ = mcp.call("take_screenshot", {"target": "editor"}, timeout=30)
        save_screenshot(result, out, "editor")
    else:
        _, text = mcp.call("take_screenshot", {"target": "game"}, expect_error=True, timeout=30)
        check("headless" in text, "a headless game sends no screenshot, and the error says why")

    stopped = mcp.data("stop_game")
    check(stopped["playing"] is False and stopped["was_playing"] is True, "the game stopped")
    check(mcp.data("get_editor_state")["playing"] is False, "the editor knows")
    _, text = mcp.call("take_screenshot", {"target": "game", "camera_position": [0, 1, 3]}, expect_error=True)
    check('"3d"' in text, "the camera options are only for the editor's 3D view")
    if window:
        result, _ = mcp.call("take_screenshot", {"target": "3d"}, timeout=30)
        save_screenshot(result, out, "editor_3d")
        # Up close to the box, from the front, then from above.
        close, text = mcp.call(
            "take_screenshot", {"camera_position": [0, 0.8, 2.2], "camera_target": [0, 0.5, 0]}, timeout=30
        )
        save_screenshot(close, out, "editor_3d_close")
        check(
            "from Vector3(0, 0.8, 2.2) looking at Vector3(0, 0.5, 0)" in text,
            f"the camera went where asked ({text})",
        )
        above, _ = mcp.call(
            "take_screenshot", {"camera_position": "Vector3(0, 12, 0.01)", "camera_target": [0, 0, 0]}, timeout=30
        )
        save_screenshot(above, out, "editor_3d_above")
        difference = image_difference(image_of(close), image_of(above))
        check(difference > 8, f"the two views differ ({difference:.1f} of 255 on average)")
        again, _ = mcp.call("take_screenshot", {"target": "3d"}, timeout=30)
        stays = image_difference(image_of(above), image_of(again))
        check(stays < difference / 4, f"and the view stays where it was put ({stays:.1f} of 255)")
        _, text = mcp.call(
            "take_screenshot", {"camera_position": [1, 1, 1], "camera_target": [1, 1, 1]}, expect_error=True
        )
        check("same point" in text, "a camera can't look at itself")

    print("Test mode")
    # Asking for screenshots asks for a window. Without one, the report says
    # that nothing was drawn.
    arguments = {"scene": "res://mcp_test/main.tscn", "seconds": 2}
    if window:
        arguments["screenshots"] = [1.0]
    else:
        arguments["headless"] = True
    result, text = mcp.call("run_test", arguments, timeout=90)
    report = result.get("structuredContent") or json.loads(text)
    check(report["headless"] is (not window), f"the game ran {'in a window' if window else 'headless'}")
    if window:
        check("note" not in report, "in a window, no note about drawing")
    else:
        check("headless" in report.get("note", ""), "the report says a headless game draws nothing")
    check(report["finished"] and report["ended"] == "time", f"the game played its {report['seconds']} s")
    check(report["fps"]["frames"] > 0, f"at {report['fps'].get('average_fps')} FPS")
    error = next((entry for entry in report["errors"] if entry["message"] == "ERETHEA_MCP_GAME_ERROR"), None)
    check(
        error is not None and error.get("script_file") == "res://mcp_test/box.gd",
        "the report has the game's error, in box.gd",
    )
    check(report["passed"] is False, "so the test didn't pass")
    if window:
        save_screenshot(result, out, "test")

    print("End of session")
    status, _, _ = mcp.http("DELETE", "/mcp")
    check(status == 204, "the session is closed")
    status, _, _ = mcp.http("POST", "/mcp", {"jsonrpc": "2.0", "id": 1, "method": "ping"})
    check(status == 404, "the closed session is unknown")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("editor", help="the Erethea editor's executable")
    parser.add_argument("--window", action="store_true", help="run the editor with a window and check the screenshots")
    parser.add_argument("--out", default="mcp_test_output", help="folder for the screenshots and the editor's log")
    parser.add_argument("--port", type=int, default=11491)
    parser.add_argument("--timeout", type=int, default=300, help="seconds to wait for the editor to start")
    arguments = parser.parse_args()

    out = Path(arguments.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix="erethea_mcp_"))
    project = work / "project"
    shutil.copytree(HERE / "project", project)

    environment = dict(os.environ, ERETHEA_MCP_PORT=str(arguments.port))
    command = [str(Path(arguments.editor).resolve()), "--editor", "--path", str(project), "--audio-driver", "Dummy"]
    if not arguments.window:
        command.append("--headless")
    log_path = out / "editor.log"
    print("Running:", " ".join(command))

    failure = None
    with open(log_path, "w", encoding="utf-8", errors="replace") as log:
        editor = subprocess.Popen(
            command, env=environment, stdout=log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL
        )
        try:
            mcp = Mcp(arguments.port)
            status = wait_until_ready(mcp, editor, arguments.timeout)
            print(f"MCP server ready: {status['mcp']} ({status['version']})")
            run_checks(mcp, project, arguments.window, out)
        except (Failure, OSError, KeyError, TypeError, ValueError) as error:
            failure = error
        finally:
            editor.terminate()
            try:
                editor.wait(15)
            except subprocess.TimeoutExpired:
                editor.kill()
                editor.wait()

    log_text = log_path.read_text(encoding="utf-8", errors="replace")
    mcp_lines = [line for line in log_text.splitlines() if "Erethea MCP" in line]
    print("\nEditor log lines about MCP:\n" + "\n".join(mcp_lines))
    shutil.rmtree(work, ignore_errors=True)
    if failure:
        print("\nLast lines of the editor's log:\n" + "\n".join(log_text.splitlines()[-80:]))
        print(f"\nFAILED: {failure}")
        return 1
    print("\nERETHEA_MCP_OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())

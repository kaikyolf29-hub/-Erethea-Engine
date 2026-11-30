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
import math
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
    "create_animation",
    "check_scene",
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


# A small humanoid with the Fornalha's bone names: name, parent, translation
# from the parent and rest rotation (x, y, z, w). It stands in a T pose, faces
# +Z, and its left is +X. The left upper arm's rest is turned as model
# programs turn bones (its Y along the arm), the right one's isn't.
HUMANOID_BONES = [
    ("Root", None, (0, 0, 0), (0, 0, 0, 1)),
    ("pelvis", "Root", (0, 1.0, 0), (0, 0, 0, 1)),
    ("spine_01", "pelvis", (0, 0.15, 0), (0, 0, 0, 1)),
    ("neck_01", "spine_01", (0, 0.35, 0), (0, 0, 0, 1)),
    ("head", "neck_01", (0, 0.1, 0), (0, 0, 0, 1)),
    ("clavicle_l", "spine_01", (0.05, 0.3, 0), (0, 0, 0, 1)),
    ("upperarm_l", "clavicle_l", (0.15, 0, 0), (0, 0, -0.7071068, 0.7071068)),
    ("lowerarm_l", "upperarm_l", (0, 0.3, 0), (0, 0, 0, 1)),
    ("hand_l", "lowerarm_l", (0, 0.25, 0), (0, 0, 0, 1)),
    ("clavicle_r", "spine_01", (-0.05, 0.3, 0), (0, 0, 0, 1)),
    ("upperarm_r", "clavicle_r", (-0.15, 0, 0), (0, 0, 0, 1)),
    ("lowerarm_r", "upperarm_r", (-0.3, 0, 0), (0, 0, 0, 1)),
    ("hand_r", "lowerarm_r", (-0.25, 0, 0), (0, 0, 0, 1)),
    ("thigh_l", "pelvis", (0.1, -0.05, 0), (0, 0, 0, 1)),
    ("calf_l", "thigh_l", (0, -0.45, 0), (0, 0, 0, 1)),
    ("foot_l", "calf_l", (0, -0.42, 0), (0, 0, 0, 1)),
    ("thigh_r", "pelvis", (-0.1, -0.05, 0), (0, 0, 0, 1)),
    ("calf_r", "thigh_r", (0, -0.45, 0), (0, 0, 0, 1)),
    ("foot_r", "calf_r", (0, -0.42, 0), (0, 0, 0, 1)),
]


def quat_multiply(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (
        aw * bx + ax * bw + ay * bz - az * by,
        aw * by - ax * bz + ay * bw + az * bx,
        aw * bz + ax * by - ay * bx + az * bw,
        aw * bw - ax * bx - ay * by - az * bz,
    )


def quat_rotate(q, v):
    x, y, z, w = q
    turned = quat_multiply(quat_multiply(q, (v[0], v[1], v[2], 0)), (-x, -y, -z, w))
    return turned[:3]


def add(a, b):
    return tuple(a[i] + b[i] for i in range(3))


def normalized(v):
    length = sum(c * c for c in v) ** 0.5
    return tuple(c / length for c in v)


def humanoid_globals():
    """Global place and rotation of each bone at rest."""
    places = {}
    for name, parent, translation, rotation in HUMANOID_BONES:
        if parent is None:
            places[name] = (translation, rotation)
        else:
            parent_place, parent_rotation = places[parent]
            places[name] = (
                add(parent_place, quat_rotate(parent_rotation, translation)),
                quat_multiply(parent_rotation, rotation),
            )
    return places


def write_humanoid_gltf(path):
    """The humanoid, with a wide quad on each arm bone, on the spine and on the
    legs, bound to them, so that screenshots show where the arms are, and an
    idle animation, parado, so that it has an AnimationPlayer."""
    places = humanoid_globals()
    names = [bone[0] for bone in HUMANOID_BONES]
    positions = []
    joints = []
    for bone, child in [
        ("upperarm_l", "lowerarm_l"),
        ("lowerarm_l", "hand_l"),
        ("upperarm_r", "lowerarm_r"),
        ("lowerarm_r", "hand_r"),
        ("spine_01", "neck_01"),
        ("thigh_l", "foot_l"),
        ("thigh_r", "foot_r"),
    ]:
        start, end = places[bone][0], places[child][0]
        along = normalized(tuple(end[i] - start[i] for i in range(3)))
        # Across the bone, in the plane that faces the front (+Z).
        across = (-along[1] * 0.08, along[0] * 0.08, 0)
        corners = [
            add(start, across),
            add(start, tuple(-c for c in across)),
            add(end, across),
            add(end, tuple(-c for c in across)),
        ]
        for a, b, c in [(0, 1, 2), (2, 1, 3)]:
            positions += [corners[a], corners[b], corners[c]]
            joints += [names.index(bone)] * 3
    count = len(positions)
    inverse_binds = []
    for name in names:
        place, rotation = places[name]
        x, y, z, w = rotation
        # Rotation matrix (columns) of the inverse: the transpose.
        matrix = [
            [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
            [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
            [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)],
        ]
        inverse = [[matrix[j][i] for j in range(3)] for i in range(3)]
        moved = [-sum(inverse[i][j] * place[j] for j in range(3)) for i in range(3)]
        inverse_binds += [inverse[0][0], inverse[1][0], inverse[2][0], 0]
        inverse_binds += [inverse[0][1], inverse[1][1], inverse[2][1], 0]
        inverse_binds += [inverse[0][2], inverse[1][2], inverse[2][2], 0]
        inverse_binds += [moved[0], moved[1], moved[2], 1]
    data = b"".join([
        b"".join(struct.pack("<3f", *p) for p in positions),
        b"".join(struct.pack("<4B", j, 0, 0, 0) for j in joints),
        struct.pack(f"<{count * 4}f", *([1, 0, 0, 0] * count)),
        struct.pack(f"<{len(inverse_binds)}f", *inverse_binds),
        struct.pack("<2f", 0, 1),  # Times of the idle animation.
        struct.pack("<6f", 0, 1, 0, 0, 1.02, 0),  # The hips breathe.
    ])
    sizes = [count * 12, count * 4, count * 16, len(inverse_binds) * 4, 8, 24]
    views = []
    offset = 0
    for size in sizes:
        views.append({"buffer": 0, "byteOffset": offset, "byteLength": size})
        offset += size
    nodes = [{"name": "Hero", "children": [1, len(names) + 1]}]
    for name, parent, translation, rotation in HUMANOID_BONES:
        node = {"name": name, "translation": list(translation), "rotation": list(rotation)}
        children = [names.index(other[0]) + 1 for other in HUMANOID_BONES if other[1] == name]
        if children:
            node["children"] = children
        nodes.append(node)
    nodes.append({"name": "Body", "mesh": 0, "skin": 0})
    low = [min(p[i] for p in positions) for i in range(3)]
    high = [max(p[i] for p in positions) for i in range(3)]
    model = {
        "asset": {"version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": nodes,
        "skins": [{"joints": list(range(1, len(names) + 1)), "inverseBindMatrices": 3, "skeleton": 1}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "JOINTS_0": 1, "WEIGHTS_0": 2}}]}],
        "animations": [
            {
                "name": "parado",
                "channels": [{"sampler": 0, "target": {"node": names.index("pelvis") + 1, "path": "translation"}}],
                "samplers": [{"input": 4, "output": 5}],
            }
        ],
        "buffers": [
            {"byteLength": len(data), "uri": "data:application/octet-stream;base64," + base64.b64encode(data).decode()}
        ],
        "bufferViews": views,
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": count, "type": "VEC3", "min": low, "max": high},
            {"bufferView": 1, "componentType": 5121, "count": count, "type": "VEC4"},
            {"bufferView": 2, "componentType": 5126, "count": count, "type": "VEC4"},
            {"bufferView": 3, "componentType": 5126, "count": len(names), "type": "MAT4"},
            {"bufferView": 4, "componentType": 5126, "count": 2, "type": "SCALAR", "min": [0], "max": [1]},
            {"bufferView": 5, "componentType": 5126, "count": 2, "type": "VEC3"},
        ],
    }
    path.write_text(json.dumps(model, indent=1), encoding="utf-8")


def read_glb(path):
    """The JSON and the binary chunk of a .glb file."""
    data = path.read_bytes()
    magic, _, length = struct.unpack_from("<III", data, 0)
    check(magic == 0x46546C67, f"{path.name} is a binary glTF")
    offset = 12
    model = None
    binary = b""
    while offset < length:
        chunk_length, chunk_type = struct.unpack_from("<II", data, offset)
        body = data[offset + 8 : offset + 8 + chunk_length]
        if chunk_type == 0x4E4F534A:
            model = json.loads(body)
        elif chunk_type == 0x004E4942:
            binary = body
        offset += 8 + chunk_length
    return model, binary


def accessor_values(model, binary, index):
    accessor = model["accessors"][index]
    view = model["bufferViews"][accessor["bufferView"]]
    size = {"SCALAR": 1, "VEC3": 3, "VEC4": 4}[accessor["type"]]
    if accessor["componentType"] != 5126:
        raise Failure(f"accessor {index} of the clip isn't in floats")
    start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
    stride = view.get("byteStride", 4 * size)
    return [struct.unpack_from(f"<{size}f", binary, start + i * stride) for i in range(accessor["count"])]


def clip_places(model, binary, seconds):
    """Global place of each node of a glTF clip at a time of its animation."""
    animated = {}
    animation = model["animations"][0]
    for channel in animation["channels"]:
        sampler = animation["samplers"][channel["sampler"]]
        times = accessor_values(model, binary, sampler["input"])
        values = accessor_values(model, binary, sampler["output"])
        frame = min(range(len(times)), key=lambda i: abs(times[i][0] - seconds))
        animated[(channel["target"]["node"], channel["target"]["path"])] = values[frame]
    parents = {}
    for index, node in enumerate(model["nodes"]):
        for child in node.get("children", []):
            parents[child] = index
    places = {}

    def place_of(index):
        if index in places:
            return places[index]
        node = model["nodes"][index]
        translation = animated.get((index, "translation"), node.get("translation", (0, 0, 0)))
        rotation = animated.get((index, "rotation"), node.get("rotation", (0, 0, 0, 1)))
        if index in parents:
            parent_place, parent_rotation = place_of(parents[index])
            places[index] = (
                add(parent_place, quat_rotate(parent_rotation, translation)),
                quat_multiply(parent_rotation, rotation),
            )
        else:
            places[index] = (tuple(translation), tuple(rotation))
        return places[index]

    return {node["name"]: place_of(index)[0] for index, node in enumerate(model["nodes"])}


def check_direction(places, start, end, expected, what):
    direction = normalized(tuple(places[end][i] - places[start][i] for i in range(3)))
    error = max(abs(direction[i] - expected[i]) for i in range(3))
    check(error < 0.03, f"{what}: {start} points to ({direction[0]:.2f}, {direction[1]:.2f}, {direction[2]:.2f})")


def wait_imported(mcp, path, timeout=120):
    mcp.call("rescan_files")
    deadline = time.time() + timeout
    state = {}
    while time.time() < deadline:
        state = mcp.data("get_editor_state")
        if Path(str(path) + ".import").exists() and not state.get("importing") and not state.get("scanning"):
            return
        time.sleep(0.25)
    raise Failure(
        f"{path.name} wasn't imported within {timeout} s (scanning {state.get('scanning')}, importing {state.get('importing')})"
    )


# A doll made in the scene: a skeleton of three bones and its AnimationPlayer.
DOLL_LINES = """var doll = Skeleton3D.new()
doll.name = "Doll"
doll.add_bone("hips")
doll.add_bone("arm_l")
doll.add_bone("hand_l")
doll.set_bone_parent(1, 0)
doll.set_bone_parent(2, 1)
doll.set_bone_rest(0, Transform3D(Basis(), Vector3(0, 1, 0)))
doll.set_bone_rest(1, Transform3D(Basis(), Vector3(0.2, 0.4, 0)))
doll.set_bone_rest(2, Transform3D(Basis(), Vector3(0.5, 0, 0)))
doll.reset_bone_poses()
doll.position = Vector3(-4, 0, -4)
scene.add_child(doll)
var player = AnimationPlayer.new()
player.name = "Player"
doll.add_child(player)
"""


def check_create_animation(mcp, project, window, out):
    print("Animations from key poses")
    write_humanoid_gltf(project / "mcp_test" / "humanoid.gltf")
    wait_imported(mcp, project / "mcp_test" / "humanoid.gltf")
    hero = mcp.data("create_node", {"scene": "res://mcp_test/humanoid.gltf", "properties": {"position": [0, 0, -6]}})
    name = hero["node"]
    keys = [
        {
            "time": 0,
            "bones": {name: {"rest": True} for name in ("upperarm_l", "upperarm_r", "spine_01", "pelvis")},
        },
        {
            "time": 1,
            "bones": {
                "spine_01": {"rotate": [20, 0, 0]},
                "upperarm_l": {"point": [0, 1, 0]},
                "upperarm_r": {"point": [0, 0, 1], "twist": 30},
                "pelvis": {"move": [0, -0.1, 0]},
            },
        },
    ]
    made = mcp.data(
        "create_animation", {"character": name, "name": "levantar", "seconds": 2, "loop": True, "keys": keys}
    )
    check(made["file"] == "res://mcp_test/animations/levantar.tres", f"saved next to the model ({made['file']})")
    check((project / "mcp_test" / "animations" / "levantar.tres").exists(), "the .tres file exists")
    check(
        set(made["bones"]) == {"pelvis", "spine_01", "upperarm_l", "upperarm_r"}, f"four bones move ({made['bones']})"
    )
    check("bones of its two sides" in made["character"]["axes"], "the axes come from the bones' sides")
    check(made["added_to_player"] is False and "humanoid.gltf" in made["not_added_because"], "a model can't take it")
    check(made["clip"] == "res://.erethea/clips/humanoid/levantar.glb", f"so a clip is written ({made.get('clip')})")
    fornalha = made["fornalha"]
    check(
        fornalha["tool"] == "apply_motion"
        and fornalha["arguments"]["arquivo"].endswith("humanoid.gltf")
        and fornalha["arguments"]["clipes"] == [{"id": made["clip_file"], "como": "levantar", "laco": True}],
        "with the Fornalha's apply_motion call that puts it in the model",
    )

    clip, binary = read_glb(Path(made["clip_file"]))
    joints = {clip["nodes"][index]["name"] for index in clip["skins"][0]["joints"]}
    check(joints == {bone[0] for bone in HUMANOID_BONES}, f"the clip's skin has all {len(joints)} bones")
    check(len(clip["animations"]) == 1 and clip["animations"][0]["name"] == "levantar", "and the animation")
    rest = clip_places(clip, binary, 0)
    check_direction(rest, "upperarm_l", "lowerarm_l", (1, 0, 0), "at 0 s, at rest")
    up = clip_places(clip, binary, 1)
    check_direction(up, "upperarm_l", "lowerarm_l", (0, 1, 0), "at 1 s, though the spine bends, the left arm points up")
    check_direction(up, "upperarm_r", "lowerarm_r", (0, 0, 1), "and the right arm forward, twisted")
    sine, cosine = math.sin(math.radians(20)), math.cos(math.radians(20))
    check_direction(up, "spine_01", "neck_01", (0, cosine, sine), "the spine leans 20 degrees forward")
    check(abs(up["pelvis"][1] - 0.9) < 0.01, f"the hips went down 10 cm ({up['pelvis'][1]:.3f})")
    end = clip_places(clip, binary, 2)
    check_direction(end, "upperarm_l", "lowerarm_l", (1, 0, 0), "at 2 s, the loop ends as it starts")

    _, text = mcp.call(
        "create_animation",
        {"character": name, "name": "x", "seconds": 1, "keys": [{"time": 0, "bones": {"wing": {"rest": True}}}]},
        expect_error=True,
    )
    check("wing" in text and "upperarm_l" in text, "an unknown bone is refused, with the list of bones")
    _, text = mcp.call(
        "create_animation",
        {
            "character": name,
            "name": "x",
            "seconds": 1,
            "keys": [{"time": 0, "bones": {"hand_l": {"point": [0, 1, 0]}}}],
        },
        expect_error=True,
    )
    check("rotate" in text, "a bone at a tip can't point, and the error says to rotate it")

    # A character of the scene itself takes the animation in its player.
    mcp.data("run_script", {"source": DOLL_LINES})
    made = mcp.data(
        "create_animation",
        {
            "character": "Doll",
            "name": "wave",
            "seconds": 1,
            "keys": [
                {"time": 0, "bones": {"arm_l": {"rest": True}}},
                {"time": 0.5, "bones": {"arm_l": {"point": [0, 1, 0]}}},
            ],
        },
    )
    check(made["added_to_player"] is True and "clip" not in made, "the doll's AnimationPlayer has it, without a clip")
    check(made["file"] == "res://mcp_test/animations/wave.tres", "saved next to the scene")

    def doll_animations():
        player = find_type(find_node(mcp.data("get_scene_tree")["root"], "Doll"), "AnimationPlayer")
        return player.get("animations", [])

    check(doll_animations() == ["wave"], "get_scene_tree shows it")
    check(mcp.data("undo")["undone"] == "MCP: Animation wave of Doll", "undo takes it out")
    check(doll_animations() == [], "it's gone")
    mcp.data("redo")
    check(doll_animations() == ["wave"], "redo puts it back")

    if not window:
        _, text = mcp.call("take_screenshot", {"character": name, "animation": made["file"]}, expect_error=True)
        check("headless" in text, "a headless editor can't show the poses")
        return
    shots, text = mcp.call(
        "take_screenshot",
        {"character": name, "animation": "res://mcp_test/animations/levantar.tres", "times": [0, 1]},
        timeout=60,
    )
    images = [block for block in shots["content"] if block.get("type") == "image"]
    check(len(images) == 2 and "at 0, 1 s" in text, f"one image for each second ({text})")
    first = decode_png(base64.b64decode(images[0]["data"]))
    second = decode_png(base64.b64decode(images[1]["data"]))
    (out / "animation_0s.png").write_bytes(base64.b64decode(images[0]["data"]))
    (out / "animation_1s.png").write_bytes(base64.b64decode(images[1]["data"]))
    moved = image_difference(first, second)
    check(moved > 0.3, f"the arms moved between them ({moved:.2f} of 255)")
    after, _ = mcp.call("take_screenshot", {"target": "3d", "max_size": 640}, timeout=30)
    back = image_difference(first, image_of(after))
    check(back < moved / 3, f"and the character's pose was put back ({back:.2f} of 255)")
    _, text = mcp.call("take_screenshot", {"character": name, "animation": "nada"}, expect_error=True)
    check("parado" in text, "an animation the character doesn't have is refused, with the ones it has")
    shots, text = mcp.call("take_screenshot", {"character": name, "animation": "parado", "times": [0.5]}, timeout=60)
    check(len([b for b in shots["content"] if b.get("type") == "image"]) == 1, "its own animations show too")


GROUND_LINES = """var chao := StaticBody3D.new()
chao.name = "Chao"
scene.add_child(chao)
var forma := CollisionShape3D.new()
var caixa := BoxShape3D.new()
caixa.size = Vector3(30, 1, 30)
forma.shape = caixa
chao.add_child(forma)
"""


def check_scene_against_contract(mcp, project, window, out):
    print("A scene checked against the Fornalha's contract")
    _, text = mcp.call("check_scene", {}, expect_error=True)
    check("contrato_da_engine.json" in text, "without the Fornalha's contract, check_scene says what it needs")
    asks = ["personagens_presentes", "animacoes_ligadas", "esqueleto_bate", "objetos_presentes", "mapa_montado"]
    contract = {
        "formato": 1,
        "esqueletos": {
            "teste-1": {
                "ossos": [{"osso": bone[0], "pai": bone[1]} for bone in HUMANOID_BONES]
                + [{"osso": "jaw", "pai": "head"}],
                "dedos": {"por_mao": 1, "nomes": ["thumb"], "ossos_por_dedo": 2},
            }
        },
        "conferencia_da_cena": {
            "personagens": [
                {
                    "id": "humanoid",
                    "arquivo": "mcp_test/humanoid.gltf",
                    "feito": True,
                    "animacoes_obrigatorias": ["parado", "andar"],
                },
                {"id": "heroi", "arquivo": "mcp_test/heroi.glb", "feito": True, "animacoes_obrigatorias": ["parado"]},
                {"id": "mago", "arquivo": None, "feito": False, "animacoes_obrigatorias": ["parado"]},
            ],
            "personagens_no_disco": [{"id": "humanoid", "arquivo": "mcp_test/humanoid.gltf", "esqueleto": "teste-1"}],
            "objetos_no_disco": ["mcp_test/triangle.gltf", "mcp_test/same_second/late.gltf"],
            "mapa": {"existe": True, "tamanho_m": 20, "areas": [{"id": "vila"}]},
            "estilo": {"render": "realista", "paleta": ["#336699"]},
            "criterios": [{"id": name, "cobra": f"cobra {name}", "como_medir": "MCP"} for name in asks]
            + [{"id": "novo", "cobra": "algo novo", "como_medir": "olhar a cena"}],
        },
    }
    (project / "ai").mkdir(exist_ok=True)
    (project / "ai" / "contrato_da_engine.json").write_text(json.dumps(contract), encoding="utf-8")

    report = mcp.data("check_scene")
    criteria = {criterion["id"]: criterion for criterion in report["criteria"]}
    print(f"    {report['summary']}")
    present = criteria["personagens_presentes"]
    check(present["asks"] == "cobra personagens_presentes", "each criterion says what it asks, from the contract")
    check(
        present["ok"] is False
        and [found["id"] for found in present["found"]] == ["humanoid"]
        and [missing["id"] for missing in present["missing"]] == ["heroi"]
        and present["not_made_yet"] == ["mago"],
        "the humanoid is in the scene, inside its instance; the hero isn't; the mage isn't made yet",
    )
    humanoid = present["found"][0]["node"]
    animations = criteria["animacoes_ligadas"]["characters"][0]
    check(
        criteria["animacoes_ligadas"]["ok"] is False and animations["missing"] == ["andar"],
        f"the humanoid's player lacks andar ({animations})",
    )
    skeleton = criteria["esqueleto_bate"]["characters"][0]
    check(
        criteria["esqueleto_bate"]["ok"] is False
        and skeleton["missing_bones"] == ["jaw"]
        and skeleton["fingers_per_hand"] == {"l": 0, "r": 0}
        and skeleton["animations_with_unknown_bones"] == [],
        f"its skeleton lacks the jaw and the thumbs, and its animation moves its own bones ({skeleton})",
    )
    objects = criteria["objetos_presentes"]
    check(
        objects["ok"] is False
        and [found["file"] for found in objects["found"]] == ["res://mcp_test/triangle.gltf"]
        and objects["missing"] == ["res://mcp_test/same_second/late.gltf"],
        "the triangle is there, late.gltf isn't",
    )
    ground = criteria["mapa_montado"]
    check(
        ground["ok"] is False and ground["ground"]["covered"] == 0 and len(ground["ground"]["holes_xz"]) > 0,
        "nothing covers the map of 20 m",
    )
    check(ground["next"][0]["arguments"]["save_to"].endswith(".png"), "and it says how to look at it from above")
    check(
        criteria["estilo"]["ok"] is None and "check_style" in criteria["estilo"]["next"],
        "the style is left to a screenshot and the Fornalha's check_style",
    )
    check(criteria["novo"]["ok"] is None and criteria["novo"]["next"] == "olhar a cena", "a new criterion is listed")
    check(report["failed"] == 5 and report["passed"] == 0, f"5 fail ({report['summary']})")

    mcp.data("run_script", {"source": GROUND_LINES})
    mcp.data("create_node", {"scene": "res://mcp_test/same_second/late.gltf"})
    criteria = {criterion["id"]: criterion for criterion in mcp.data("check_scene")["criteria"]}
    check(
        criteria["mapa_montado"]["ok"] is True and criteria["mapa_montado"]["ground"]["covered"] == 1,
        "a floor of 30 m covers the map",
    )
    check(criteria["objetos_presentes"]["ok"] is True, "and with late.gltf instanced, the objects are there")
    check(mcp.data("undo")["undone"].startswith("MCP: Create"), "undo takes late.gltf out")
    mcp.data("undo")
    other = mcp.data("check_scene", {"scene": "res://mcp_test/enemy.tscn"})
    check(
        other["scene"] == "res://mcp_test/enemy.tscn"
        and {"humanoid", "heroi"} == {m["id"] for m in other["criteria"][0]["missing"]},
        "another scene is read from its file",
    )

    _, text = mcp.call("take_screenshot", {"target": "3d", "save_to": "res://capturas/vista.jpg"}, expect_error=True)
    check(".png" in text, "save_to takes a .png file")
    if not window:
        return
    shot, text = mcp.call(
        "take_screenshot", {"target": "3d", "save_to": "res://.erethea/capturas/vista.png", "max_size": 320}, timeout=30
    )
    saved = project / ".erethea" / "capturas" / "vista.png"
    check(saved.is_file() and "Saved at full size" in text, f"the screenshot is saved ({text})")
    width = decode_png(saved.read_bytes())[0]
    check(width > image_of(shot)[0], f"at full size ({width} px), not the {image_of(shot)[0]} px of the answer")
    shots, text = mcp.call(
        "take_screenshot",
        {
            "character": humanoid,
            "animation": "parado",
            "times": [0, 0.5],
            "save_to": "res://.erethea/capturas/pose.png",
        },
        timeout=60,
    )
    check(
        (project / ".erethea" / "capturas" / "pose_0s.png").is_file()
        and (project / ".erethea" / "capturas" / "pose_0.5s.png").is_file(),
        f"with several seconds, one file each ({text})",
    )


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
    check_create_animation(mcp, project, window, out)
    check_scene_against_contract(mcp, project, window, out)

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

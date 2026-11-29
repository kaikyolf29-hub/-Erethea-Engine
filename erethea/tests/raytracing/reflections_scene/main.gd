extends Node3D
## Erethea: automatic check of the reflections that the project setting
## rendering/erethea/reflections/mode turns on ("Screen Space and SDFGI" in
## this project). A mirror-like floor, a red ball that the camera sees, and a
## green panel above the top of the screen, which only SDFGI can reflect.
## Checks that the setting turned both on in the scene's environment, that the
## floor reflects the ball and the panel, that without SDFGI the panel's
## reflection goes away while the ball's stays (screen space), and that
## without both the ball's goes away too. Prints ERETHEA_REFLECTIONS_OK and
## quits with 0, or quits with 1. --out=<png> also saves the captures.
## --rt adds EretheaRayTracedReflections, which traces the reflections with
## ray tracing in place of the screen space pass, for the same checks; run
## with --verbose, the log then says when it traced them.

const CAMERA := Vector3(0, 6, 4)
const BALL := Vector3(-3, 1.5, -2)
const PANEL := Vector3(0, 4, -10)
# Frames for SDFGI to fill its cascades and for its light to settle.
const SETTLE_FRAMES := 40

var frames := 0
var stage := 0
var out := ""
var ray_traced := false
var cam: Camera3D
var environment: Environment
var results := {}


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="):
			out = a.trim_prefix("--out=")
		elif a == "--rt":
			ray_traced = true
	var floor_mesh := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(40, 40)
	floor_mesh.mesh = plane
	var mirror := StandardMaterial3D.new()
	mirror.albedo_color = Color(0.9, 0.9, 0.9)
	mirror.metallic = 1.0
	mirror.roughness = 0.05
	floor_mesh.material_override = mirror
	add_child(floor_mesh)

	var ball := MeshInstance3D.new()
	var sphere := SphereMesh.new()
	sphere.radius = 0.6
	sphere.height = 1.2
	ball.mesh = sphere
	ball.material_override = _glowing(Color(1, 0.05, 0.05))
	ball.position = BALL
	add_child(ball)

	var panel := MeshInstance3D.new()
	var box := BoxMesh.new()
	box.size = Vector3(12, 4, 0.5)
	panel.mesh = box
	panel.material_override = _glowing(Color(0.05, 1, 0.05))
	panel.position = PANEL
	add_child(panel)

	var sun := DirectionalLight3D.new()
	# From behind the camera, so the faces that the floor reflects are lit.
	sun.basis = Basis.looking_at(Vector3(0.2, -1, -1).normalized())
	add_child(sun)

	cam = Camera3D.new()
	cam.position = CAMERA
	add_child(cam)
	cam.look_at(Vector3(0, 0, 0))

	var world := WorldEnvironment.new()
	environment = Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.1, 0.12, 0.2)
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.2, 0.2, 0.25)
	environment.reflected_light_source = Environment.REFLECTION_SOURCE_BG
	world.environment = environment
	if ray_traced:
		world.compositor = Compositor.new()
		world.compositor.compositor_effects = [ClassDB.instantiate("EretheaRayTracedReflections")]
	add_child(world)


# Glowing, so that the sides the floor reflects (the ball's underside, the
# panel's front) are as bright as the rest, whatever the light.
func _glowing(color: Color) -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.albedo_color = color
	material.roughness = 1.0
	material.emission_enabled = true
	material.emission = color
	return material


# The point of the floor where the camera sees the reflection of p.
func _reflection_on_floor(p: Vector3) -> Vector3:
	var mirrored := Vector3(p.x, -p.y, p.z)
	var t := CAMERA.y / (CAMERA.y - mirrored.y)
	return CAMERA.lerp(mirrored, t)


# How much more of one channel than of the other two, around a point.
func _excess(img: Image, point: Vector3, channel: int) -> float:
	var p := cam.unproject_position(point)
	var total := 0.0
	var count := 0
	for y in range(int(p.y) - 2, int(p.y) + 3):
		for x in range(int(p.x) - 2, int(p.x) + 3):
			if x >= 0 and y >= 0 and x < img.get_width() and y < img.get_height():
				var c := img.get_pixel(x, y)
				var rgb := [c.r, c.g, c.b]
				var value: float = rgb[channel]
				rgb.remove_at(channel)
				total += value - max(rgb[0], rgb[1])
				count += 1
	return total / max(count, 1)


func _measure(name: String) -> void:
	var img := get_viewport().get_texture().get_image()
	if not out.is_empty():
		img.save_png(out.replace(".png", "_" + name + ".png"))
	results[name] = {
		"ball": _excess(img, _reflection_on_floor(BALL), 0),
		"panel": _excess(img, _reflection_on_floor(PANEL), 1),
	}
	print("REFLECTIONS ", name, " ", results[name])


func _process(_delta: float) -> void:
	frames += 1
	if frames == 2:
		# The project setting acts on the environment one frame after the
		# scene is added.
		results["turned_on"] = environment.ssr_enabled and environment.sdfgi_enabled
		print("REFLECTIONS turned on by the project setting: ", results["turned_on"])
	elif frames == SETTLE_FRAMES:
		_measure("both")
		environment.sdfgi_enabled = false
	elif frames == SETTLE_FRAMES + 8:
		_measure("screen_space")
		environment.ssr_enabled = false
	elif frames == SETTLE_FRAMES + 16:
		_measure("none")
		_finish()


func _finish() -> void:
	var failures := PackedStringArray()
	if not results["turned_on"]:
		failures.append("the project setting didn't turn on screen space reflections and SDFGI")
	if not results.both.ball > 0.1:
		failures.append("the floor doesn't reflect the ball")
	if not results.both.panel > 0.05:
		failures.append("the floor doesn't reflect the panel above the screen (SDFGI)")
	if not results.screen_space.ball > 0.1:
		failures.append("without SDFGI, the floor doesn't reflect the ball (screen space)")
	if not results.screen_space.panel < results.both.panel * 0.5:
		failures.append("without SDFGI, the floor still reflects the panel above the screen")
	if not results.none.ball < results.screen_space.ball * 0.5:
		failures.append("without both, the floor still reflects the ball")
	if failures.is_empty():
		print("ERETHEA_REFLECTIONS_OK")
		get_tree().quit(0)
	else:
		for f in failures:
			printerr("REFLECTIONS FAILED: ", f)
		get_tree().quit(1)

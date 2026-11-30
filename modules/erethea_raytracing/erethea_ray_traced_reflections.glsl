#[compute]

#version 460

#VERSION_DEFINES

#extension GL_EXT_ray_query : require

// Ray traced reflections, in place of the tracing pass of Godot's screen space
// reflections (servers/rendering/renderer_rd/shaders/effects/screen_space_reflection.glsl),
// with the same inputs and outputs: Godot's roughness filter and resolve run
// after it as usual. From the surface seen in each pixel, a ray goes in the
// mirror direction against the geometry around the camera. Where it hits a
// point that the camera sees in the last frame, the reflection takes its color
// from there, like the screen space reflections, but the hit itself is exact:
// no reflections of what is hidden behind something, and none stretched from
// the wrong surface. Where the point isn't on the screen, or the ray hits
// nothing, the reflection is left to the environment (SDFGI, reflection
// probes or the sky), as the screen space reflections do.

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform sampler2D source_last_frame;
layout(set = 0, binding = 1) uniform sampler2D source_hiz;
layout(set = 0, binding = 2) uniform sampler2D source_normal_roughness;
layout(rgba16f, set = 0, binding = 3) uniform restrict writeonly image2D output_color;
layout(r8, set = 0, binding = 4) uniform restrict writeonly image2D output_mip_level;

layout(set = 0, binding = 5, std140) uniform SceneData {
	mat4 projection[2];
	mat4 inv_projection[2];
	mat4 reprojection[2];
	vec4 eye_offset[2];
}
scene_data;

layout(set = 0, binding = 6) uniform accelerationStructureEXT scene_tlas;

layout(push_constant, std430) uniform Params {
	// From the camera's view space to world space, where the acceleration
	// structure is.
	mat4 view_to_world;

	ivec2 screen_size;
	int mipmaps;
	int view_index;

	float max_distance;
	float depth_tolerance;
	bool orthogonal;
	float pad;
}
params;

vec3 compute_view_pos(vec3 screen_pos) {
	vec4 pos;
	pos.xy = screen_pos.xy * 2.0 - 1.0;
	pos.z = screen_pos.z;
	pos.w = 1.0;
	pos = scene_data.inv_projection[params.view_index] * pos;
	return pos.xyz / pos.w;
}

vec3 compute_screen_pos(vec3 pos) {
	vec4 screen_pos = scene_data.projection[params.view_index] * vec4(pos, 1.0);
	screen_pos.xyz /= screen_pos.w;
	screen_pos.xy = screen_pos.xy * 0.5 + 0.5;
	return screen_pos.xyz;
}

// https://habr.com/ru/articles/744336/ (as in Godot's tracing pass)
vec3 compute_geometric_normal(ivec2 pixel_pos, float depth_c, vec3 view_c, float pixel_offset) {
	vec4 H = vec4(
			texelFetch(source_hiz, pixel_pos + ivec2(-1, 0), 0).x,
			texelFetch(source_hiz, pixel_pos + ivec2(-2, 0), 0).x,
			texelFetch(source_hiz, pixel_pos + ivec2(1, 0), 0).x,
			texelFetch(source_hiz, pixel_pos + ivec2(2, 0), 0).x);

	vec4 V = vec4(
			texelFetch(source_hiz, pixel_pos + ivec2(0, -1), 0).x,
			texelFetch(source_hiz, pixel_pos + ivec2(0, -2), 0).x,
			texelFetch(source_hiz, pixel_pos + ivec2(0, 1), 0).x,
			texelFetch(source_hiz, pixel_pos + ivec2(0, 2), 0).x);

	vec2 he = abs((2.0 * H.xz - H.yw) - depth_c);
	vec2 ve = abs((2.0 * V.xz - V.yw) - depth_c);

	int h_sign = he.x < he.y ? -1 : 1;
	int v_sign = ve.x < ve.y ? -1 : 1;

	vec3 view_h = compute_view_pos(vec3((pixel_pos + vec2(h_sign, 0) + pixel_offset) / params.screen_size, H[1 + int(h_sign)]));
	vec3 view_v = compute_view_pos(vec3((pixel_pos + vec2(0, v_sign) + pixel_offset) / params.screen_size, V[1 + int(v_sign)]));

	vec3 h_der = h_sign * (view_h - view_c);
	vec3 v_der = v_sign * (view_v - view_c);

	return cross(v_der, h_der);
}

#define M_PI 3.14159265359

void main() {
	ivec2 pixel_pos = ivec2(gl_GlobalInvocationID.xy);

	if (any(greaterThanEqual(pixel_pos, params.screen_size))) {
		return;
	}

	vec4 color = vec4(0.0);
	float mip_level = 0.0;

	vec3 screen_pos;
	screen_pos.xy = vec2(pixel_pos + 0.5) / params.screen_size;
	screen_pos.z = texelFetch(source_hiz, pixel_pos, 0).x;

	if (screen_pos.z != 0.0) {
		vec3 pos = compute_view_pos(screen_pos);

		vec4 normal_roughness = texelFetch(source_normal_roughness, pixel_pos, 0);
		vec3 normal = normalize(normal_roughness.xyz * 2.0 - 1.0);
		float roughness = normal_roughness.w;
		if (roughness > 0.5) {
			roughness = 1.0 - roughness;
		}
		roughness /= (127.0 / 255.0);

		// Rough materials are left to the environment, as in Godot's pass.
		if (roughness < 0.7) {
			vec3 geom_normal = normalize(compute_geometric_normal(pixel_pos, screen_pos.z, pos, 0.5));
			vec3 view_dir = params.orthogonal ? vec3(0.0, 0.0, -1.0) : normalize(pos - scene_data.eye_offset[params.view_index].xyz);
			vec3 ray_dir = normalize(reflect(view_dir, normal));
			// A ray that would go into its own surface bounces off it.
			if (dot(ray_dir, geom_normal) < 0.0) {
				ray_dir = normalize(reflect(ray_dir, geom_normal));
			}

			// Off the surface by a little, more far from the camera, where the
			// depth is less precise.
			float distance_to_camera = length(pos);
			vec3 origin = pos + geom_normal * 0.01 * max(distance_to_camera, 1.0);
			vec3 world_origin = (params.view_to_world * vec4(origin, 1.0)).xyz;
			vec3 world_dir = normalize(mat3(params.view_to_world) * ray_dir);

			rayQueryEXT query;
			rayQueryInitializeEXT(query, scene_tlas, gl_RayFlagsOpaqueEXT, 0xFF, world_origin, 0.0, world_dir, params.max_distance);
			while (rayQueryProceedEXT(query)) {
			}

			if (rayQueryGetIntersectionTypeEXT(query, true) != gl_RayQueryCommittedIntersectionNoneEXT) {
				float hit_t = rayQueryGetIntersectionTEXT(query, true);
				vec3 hit_pos = origin + ray_dir * hit_t;
				vec3 hit_screen = compute_screen_pos(hit_pos);

				float validity = 0.0;
				vec4 reprojected_pos = vec4(0.0);
				// In front of the camera and on the screen.
				if (hit_pos.z < 0.0 && all(greaterThanEqual(hit_screen.xy, vec2(0.0))) && all(lessThan(hit_screen.xy, vec2(1.0)))) {
					// Seen by the camera: nothing in front of the hit there.
					ivec2 hit_pixel = clamp(ivec2(hit_screen.xy * params.screen_size), ivec2(0), params.screen_size - 1);
					float seen_depth = texelFetch(source_hiz, hit_pixel, 0).x;
					if (seen_depth != 0.0) {
						vec3 seen_pos = compute_view_pos(vec3(hit_screen.xy, seen_depth));
						float tolerance = params.depth_tolerance + 0.02 * length(hit_pos);
						if (abs(seen_pos.z - hit_pos.z) <= tolerance) {
							validity = 1.0;
						}
					}
				}

				if (validity > 0.0) {
					reprojected_pos.xy = hit_screen.xy * 2.0 - 1.0;
					reprojected_pos.z = hit_screen.z;
					reprojected_pos.w = 1.0;
					reprojected_pos = scene_data.reprojection[params.view_index] * reprojected_pos;
					reprojected_pos.xy = reprojected_pos.xy / reprojected_pos.w * 0.5 + 0.5;

					// Fade towards the edges of the last frame, as in Godot's pass.
					vec2 reprojected_pixel_pos = reprojected_pos.xy * params.screen_size;
					vec2 margin = vec2((params.screen_size.x + params.screen_size.y) * 0.05);
					vec2 margin_grad = mix(params.screen_size - reprojected_pixel_pos, reprojected_pixel_pos, lessThan(reprojected_pixel_pos, params.screen_size * 0.5));
					validity *= smoothstep(0.0, margin.x * margin.y, margin_grad.x * margin_grad.y);
					if (any(lessThan(reprojected_pos.xy, vec2(0.0))) || any(greaterThan(reprojected_pos.xy, vec2(1.0)))) {
						validity = 0.0;
					}
				}

				if (validity > 0.0) {
					color = vec4(textureLod(source_last_frame, reprojected_pos.xy, 0).xyz, 1.0) * validity;
					// Tone mapped as in Godot's pass, which the resolve undoes.
					const vec3 rec709_luminance_weights = vec3(0.2126, 0.7152, 0.0722);
					color.rgb /= 1.0 + dot(color.rgb, rec709_luminance_weights);
				}

				if (roughness > 0.001) {
					// The blur of the rough reflection, in screen space, from the
					// length of the reflected ray on the screen (as in Godot's pass).
					float ray_len = clamp(length(hit_screen.xy - screen_pos.xy), 0.0, 1.0);
					float cone_angle = min(roughness, 0.999) * M_PI * 0.5;
					float a = 2.0 * tan(cone_angle) * ray_len;
					float h = ray_len;
					float blur_radius = h > 0.0 ? (a * (sqrt(a * a + 4.0 * h * h) - a)) / (4.0 * h) : 0.0;
					mip_level = clamp(log2(blur_radius * max(params.screen_size.x, params.screen_size.y) / 16.0 + 1.0), 0, params.mipmaps - 1);
				}
			}
		}
	}

	imageStore(output_color, pixel_pos, color);
	imageStore(output_mip_level, pixel_pos, vec4(mip_level / 14.0, 0.0, 0.0, 0.0));
}

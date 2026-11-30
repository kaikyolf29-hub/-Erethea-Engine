/**************************************************************************/
/*  erethea_ray_traced_shadows.cpp                                        */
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

#include "erethea_ray_traced_shadows.h"

#include "erethea_ray_tracing_scene.h"
#include "erethea_scene_effects.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "servers/rendering/rendering_server.h"

#ifdef RD_ENABLED
#include "erethea_ray_traced_shadows.glsl.gen.h"

#include "servers/rendering/renderer_compositor.h"
#include "servers/rendering/renderer_rd/renderer_scene_render_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/light_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/render_data_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_buffers_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_data_rd.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_server_globals.h"

namespace {

struct PushConstant {
	float inv_view_projection[16];

	float light_direction[3];
	float cos_cone;

	int32_t size[2];
	uint32_t frame;
	uint32_t samples;

	float normal_bias;
	float max_distance;
	float pad[2];
};
static_assert(sizeof(PushConstant) <= 128, "Push constants are limited to 128 bytes.");

// The shader, shared by all the effects. Only touched on the rendering thread.
struct RenderResources {
	EretheaRayTracedShadowsShaderRD shader;
	RID version;
	RID pipeline;
};

RenderResources *render_resources = nullptr;

// The names of the mask in the render buffers, which the Forward+ renderer
// reads (render_forward_clustered.cpp, "erethea_rt" and "shadow_mask").
const StringName &context_name() {
	static const StringName name = "erethea_rt";
	return name;
}

const StringName &mask_texture_name() {
	static const StringName name = "shadow_mask";
	return name;
}

} // namespace
#endif // RD_ENABLED

void EretheaRayTracedShadows::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_max_distance", "distance"), &EretheaRayTracedShadows::set_max_distance);
	ClassDB::bind_method(D_METHOD("get_max_distance"), &EretheaRayTracedShadows::get_max_distance);
	ClassDB::bind_method(D_METHOD("set_light_size", "degrees"), &EretheaRayTracedShadows::set_light_size);
	ClassDB::bind_method(D_METHOD("get_light_size"), &EretheaRayTracedShadows::get_light_size);
	ClassDB::bind_method(D_METHOD("set_samples", "samples"), &EretheaRayTracedShadows::set_samples);
	ClassDB::bind_method(D_METHOD("get_samples"), &EretheaRayTracedShadows::get_samples);
	ClassDB::bind_method(D_METHOD("set_normal_bias", "bias"), &EretheaRayTracedShadows::set_normal_bias);
	ClassDB::bind_method(D_METHOD("get_normal_bias"), &EretheaRayTracedShadows::get_normal_bias);
	ClassDB::bind_static_method("EretheaRayTracedShadows", D_METHOD("is_supported"), &EretheaRayTracedShadows::is_supported);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_distance", PROPERTY_HINT_RANGE, "1,1000,0.1,or_greater,suffix:m"), "set_max_distance", "get_max_distance");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "light_size", PROPERTY_HINT_RANGE, "0,10,0.01,degrees"), "set_light_size", "get_light_size");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "samples", PROPERTY_HINT_RANGE, "1,16,1"), "set_samples", "get_samples");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "normal_bias", PROPERTY_HINT_RANGE, "0,0.5,0.001,suffix:m"), "set_normal_bias", "get_normal_bias");
}

void EretheaRayTracedShadows::_validate_property(PropertyInfo &p_property) const {
	// The effect always runs after the depth pre-pass with the resolved depth,
	// so these CompositorEffect settings don't apply.
	if (p_property.name == "effect_callback_type" || p_property.name == "access_resolved_color" || p_property.name == "access_resolved_depth" || p_property.name == "needs_motion_vectors" || p_property.name == "needs_normal_roughness" || p_property.name == "needs_separate_specular") {
		p_property.usage = PROPERTY_USAGE_NONE;
	}
}

void EretheaRayTracedShadows::set_max_distance(float p_distance) {
	max_distance = MAX(p_distance, 1.0f);
}

float EretheaRayTracedShadows::get_max_distance() const {
	return max_distance;
}

void EretheaRayTracedShadows::set_light_size(float p_degrees) {
	light_size = CLAMP(p_degrees, 0.0f, 10.0f);
}

float EretheaRayTracedShadows::get_light_size() const {
	return light_size;
}

void EretheaRayTracedShadows::set_samples(int p_samples) {
	samples = CLAMP(p_samples, 1, MAX_SAMPLES);
}

int EretheaRayTracedShadows::get_samples() const {
	return samples;
}

void EretheaRayTracedShadows::set_normal_bias(float p_bias) {
	normal_bias = CLAMP(p_bias, 0.0f, 0.5f);
}

float EretheaRayTracedShadows::get_normal_bias() const {
	return normal_bias;
}

void EretheaRayTracedShadows::register_project_settings() {
	GLOBAL_DEF(PropertyInfo(Variant::INT, SUN_SHADOWS_SETTING, PROPERTY_HINT_ENUM, "Disabled,Automatic,Enabled"), SUN_SHADOWS_AUTOMATIC);
}

bool EretheaRayTracedShadows::is_added_to_scenes(int p_setting, bool p_supported, bool p_automatic_cinematic_quality) {
	if (!p_supported) {
		return false;
	}
	switch (p_setting) {
		case SUN_SHADOWS_ENABLED:
			return true;
		case SUN_SHADOWS_AUTOMATIC:
			return p_automatic_cinematic_quality;
		default:
			return false;
	}
}

void EretheaRayTracedShadows::add_to_running_scenes() {
	const int setting = GLOBAL_GET(SUN_SHADOWS_SETTING);
	if (setting == SUN_SHADOWS_DISABLED) {
		return;
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	const bool supported = rs != nullptr && rs->get_current_rendering_method() == "forward_plus" && is_supported();
	const bool automatic_cinematic = EretheaSceneEffects::get_automatic_quality_preset() == EretheaSceneEffects::QUALITY_CINEMATIC;
	if (!is_added_to_scenes(setting, supported, automatic_cinematic)) {
		return;
	}
	print_verbose("Erethea: ray traced shadows of the sun added to the scenes (rendering/erethea/ray_tracing/sun_shadows).");
	EretheaSceneEffects::add_to_running_scenes(get_class_static());
}

bool EretheaRayTracedShadows::is_supported() {
#ifdef RD_ENABLED
	RD *rd = RD::get_singleton();
	return rd != nullptr && rd->has_feature(RD::SUPPORTS_RAY_QUERY);
#else
	return false;
#endif
}

void EretheaRayTracedShadows::_render(int p_effect_callback_type, const RenderData *p_render_data) {
#ifdef RD_ENABLED
	if (p_effect_callback_type != RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_PRE_OPAQUE) {
		return;
	}
	if (!is_supported()) {
		WARN_PRINT_ONCE("EretheaRayTracedShadows needs a graphics card with ray tracing (ray queries). The shadow map is used instead.");
		return;
	}

	const RenderDataRD *render_data = Object::cast_to<RenderDataRD>(p_render_data);
	ERR_FAIL_NULL(render_data);
	Ref<RenderSceneBuffersRD> rb = render_data->render_buffers;
	const RenderSceneDataRD *scene_data = render_data->scene_data;
	if (rb.is_null() || scene_data == nullptr || rb->get_view_count() != 1 || render_data->reflection_probe.is_valid()) {
		return;
	}
	// The Mobile renderer doesn't read the mask.
	if (!rb->get_can_be_storage()) {
		WARN_PRINT_ONCE("EretheaRayTracedShadows needs the Forward+ renderer. It does nothing with the current renderer.");
		return;
	}

	// The geometry around the camera is gathered from the next view on, and
	// the renderer reads the mask while this effect keeps asking.
	EretheaRayTracingScene::request(max_distance);

	// The direction to the sun: the first directional light with energy.
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();
	ERR_FAIL_NULL(light_storage);
	Vector3 light_direction;
	if (render_data->lights != nullptr) {
		for (uint32_t i = 0; i < render_data->lights->size(); i++) {
			const RID light_instance = (*render_data->lights)[i];
			const RID light = light_storage->light_instance_get_base_light(light_instance);
			if (light_storage->light_get_type(light) != RSE::LIGHT_DIRECTIONAL || light_storage->light_get_param(light, RSE::LIGHT_PARAM_ENERGY) <= 0.0f) {
				continue;
			}
			// A light shines along its -Z axis, so +Z points to the light.
			light_direction = light_storage->light_instance_get_base_transform(light_instance).basis.xform(Vector3(0, 0, 1)).normalized();
			break;
		}
	}

	RD *rd = RD::get_singleton();
	if (render_resources == nullptr) {
		render_resources = memnew(RenderResources);
		Vector<String> modes;
		modes.push_back("");
		render_resources->shader.initialize(modes);
		render_resources->version = render_resources->shader.version_create();
		render_resources->pipeline = rd->compute_pipeline_create(render_resources->shader.version_get_shader(render_resources->version, 0));
	}

	const Size2i size = rb->get_internal_size();
	if (!rb->has_texture(context_name(), mask_texture_name())) {
		rb->create_texture(context_name(), mask_texture_name(), RD::DATA_FORMAT_R8_UNORM, RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_CAN_COPY_TO_BIT, RD::TEXTURE_SAMPLES_1, size);
	}
	const RID mask = rb->get_texture(context_name(), mask_texture_name());

	// The acceleration structure of the scene around the camera.
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	const RID tlas = light_direction.is_zero_approx() ? RID() : EretheaRayTracingScene::get_tlas(scene_data);
	if (tlas.is_null()) {
		// Nothing to cast a shadow yet: the light falls everywhere.
		rd->texture_clear(mask, Color(1, 1, 1, 1), 0, 1, 0, 1);
		return;
	}

	// From clip space, with Godot's depth correction, to world space.
	Projection correction;
	correction.set_depth_correction(scene_data->flip_y);
	const Projection view_projection = correction * scene_data->cam_projection * Projection(scene_data->cam_transform.affine_inverse());
	const Projection inv_view_projection = view_projection.inverse();

	PushConstant push_constant = {};
	RendererRD::MaterialStorage::store_camera(inv_view_projection, push_constant.inv_view_projection);
	push_constant.light_direction[0] = light_direction.x;
	push_constant.light_direction[1] = light_direction.y;
	push_constant.light_direction[2] = light_direction.z;
	push_constant.cos_cone = Math::cos(Math::deg_to_rad(light_size * 0.5f));
	push_constant.size[0] = size.width;
	push_constant.size[1] = size.height;
	push_constant.frame = uint32_t(frame);
	push_constant.samples = uint32_t(light_size > 0.0f ? samples : 1);
	push_constant.normal_bias = normal_bias;
	push_constant.max_distance = max_distance;

	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);
	ERR_FAIL_NULL(material_storage);
	const RID nearest_sampler = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	const RID shader = render_resources->shader.version_get_shader(render_resources->version, 0);

	RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ nearest_sampler, rb->get_depth_texture() }));
	RD::Uniform u_tlas(RD::UNIFORM_TYPE_ACCELERATION_STRUCTURE, 1, tlas);
	RD::Uniform u_mask(RD::UNIFORM_TYPE_IMAGE, 0, mask);

	rd->draw_command_begin_label("Erethea Ray Traced Shadows");
	RD::ComputeListID compute_list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(compute_list, render_resources->pipeline);
	rd->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_depth, u_tlas), 0);
	rd->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 1, u_mask), 1);
	rd->compute_list_set_push_constant(compute_list, &push_constant, sizeof(PushConstant));
	rd->compute_list_dispatch_threads(compute_list, size.width, size.height, 1);
	rd->compute_list_end();
	rd->draw_command_end_label();
#endif // RD_ENABLED
}

void EretheaRayTracedShadows::_free_render_resources() {
#ifdef RD_ENABLED
	EretheaRayTracingScene::free_resources();
	if (render_resources != nullptr) {
		render_resources->shader.version_free(render_resources->version);
		memdelete(render_resources);
		render_resources = nullptr;
	}
#endif // RD_ENABLED
}

void EretheaRayTracedShadows::finish() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (rs != nullptr) {
		rs->call_on_render_thread(callable_mp_static(&EretheaRayTracedShadows::_free_render_resources));
	}
}

EretheaRayTracedShadows::EretheaRayTracedShadows() {
	set_access_resolved_depth(true);

	RenderingServer *rs = RenderingServer::get_singleton();
	if (rs != nullptr && get_rid().is_valid()) {
		// CompositorEffect calls the _render_callback() virtual method, which
		// only scripts and extensions can override, so point the effect at
		// this class's own callback instead.
		rs->compositor_effect_set_callback(get_rid(), RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_PRE_OPAQUE, callable_mp(this, &EretheaRayTracedShadows::_render));
	}
}

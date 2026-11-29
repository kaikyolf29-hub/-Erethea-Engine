/**************************************************************************/
/*  erethea_ray_traced_reflections.cpp                                    */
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

#include "erethea_ray_traced_reflections.h"

#include "erethea_ray_traced_shadows.h"
#include "erethea_ray_tracing_scene.h"
#include "erethea_scene_effects.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "servers/rendering/rendering_server.h"

#ifdef RD_ENABLED
#include "erethea_ray_traced_reflections.glsl.gen.h"

#include "servers/rendering/renderer_compositor.h"
#include "servers/rendering/renderer_rd/effects/ss_effects.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/render_data_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_buffers_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_data_rd.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_server_globals.h"

namespace {

struct PushConstant {
	float view_to_world[16];

	int32_t screen_size[2];
	int32_t mipmaps;
	int32_t view_index;

	float max_distance;
	float depth_tolerance;
	uint32_t orthogonal;
	float pad;
};
static_assert(sizeof(PushConstant) <= 128, "Push constants are limited to 128 bytes.");

// Shared by all the effects. Only touched on the rendering thread.
struct RenderResources {
	EretheaRayTracedReflectionsShaderRD shader;
	RID version;
	RID pipeline;

	// What the effect left for the screen space reflections of the view being
	// rendered, which come later in the same frame.
	const RenderSceneBuffersRD *render_buffers = nullptr;
	uint64_t frame = UINT64_MAX;
	RID tlas;
	Transform3D view_to_world;
	float max_distance = 100.0;
};

RenderResources *render_resources = nullptr;

bool trace_reflections(const RendererRD::SSEffects::EretheaReflectionTrace &p_trace) {
	if (render_resources == nullptr || render_resources->pipeline.is_null() || render_resources->tlas.is_null() || render_resources->render_buffers != p_trace.render_buffers || render_resources->frame != RSG::rasterizer->get_frame_number()) {
		return false;
	}

	PushConstant push_constant = {};
	RendererRD::MaterialStorage::store_transform(render_resources->view_to_world, push_constant.view_to_world);
	push_constant.screen_size[0] = p_trace.size.width;
	push_constant.screen_size[1] = p_trace.size.height;
	push_constant.mipmaps = int32_t(p_trace.mipmaps);
	push_constant.view_index = int32_t(p_trace.view);
	push_constant.max_distance = render_resources->max_distance;
	push_constant.depth_tolerance = p_trace.depth_tolerance;
	push_constant.orthogonal = p_trace.orthogonal ? 1 : 0;

	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	ERR_FAIL_NULL_V(uniform_set_cache, false);
	ERR_FAIL_NULL_V(material_storage, false);
	const RID linear_sampler = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR_WITH_MIPMAPS, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	const RID nearest_sampler = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST_WITH_MIPMAPS, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	const RID shader = render_resources->shader.version_get_shader(render_resources->version, 0);

	RD::Uniform u_last_frame(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ linear_sampler, p_trace.last_frame }));
	RD::Uniform u_hiz(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ nearest_sampler, p_trace.hiz }));
	RD::Uniform u_normal_roughness(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ nearest_sampler, p_trace.normal_roughness }));
	RD::Uniform u_color(RD::UNIFORM_TYPE_IMAGE, 3, p_trace.output_color);
	RD::Uniform u_mip_level(RD::UNIFORM_TYPE_IMAGE, 4, p_trace.output_mip_level);
	RD::Uniform u_scene_data(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 5, p_trace.scene_data);
	RD::Uniform u_tlas(RD::UNIFORM_TYPE_ACCELERATION_STRUCTURE, 6, render_resources->tlas);

	RD *rd = RD::get_singleton();
	rd->draw_command_begin_label("Erethea Ray Traced Reflections");
	RD::ComputeListID compute_list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(compute_list, render_resources->pipeline);
	rd->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_last_frame, u_hiz, u_normal_roughness, u_color, u_mip_level, u_scene_data, u_tlas), 0);
	rd->compute_list_set_push_constant(compute_list, &push_constant, sizeof(PushConstant));
	rd->compute_list_dispatch_threads(compute_list, p_trace.size.width, p_trace.size.height, 1);
	rd->compute_list_end();
	rd->draw_command_end_label();

	static bool told = false;
	if (!told) {
		told = true;
		print_verbose("Erethea: reflections traced with ray tracing (EretheaRayTracedReflections).");
	}
	return true;
}

} // namespace
#endif // RD_ENABLED

void EretheaRayTracedReflections::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_max_distance", "distance"), &EretheaRayTracedReflections::set_max_distance);
	ClassDB::bind_method(D_METHOD("get_max_distance"), &EretheaRayTracedReflections::get_max_distance);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_distance", PROPERTY_HINT_RANGE, "1,1000,0.1,or_greater,suffix:m"), "set_max_distance", "get_max_distance");
}

void EretheaRayTracedReflections::_validate_property(PropertyInfo &p_property) const {
	// The effect always runs after the depth pre-pass and needs the normals
	// and roughness, so these CompositorEffect settings don't apply.
	if (p_property.name == "effect_callback_type" || p_property.name == "access_resolved_color" || p_property.name == "access_resolved_depth" || p_property.name == "needs_motion_vectors" || p_property.name == "needs_normal_roughness" || p_property.name == "needs_separate_specular") {
		p_property.usage = PROPERTY_USAGE_NONE;
	}
}

void EretheaRayTracedReflections::set_max_distance(float p_distance) {
	max_distance = MAX(p_distance, 1.0f);
}

float EretheaRayTracedReflections::get_max_distance() const {
	return max_distance;
}

void EretheaRayTracedReflections::register_project_settings() {
	GLOBAL_DEF(PropertyInfo(Variant::INT, SETTING, PROPERTY_HINT_ENUM, "Disabled,Automatic,Enabled"), MODE_AUTOMATIC);
}

bool EretheaRayTracedReflections::is_added_to_scenes(int p_setting, bool p_supported, bool p_automatic_cinematic_quality) {
	if (!p_supported) {
		return false;
	}
	switch (p_setting) {
		case MODE_ENABLED:
			return true;
		case MODE_AUTOMATIC:
			return p_automatic_cinematic_quality;
		default:
			return false;
	}
}

void EretheaRayTracedReflections::add_to_running_scenes() {
	const int setting = GLOBAL_GET(SETTING);
	if (setting == MODE_DISABLED) {
		return;
	}
	const bool cinematic = EretheaSceneEffects::get_automatic_quality_preset() == EretheaSceneEffects::QUALITY_CINEMATIC;
	if (!is_added_to_scenes(setting, EretheaRayTracedShadows::is_supported(), cinematic)) {
		return;
	}
	print_verbose(vformat("Erethea: ray traced reflections added to the scenes (%s).", SETTING));
	EretheaSceneEffects::add_to_running_scenes(get_class_static());
}

void EretheaRayTracedReflections::_render(int p_effect_callback_type, const RenderData *p_render_data) {
#ifdef RD_ENABLED
	if (p_effect_callback_type != RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_PRE_OPAQUE) {
		return;
	}
	if (!EretheaRayTracedShadows::is_supported()) {
		WARN_PRINT_ONCE("EretheaRayTracedReflections needs a graphics card with ray tracing (ray queries). The screen space reflections trace as usual.");
		return;
	}
	const RenderDataRD *render_data = Object::cast_to<RenderDataRD>(p_render_data);
	ERR_FAIL_NULL(render_data);
	Ref<RenderSceneBuffersRD> rb = render_data->render_buffers;
	const RenderSceneDataRD *scene_data = render_data->scene_data;
	if (rb.is_null() || scene_data == nullptr || rb->get_view_count() != 1 || render_data->reflection_probe.is_valid()) {
		return;
	}
	// The screen space reflections only exist in Forward+.
	if (!rb->get_can_be_storage()) {
		WARN_PRINT_ONCE("EretheaRayTracedReflections needs the Forward+ renderer. It does nothing with the current renderer.");
		return;
	}

	if (render_resources == nullptr) {
		render_resources = memnew(RenderResources);
		Vector<String> modes;
		modes.push_back("");
		render_resources->shader.initialize(modes);
		render_resources->version = render_resources->shader.version_create();
		render_resources->pipeline = RD::get_singleton()->compute_pipeline_create(render_resources->shader.version_get_shader(render_resources->version, 0));
		RendererRD::SSEffects::erethea_trace_reflections = &trace_reflections;
	}

	// The geometry around the camera is gathered from the next view on.
	EretheaRayTracingScene::request(max_distance);
	render_resources->render_buffers = rb.ptr();
	render_resources->frame = RSG::rasterizer->get_frame_number();
	render_resources->tlas = EretheaRayTracingScene::get_tlas(scene_data);
	render_resources->view_to_world = scene_data->cam_transform;
	render_resources->max_distance = max_distance;
#endif // RD_ENABLED
}

void EretheaRayTracedReflections::_free_render_resources() {
#ifdef RD_ENABLED
	EretheaRayTracingScene::free_resources();
	if (render_resources != nullptr) {
		RendererRD::SSEffects::erethea_trace_reflections = nullptr;
		render_resources->shader.version_free(render_resources->version);
		memdelete(render_resources);
		render_resources = nullptr;
	}
#endif // RD_ENABLED
}

void EretheaRayTracedReflections::finish() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (rs != nullptr) {
		rs->call_on_render_thread(callable_mp_static(&EretheaRayTracedReflections::_free_render_resources));
	}
}

EretheaRayTracedReflections::EretheaRayTracedReflections() {
	set_needs_normal_roughness(true);

	RenderingServer *rs = RenderingServer::get_singleton();
	if (rs != nullptr && get_rid().is_valid()) {
		// CompositorEffect calls the _render_callback() virtual method, which
		// only scripts and extensions can override, so point the effect at
		// this class's own callback instead.
		rs->compositor_effect_set_callback(get_rid(), RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_PRE_OPAQUE, callable_mp(this, &EretheaRayTracedReflections::_render));
	}
}

/**************************************************************************/
/*  erethea_ray_tracing_scene.cpp                                         */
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

#include "erethea_ray_tracing_scene.h"

#ifdef RD_ENABLED
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "servers/rendering/renderer_compositor.h"
#include "servers/rendering/renderer_rd/renderer_scene_render_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_data_rd.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_globals.h"

namespace {

// A triangle surface of a mesh, with the copies of its positions (in the rest
// pose, as 32-bit floats) and indices that the acceleration structures read.
struct SurfaceGeometry {
	int surface = 0;
	RID vertex_buffer;
	RID index_buffer;
	uint32_t vertex_count = 0;
	uint32_t index_count = 0;
};

// The bottom level acceleration structure of a mesh.
struct MeshBLAS {
	RID blas;
	LocalVector<SurfaceGeometry> surfaces;
	int surface_count = 0;
	AABB aabb;
	uint64_t last_used_frame = 0;
};

// The bottom level acceleration structure of a mesh instance whose vertices
// move (a skeleton or blend shapes): built from copies of the vertices that
// the renderer deformed, and again in each frame they change. It reads the
// index buffers of its mesh's MeshBLAS.
struct DeformedBLAS {
	RID mesh;
	RID blas;
	// Per surface of the mesh's MeshBLAS: the copy of the deformed positions
	// and their stride, or RID() and 0 where the rest pose is used.
	LocalVector<RID> positions;
	LocalVector<uint32_t> strides;
	uint64_t built_change = 0;
	uint64_t last_used_frame = 0;
};

// The transforms of the instances of a MultiMesh, read from its buffer now and
// then: reading it back from the graphics card every frame would stall.
struct MultiMeshTransforms {
	LocalVector<Transform3D> transforms;
	int instance_count = 0;
	uint64_t refreshed_frame = 0;
};
// The structures of the scene. Only touched on the rendering thread.
struct SceneResources {
	HashMap<RID, MeshBLAS> meshes;
	// By mesh instance.
	HashMap<RID, DeformedBLAS> deformed;
	HashMap<RID, MultiMeshTransforms> multimeshes;
	RID tlas;
	uint32_t tlas_capacity = 0;
	LocalVector<RD::AccelerationStructureInstance> instances;
	uint64_t last_cleanup_frame = 0;
	// The view the structure was last built for: the frame and the geometry
	// that the renderer gathered for that view.
	uint64_t built_frame = UINT64_MAX;
	const void *built_geometry = nullptr;
	Transform3D built_camera;
};

SceneResources *scene = nullptr;

// A mesh unused for this many frames gives its memory back.
constexpr uint64_t UNUSED_MESH_FRAMES = 600;
// The transforms of a MultiMesh are read again after this many frames, or when
// its number of instances changes.
constexpr uint64_t MULTIMESH_REFRESH_FRAMES = 60;
void free_deformed(DeformedBLAS &p_deformed) {
	RD *rd = RD::get_singleton();
	// The structure first: the rendering device frees what depends on a buffer
	// along with it.
	if (p_deformed.blas.is_valid()) {
		rd->free_rid(p_deformed.blas);
	}
	for (const RID &buffer : p_deformed.positions) {
		if (buffer.is_valid()) {
			rd->free_rid(buffer);
		}
	}
	p_deformed.blas = RID();
	p_deformed.positions.clear();
	p_deformed.strides.clear();
}

void free_mesh(RID p_mesh_rid, MeshBLAS &p_mesh) {
	RD *rd = RD::get_singleton();
	// The deformed structures of this mesh read its index buffers.
	LocalVector<RID> deformed;
	for (KeyValue<RID, DeformedBLAS> &E : scene->deformed) {
		if (E.value.mesh == p_mesh_rid) {
			free_deformed(E.value);
			deformed.push_back(E.key);
		}
	}
	for (const RID &mesh_instance : deformed) {
		scene->deformed.erase(mesh_instance);
	}

	if (p_mesh.blas.is_valid()) {
		rd->free_rid(p_mesh.blas);
	}
	for (const SurfaceGeometry &surface : p_mesh.surfaces) {
		rd->free_rid(surface.vertex_buffer);
		rd->free_rid(surface.index_buffer);
	}
	p_mesh.blas = RID();
	p_mesh.surfaces.clear();
}

// The acceleration structure of a static mesh, built the first time and when
// the mesh changes. The positions come from the mesh's data, read back once.
RID get_mesh_blas(RID p_mesh, uint64_t p_frame) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	if (!mesh_storage->owns_mesh(p_mesh)) {
		return RID();
	}
	const int surface_count = mesh_storage->mesh_get_surface_count(p_mesh);
	const AABB aabb = mesh_storage->mesh_get_aabb(p_mesh, RID());

	MeshBLAS *mesh = scene->meshes.getptr(p_mesh);
	if (mesh != nullptr && mesh->surface_count == surface_count && mesh->aabb == aabb) {
		mesh->last_used_frame = p_frame;
		return mesh->blas;
	}
	if (mesh == nullptr) {
		mesh = &scene->meshes.insert(p_mesh, MeshBLAS())->value;
	} else {
		free_mesh(p_mesh, *mesh);
	}
	mesh->surface_count = surface_count;
	mesh->aabb = aabb;
	mesh->last_used_frame = p_frame;

	RD *rd = RD::get_singleton();
	LocalVector<RD::AccelerationStructureGeometry> geometries;
	for (int surface = 0; surface < surface_count; surface++) {
		// Through a const pointer, so that the virtual (RID, int) overload is
		// chosen instead of the inline one that returns the internal surface.
		const RenderingServerTypes::SurfaceData data = static_cast<const RendererRD::MeshStorage *>(mesh_storage)->mesh_get_surface(p_mesh, surface);
		if (data.primitive != RSE::PRIMITIVE_TRIANGLES) {
			continue;
		}
		const Array arrays = RenderingServer::get_singleton()->mesh_create_arrays_from_surface_data(data);
		if (arrays.size() != RSE::ARRAY_MAX) {
			continue;
		}
		const PackedVector3Array vertices = arrays[RSE::ARRAY_VERTEX];
		const PackedInt32Array indices = arrays[RSE::ARRAY_INDEX];
		const uint32_t vertex_count = vertices.size();
		const uint32_t index_count = indices.is_empty() ? vertex_count - vertex_count % 3 : indices.size() - indices.size() % 3;
		if (vertex_count == 0 || index_count == 0) {
			continue;
		}

		// Positions as 32-bit floats, also in builds with double precision.
		LocalVector<float> positions;
		positions.resize(vertex_count * 3);
		for (uint32_t i = 0; i < vertex_count; i++) {
			positions[i * 3 + 0] = vertices[i].x;
			positions[i * 3 + 1] = vertices[i].y;
			positions[i * 3 + 2] = vertices[i].z;
		}
		LocalVector<uint32_t> triangle_indices;
		triangle_indices.resize(index_count);
		for (uint32_t i = 0; i < index_count; i++) {
			triangle_indices[i] = indices.is_empty() ? i : uint32_t(indices[i]);
		}

		const RID vertex_buffer = rd->vertex_buffer_create(positions.size() * sizeof(float), Span<uint8_t>((uint8_t *)positions.ptr(), positions.size() * sizeof(float)), RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
		const RID index_buffer = rd->index_buffer_create(index_count, RD::INDEX_BUFFER_FORMAT_UINT32, Span<uint8_t>((uint8_t *)triangle_indices.ptr(), triangle_indices.size() * sizeof(uint32_t)), false, RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
		SurfaceGeometry surface_geometry;
		surface_geometry.surface = surface;
		surface_geometry.vertex_buffer = vertex_buffer;
		surface_geometry.index_buffer = index_buffer;
		surface_geometry.vertex_count = vertex_count;
		surface_geometry.index_count = index_count;
		mesh->surfaces.push_back(surface_geometry);

		RD::AccelerationStructureGeometry geometry;
		geometry.flags = RD::ACCELERATION_STRUCTURE_GEOMETRY_OPAQUE_BIT;
		geometry.vertex_buffer = vertex_buffer;
		geometry.vertex_stride = sizeof(float) * 3;
		geometry.vertex_count = vertex_count;
		geometry.vertex_format = RD::DATA_FORMAT_R32G32B32_SFLOAT;
		geometry.index_buffer = index_buffer;
		geometry.index_count = index_count;
		geometries.push_back(geometry);
	}

	if (!geometries.is_empty()) {
		mesh->blas = rd->blas_create(geometries, RD::ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT);
		if (mesh->blas.is_valid() && rd->blas_build(mesh->blas) != OK) {
			free_mesh(p_mesh, *mesh);
		}
	}
	return mesh->blas;
}

bool same_strides(const LocalVector<uint32_t> &p_a, const LocalVector<uint32_t> &p_b) {
	if (p_a.size() != p_b.size()) {
		return false;
	}
	for (uint32_t i = 0; i < p_a.size(); i++) {
		if (p_a[i] != p_b[i]) {
			return false;
		}
	}
	return true;
}

// The acceleration structure of a mesh instance with a skeleton or blend
// shapes, in the pose that the renderer drew this frame: its deformed
// positions are copied on the graphics card and the structure is built again,
// only in the frames they changed. Falls back to the rest pose of the mesh.
RID get_deformed_blas(RID p_mesh_instance, RID p_mesh, uint64_t p_frame) {
	const RID mesh_blas = get_mesh_blas(p_mesh, p_frame);
	MeshBLAS *mesh = mesh_blas.is_valid() ? scene->meshes.getptr(p_mesh) : nullptr;
	if (mesh == nullptr) {
		return RID();
	}
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();

	// Where the renderer left the deformed vertices of each surface.
	const uint32_t surface_count = mesh->surfaces.size();
	LocalVector<RID> sources;
	LocalVector<uint32_t> strides;
	sources.resize(surface_count);
	strides.resize(surface_count);
	uint64_t last_change = 0;
	bool deformed = false;
	for (uint32_t i = 0; i < surface_count; i++) {
		uint32_t vertex_count = 0;
		uint32_t stride = 0;
		uint64_t change = 0;
		const RID source = mesh_storage->erethea_mesh_instance_get_surface_vertices(p_mesh_instance, mesh->surfaces[i].surface, vertex_count, stride, change);
		if (source.is_valid() && vertex_count == mesh->surfaces[i].vertex_count) {
			sources[i] = source;
			strides[i] = stride;
			last_change = MAX(last_change, change);
			deformed = true;
		} else {
			sources[i] = RID();
			strides[i] = 0;
		}
	}
	if (!deformed) {
		return mesh_blas;
	}

	RD *rd = RD::get_singleton();
	DeformedBLAS *instance = scene->deformed.getptr(p_mesh_instance);
	if (instance != nullptr && (instance->mesh != p_mesh || !same_strides(instance->strides, strides))) {
		free_deformed(*instance);
		scene->deformed.erase(p_mesh_instance);
		instance = nullptr;
	}
	if (instance == nullptr) {
		instance = &scene->deformed.insert(p_mesh_instance, DeformedBLAS())->value;
		instance->mesh = p_mesh;
		instance->strides = strides;
		instance->positions.resize(surface_count);

		LocalVector<RD::AccelerationStructureGeometry> geometries;
		for (uint32_t i = 0; i < surface_count; i++) {
			const SurfaceGeometry &surface = mesh->surfaces[i];
			RD::AccelerationStructureGeometry geometry;
			geometry.flags = RD::ACCELERATION_STRUCTURE_GEOMETRY_OPAQUE_BIT;
			geometry.vertex_count = surface.vertex_count;
			geometry.vertex_format = RD::DATA_FORMAT_R32G32B32_SFLOAT;
			geometry.index_buffer = surface.index_buffer;
			geometry.index_count = surface.index_count;
			if (sources[i].is_valid()) {
				instance->positions[i] = rd->vertex_buffer_create(surface.vertex_count * strides[i], Span<uint8_t>(), RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
				geometry.vertex_buffer = instance->positions[i];
				geometry.vertex_stride = strides[i];
			} else {
				instance->positions[i] = RID();
				geometry.vertex_buffer = surface.vertex_buffer;
				geometry.vertex_stride = sizeof(float) * 3;
			}
			if (geometry.vertex_buffer.is_null()) {
				free_deformed(*instance);
				scene->deformed.erase(p_mesh_instance);
				return mesh_blas;
			}
			geometries.push_back(geometry);
		}
		instance->blas = rd->blas_create(geometries, RD::ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT);
		if (instance->blas.is_null()) {
			free_deformed(*instance);
			scene->deformed.erase(p_mesh_instance);
			return mesh_blas;
		}
	}
	instance->last_used_frame = p_frame;

	if (instance->built_change != last_change) {
		for (uint32_t i = 0; i < surface_count; i++) {
			if (sources[i].is_valid()) {
				rd->buffer_copy(sources[i], instance->positions[i], 0, 0, mesh->surfaces[i].vertex_count * strides[i]);
			}
		}
		if (rd->blas_build(instance->blas) != OK) {
			free_deformed(*instance);
			scene->deformed.erase(p_mesh_instance);
			return mesh_blas;
		}
		instance->built_change = last_change;
	}
	return instance->blas;
}

// The transforms of the visible instances of a 3D MultiMesh.
const LocalVector<Transform3D> *get_multimesh_transforms(RID p_multimesh, uint64_t p_frame) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	if (!mesh_storage->owns_multimesh(p_multimesh) || mesh_storage->multimesh_get_transform_format(p_multimesh) != RSE::MULTIMESH_TRANSFORM_3D) {
		return nullptr;
	}
	int count = mesh_storage->multimesh_get_instance_count(p_multimesh);
	const int visible = mesh_storage->multimesh_get_visible_instances(p_multimesh);
	if (visible >= 0) {
		count = MIN(count, visible);
	}

	MultiMeshTransforms *cache = scene->multimeshes.getptr(p_multimesh);
	if (cache == nullptr) {
		cache = &scene->multimeshes.insert(p_multimesh, MultiMeshTransforms())->value;
	} else if (cache->instance_count == count && p_frame - cache->refreshed_frame < MULTIMESH_REFRESH_FRAMES) {
		return &cache->transforms;
	}

	// 12 floats per transform, then the color and the custom data, if used.
	const int stride = 12 + (mesh_storage->multimesh_uses_colors(p_multimesh) ? 4 : 0) + (mesh_storage->multimesh_uses_custom_data(p_multimesh) ? 4 : 0);
	const Vector<float> buffer = mesh_storage->multimesh_get_buffer(p_multimesh);
	count = MIN(count, int(buffer.size() / stride));
	cache->transforms.resize(MAX(count, 0));
	const float *r = buffer.ptr();
	for (int i = 0; i < count; i++) {
		const float *t = r + i * stride;
		cache->transforms[i] = Transform3D(t[0], t[1], t[2], t[4], t[5], t[6], t[8], t[9], t[10], t[3], t[7], t[11]);
	}
	cache->instance_count = count;
	cache->refreshed_frame = p_frame;
	return &cache->transforms;
}

// Gives back the memory of the meshes that weren't used for a while.
void free_unused_meshes(uint64_t p_frame) {
	if (p_frame - scene->last_cleanup_frame < 60) {
		return;
	}
	scene->last_cleanup_frame = p_frame;
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	LocalVector<RID> unused_deformed;
	for (KeyValue<RID, DeformedBLAS> &E : scene->deformed) {
		if (p_frame - E.value.last_used_frame > UNUSED_MESH_FRAMES || !mesh_storage->owns_mesh_instance(E.key)) {
			free_deformed(E.value);
			unused_deformed.push_back(E.key);
		}
	}
	for (const RID &mesh_instance : unused_deformed) {
		scene->deformed.erase(mesh_instance);
	}
	LocalVector<RID> unused;
	for (KeyValue<RID, MeshBLAS> &E : scene->meshes) {
		if (p_frame - E.value.last_used_frame > UNUSED_MESH_FRAMES || !mesh_storage->owns_mesh(E.key)) {
			free_mesh(E.key, E.value);
			unused.push_back(E.key);
		}
	}
	for (const RID &mesh : unused) {
		scene->meshes.erase(mesh);
	}
	LocalVector<RID> unused_multimeshes;
	for (const KeyValue<RID, MultiMeshTransforms> &E : scene->multimeshes) {
		if (p_frame - E.value.refreshed_frame > UNUSED_MESH_FRAMES || !mesh_storage->owns_multimesh(E.key)) {
			unused_multimeshes.push_back(E.key);
		}
	}
	for (const RID &multimesh : unused_multimeshes) {
		scene->multimeshes.erase(multimesh);
	}
}

} // namespace
#endif // RD_ENABLED

void EretheaRayTracingScene::request(float p_max_distance) {
#ifdef RD_ENABLED
	RendererSceneRenderRD *scene_render = RendererSceneRenderRD::get_singleton();
	ERR_FAIL_NULL(scene_render);
	scene_render->erethea_request_ray_tracing(p_max_distance);
#endif // RD_ENABLED
}

RID EretheaRayTracingScene::get_tlas(const RenderSceneDataRD *p_scene_data) {
#ifdef RD_ENABLED
	ERR_FAIL_NULL_V(p_scene_data, RID());
	RendererSceneRenderRD *scene_render = RendererSceneRenderRD::get_singleton();
	ERR_FAIL_NULL_V(scene_render, RID());
	if (scene == nullptr) {
		scene = memnew(SceneResources);
	}
	const PagedArray<RenderGeometryInstance *> *geometry = scene_render->erethea_get_ray_tracing_instances();
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	if (scene->built_frame == frame && scene->built_geometry == geometry && scene->built_camera == p_scene_data->cam_transform) {
		return scene->instances.is_empty() ? RID() : scene->tlas;
	}
	scene->built_frame = frame;
	scene->built_geometry = geometry;
	scene->built_camera = p_scene_data->cam_transform;

	// The largest distance that an effect asked for in this frame.
	const float max_distance = scene_render->erethea_get_ray_tracing_radius();
	LocalVector<RD::AccelerationStructureInstance> &instances = scene->instances;
	instances.clear();
	if (geometry != nullptr) {
		RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
		const Vector3 camera_position = p_scene_data->cam_transform.origin;
		RD::AccelerationStructureInstance as_instance;
		as_instance.mask = 0xFF;
		// Ray queries use no hit shader binding table, but the instance needs
		// a range: one hit group, at the start.
		as_instance.hit_sbt_range = RD::HitShaderBindingTableRange(uint64_t(1) << 32);
		as_instance.flags = RD::ACCELERATION_STRUCTURE_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT | RD::ACCELERATION_STRUCTURE_INSTANCE_FORCE_OPAQUE_BIT;

		for (uint64_t i = 0; i < geometry->size(); i++) {
			const RenderGeometryInstanceBase *instance = static_cast<const RenderGeometryInstanceBase *>((*geometry)[i]);
			if (instance == nullptr || instance->data == nullptr) {
				continue;
			}
			if (instance->data->base_type == RSE::INSTANCE_MESH) {
				// A mesh with a skeleton or blend shapes has its own mesh
				// instance, where the renderer leaves the vertices it draws.
				as_instance.blas = instance->mesh_instance.is_valid() ? get_deformed_blas(instance->mesh_instance, instance->data->base, frame) : get_mesh_blas(instance->data->base, frame);
				if (as_instance.blas.is_valid()) {
					as_instance.transform = instance->transform;
					instances.push_back(as_instance);
				}
			} else if (instance->data->base_type == RSE::INSTANCE_MULTIMESH && instance->data->skeleton.is_null()) {
				// Each instance of a MultiMesh (trees, grass, rocks) shares the
				// structure of its mesh. Only those near the camera go in.
				const RID multimesh = instance->data->base;
				as_instance.blas = get_mesh_blas(mesh_storage->multimesh_get_mesh(multimesh), frame);
				const LocalVector<Transform3D> *transforms = as_instance.blas.is_valid() ? get_multimesh_transforms(multimesh, frame) : nullptr;
				if (transforms == nullptr) {
					continue;
				}
				for (const Transform3D &local : *transforms) {
					as_instance.transform = instance->transform * local;
					if (as_instance.transform.origin.distance_squared_to(camera_position) <= max_distance * max_distance) {
						instances.push_back(as_instance);
					}
				}
			}
		}
	}
	free_unused_meshes(frame);
	if (instances.is_empty()) {
		return RID();
	}

	RD *rd = RD::get_singleton();
	if (scene->tlas.is_null() || scene->tlas_capacity < instances.size()) {
		if (scene->tlas.is_valid()) {
			rd->free_rid(scene->tlas);
		}
		scene->tlas_capacity = MAX(instances.size(), 64u) * 2;
		scene->tlas = rd->tlas_create(scene->tlas_capacity, RD::ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT);
	}
	if (scene->tlas.is_null() || rd->tlas_build(scene->tlas, instances) != OK) {
		instances.clear();
		return RID();
	}
	return scene->tlas;
#else
	return RID();
#endif // RD_ENABLED
}

void EretheaRayTracingScene::free_resources() {
#ifdef RD_ENABLED
	if (scene == nullptr) {
		return;
	}
	RD *rd = RD::get_singleton();
	for (KeyValue<RID, MeshBLAS> &E : scene->meshes) {
		free_mesh(E.key, E.value);
	}
	scene->meshes.clear();
	scene->multimeshes.clear();
	if (scene->tlas.is_valid()) {
		rd->free_rid(scene->tlas);
	}
	memdelete(scene);
	scene = nullptr;
#endif // RD_ENABLED
}

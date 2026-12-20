// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The voxel terrain of the level (docs/dead-air/VOXEL_TERRAIN.md, "Picture"): its chunks' meshes taken from the core's
// stream, kept in one vertex and one index buffer and drawn by one indirect call a pass, and the maps of its topmost
// surface - the heights and the materials - every other part of the renderer reads the terrain by.
#pragma once

namespace xray::render::RENDER_NAMESPACE
{
class CBackend;
class CTexture;
struct DaVegLight;

// The terrain of the level under way is in the picture. (False on a level without one.)
bool da_voxel_active();

// Main thread: the level's terrain (before anything that reads its maps), its end, the device's.
void da_voxel_level_load();
void da_voxel_level_unload();
void da_voxel_destroy();

// Main thread, in Calculate, outside any pass: the chunks of the frame, what is new of them to the GPU, the view's draws.
void da_voxel_frame(CBackend& cmd);
void da_voxel_render_gbuffer(CBackend& cmd);

// A pass's draws are picked on its own context before its map is set (cut), then drawn.
bool da_voxel_casts(u32 cascade);
void da_voxel_cut_cascade(CBackend& cmd, u32 cascade, const Fmatrix& combine);
void da_voxel_render_cascade(CBackend& cmd, u32 cascade);
void da_voxel_cut_rain(CBackend& cmd, const Fmatrix& combine);
void da_voxel_render_rain(CBackend& cmd);
void da_voxel_lights_prepare(CBackend& cmd, const DaVegLight* lights, u32 count);
bool da_voxel_light_casts(const void* light);
void da_voxel_render_light(CBackend& cmd, const void* light);

// The maps of the topmost surface, a texel a column, for the passes that work on the ground from above.
struct DaVoxelMaps
{
    gvk::ShaderResourceView* heights{}; // R16_UNORM: 65535 parts, `unit` metres each, over origin.y
    gvk::ShaderResourceView* ids{};     // R8_UINT: the material
    Fvector origin{};
    float voxel{}, unit{};
    u32 size[2]{};
    u32 grass{};  // the materials grass may grow on, a bit each
    u32 serial{}; // raised with every change
};
bool da_voxel_maps(DaVoxelMaps& out);
// What changed in the maps since `serial`, which becomes theirs; false for nothing.
bool da_voxel_changed(u32& serial, Fbox& box);
// The constants of r3\da_voxel_ground.h for a pass that binds the maps to its registers; empty maps are no terrain.
constexpr u32 kVoxelHeightsSlot = 12, kVoxelIdsSlot = 13;
void da_voxel_ground_constants(CBackend& cmd, const DaVoxelMaps& maps);

// What the ray tracing scene holds of the terrain (da_rt_scene.cpp): the drawn chunks by their ids, with their place in
// the shared buffers, and what a hit reads its material by (rt/rt_geometry.hlsli rt_voxel_albedo).
struct DaVoxelChunk
{
    u32 id, serial; // a mesh's id is used again: the serial tells one from the next
    u32 first_vertex, vertices, first_index, indices;
    Fvector base; // of the positions, with
    float unit;   // metres of one part
};
struct DaVoxelRays
{
    gvk::Buffer* vertices{};
    gvk::Buffer* indices{};
    gvk::Buffer* palette{};         // the materials' rows, then the maps' place
    gvk::ShaderResourceView* ids{}; // R8_UNORM
};
bool da_voxel_rays(DaVoxelRays& out, xr_vector<DaVoxelChunk>& chunks);

// The eye's distance a level of detail reaches over the least one (r__voxel_detail, the presets' ladder).
extern float ps_r__voxel_detail;
} // namespace xray::render::RENDER_NAMESPACE

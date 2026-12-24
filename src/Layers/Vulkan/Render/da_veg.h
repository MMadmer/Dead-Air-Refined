// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The vegetation core (docs/dead-air/TREES.md, SHRUBS.md): the level's trees and bushes (da_trees.cpp). The stock models
// they replace leave the sector hierarchies at level load; every frame the core walks the plants against the view, the sun
// cascades, the rain map and the shadowed local lights, bends the bushes and draws the plants' meshes - the hooks below are
// the renderer's only contact with it.
#pragma once

namespace xray::load
{
class Graph;
}

namespace xray::render
{
class CBackend;
class dxRender_Visual;

// The shaders ship with the content: the plants can run.
bool da_veg_available();
// The plants stand on this level (its data names stock models, their switch is on).
bool da_veg_active();
// xrRender_sync_preset_derived: the columns of preset 0..4 (minimum..extreme), from the next frame.
void da_veg_apply_preset(u32 preset);
// The plants' steps of a level's loading, added after the overlays' and before the GPU-driven registry's: the census of the
// stock models, the plants' placements and templates, the replaced models out of their hierarchies; IRender::LEVEL_STANDS
// is one of them. level_Unload before the details; renderer destruction.
void da_veg_level_load(xray::load::Graph& load);
void da_veg_level_unload();
void da_veg_destroy();
// Top of CRender::Calculate (main thread, before any view walks the graph): a changed r__trees takes the
// stock models out of their hierarchies or puts them back (the GPU-driven registry and the ray tracing scene rebuilt).
void da_veg_apply_switch();
// CRender::Calculate, main thread, once the occlusion task is joined and the sun's and rain's phases are set up: the
// frame's instances in the view, the sun cascades and the rain map are picked on a worker while the main view culls.
void da_veg_frame_begin();
// CRender::Calculate, main thread, immediate context, before r_sun.run() (its task draws the cascades on a worker at
// once): the pick joined (made here if begin did not), the season tables, the records and the meshes' lists uploaded.
void da_veg_frame_prepare(CBackend& cmd);
// CRender::Render, immediate context, before the shadow maps' lists run and before the G-buffer: the frame's bends
// (r3\da_tree_mesh_bend.cs) into the buffer da_veg_frame_prepare sized. Nothing the draws' recording reads is made here.
void da_veg_bend(CBackend& cmd);
// The G-buffer, after the blade grass (r2_R_render.cpp): the plants' meshes, their far billboards.
void da_veg_render_gbuffer(CBackend& cmd);
// Sun cascade `cascade`: the vegetation casts into it this frame (a cascade with no other caster still opens its map
// for it); its draws, at the details site of render_phase_sun.cpp.
bool da_veg_casts(u32 cascade);
void da_veg_render_cascade(CBackend& cmd, u32 cascade);
// Sun cascade `cascade` on its own context before its map is set (render_phase_sun.cpp, beside da_clusters_cull): the
// plants it draws cut by the four side planes of its projection (`combine`, world to the map). Without this call the
// cascade draws every plant of its reach.
void da_veg_cut_cascade(CBackend& cmd, u32 cascade, const Fmatrix& combine);
// The main view's cut inside the clusters' second pass (da_clusters.cpp, after its pyramid is built, before the targets
// come back): against the stage's pyramid, in the break that pass makes anyway. Without this call the plants' G-buffer
// draws cut the view themselves in a break of their own.
void da_veg_cut_view(CBackend& cmd);
// The rain's occlusion map (r3_R_rain.cpp flush, the map bound with the rain's transform): the crowns shelter the
// ground under them as the stock models did.
bool da_veg_casts_rain();
void da_veg_render_rain(CBackend& cmd);
// The shadowed local lights of the frame (r2_R_lights.cpp, their transforms computed, before any is drawn): the
// plants in their reach; then each light's shadow map draws them.
struct DaVegLight
{
    const void* key{};
    Fvector position{}, direction{};
    float range{}, cone{};
    u32 smap_size{};
    Fmatrix combine{};
};
void da_veg_lights_prepare(CBackend& cmd, const DaVegLight* lights, u32 count);
bool da_veg_light_casts(const void* light);
void da_veg_render_light(CBackend& cmd, const void* light);
// The stock models standing replaced (their FLODs, out of the hierarchies): the ray tracing scene's stand-ins for the
// vegetation, which lives in the frame's buffers and in no acceleration structure (da_rt_scene.cpp).
void da_veg_replaced_visuals(xr_vector<dxRender_Visual*>& out);
// What a stand-in of the ray tracing scene (a replaced FLOD or one of its parts) stands for: its species' row in the vegetation tables (r3\da_shrub_common.h shrub_prof, shrub_seas), its
// template, and whether its stock cards keep their look all year (a dead plant, a Red Forest pine with its red
// needles) - the season-aware stand-ins of da_rt_scene.cpp (their cards thinned by the day's leaf share, coloured by
// the table).
struct DaVegStandIn
{
    u32 species{}, tmpl{};
    bool dead{};
};
bool da_veg_stand_in(const dxRender_Visual* visual, DaVegStandIn& out);
// The vegetation tables for those stand-ins: the buffer of the species' profile and season rows
// (rewritten when the day moves), a species' profile rows, the season block's first float4 and a species' season
// rows, the snow on the branches now; false while no plants stand.
bool da_veg_rt_tables(gvk::Buffer*& buffer, u32& prof_f4, u32& seas_first, u32& seas_f4, float& snow);
} // namespace xray::render

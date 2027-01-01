// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Volumetric seasonal snow, renderer side (docs/dead-air/SNOW.md, da_snow.h).
//
// Products for every shader (r3\da_snow_sample.h): $user$da_snow_level, the current snow depth of the whole
// level at 1 m with the coarse trails, and $user$da_snow_fine, the current depth of the trail window
// around the camera (its season part a cubic B-spline of the level fields). Both keep the previous
// frame's depth in their high half (exact motion vectors). For the snow layer alone: $user$da_snow_trod,
// how much of the fine window's snow prints compacted, and $user$da_snow_road, the distance to a road's
// edge (the wheel tracks).
//
// Frame, first on the main thread before Calculate() (da_snow_frame_publish, from CRender::OnCameraUpdated:
// the sun cascades recorded on worker threads from then on read its constants):
//   1. the level fields of xrEngine's bake (da_snow_field) go to the GPU once per bake, when snow first
//      shows on the level; the passes of the frame are decided, the windows placed, the constants set;
// then on the immediate context (da_snow_frame_prepare):
//   2. the trail windows scroll: the coarse map (L1, 37.5 cm) clears what it enters, the fine one (L0,
//      4.7 cm) takes L1's trails there;
//   3. the deformers of da_snow_stamps() are stamped (L0 near, L1 further out); snowfall refills;
//   4. L0 is pooled into L1 where prints were made;
//   5. the fine and the level depth are recomposited where anything changed, all of it when what the
//      composites read of the season moved, and once more on the next frame so the previous half settles.
// G-buffer: the clipmap snow grid (da_snow_render_grid). After the rain apply: the full-screen snow layer
// (da_snow_apply_layer). Every pass is skipped while the season has no snow.

#include "stdafx.h"
#include "xrCommon/xr_hash_map.h"
#include "da_snow.h"
#include "da_ground.h"
#include "da_prints.h"
#include "da_snow_gpu.h"
#include "da_veg_internal.h"

#include "xrCDB/Frustum.h"
#include "xrEngine/da_snow_field.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Environment.h"
#include "xrCore/Threading/TaskManager.hpp"

#include <memory>

namespace xray::render
{
namespace
{
using namespace da_snow_gpu;
using namespace da_snow_gpu::trails;

constexpr int k_fine_step = 8;   // L0 texels per window move
constexpr int k_coarse_step = 8; // L1 texels per window move
constexpr float k_grid_bias = 8.f / 16777216.f;
constexpr u32 k_cells = 32;      // grid cells per tile side
constexpr u32 k_max_tiles = 320;
constexpr u32 k_max_rings = 6;

// configs\engine\tracks.ltx
struct Prints
{
    float texel, sink_speed, rim_reach, fade, refill_steps;
    u32 most_prints;

    void Read(const Tuning::Section& in)
    {
        // (A group of da_snow_composite.cs reads seven cells of the level at most.)
        in(texel, "texel", 0.01f, 0.05f);
        in(sink_speed, "sink_speed");
        in(rim_reach, "rim_reach");
        in(fade, "fade");
        in(refill_steps, "refill_steps", 1.f);
        in(most_prints, "most_prints", 1, 65536);
    }

    float coarse_texel() const { return texel * float(k_pool); }
};
const Tuning::Table<Prints> g_prints{"engine_tracks_snow"};

// The rest is configs\engine\snow_drawn.ltx.
struct Preset
{
    u32 grid_n;    // grid cells per ring side; 0 = no grid (the layer only)
    float grid_s0; // finest grid spacing (m)
    u32 rings;
    float reach;   // grid reach (m)
};
struct Surface
{
    std::array<u32, k_presets> cells, rings;
    std::array<float, k_presets> spacing, reach, roof_reach;
    float reach_fade, thinnest, blend_cells, blend_share;
    // The first cascade is 20 m deep, its box a little more, and the second takes the same tiles - the band where the
    // two blend (dithered) reads both, and with no snow in the second the trails' shadows broke into noise from 15 m.
    float shadow_reach, second_shadow_from;
    float deepest;
    u32 kept;

    void Read(const Tuning::Section& in)
    {
        in(cells, "cells", 0, 1024);
        for (u32& of_ring : cells)
            of_ring -= of_ring % k_cells;
        in(rings, "rings", 0, k_max_rings);
        in(spacing, "spacing");
        in(reach, "reach");
        in(roof_reach, "roof_reach");
        in(reach_fade, "reach_fade");
        in(thinnest, "thinnest");
        in(blend_cells, "blend_cells", 1.f);
        in(blend_share, "blend_share", 0.f, 1.f);
        in(shadow_reach, "shadow_reach");
        in(second_shadow_from, "second_shadow_from");
        in(deepest, "deepest", 0.001f);
        in(kept, "kept");
    }

    Preset of(u32 preset) const { return {cells[preset], spacing[preset], rings[preset], reach[preset]}; }
};
const Tuning::Table<Surface> g_surface{"engine_snow_surface"};

struct Weight
{
    float fresh, settled, old, wet, slush, road, trodden, least_print;

    void Read(const Tuning::Section& in)
    {
        in(fresh, "fresh");
        in(settled, "settled");
        in(old, "old");
        in(wet, "wet");
        in(slush, "slush");
        in(road, "road");
        in(trodden, "trodden", 1.f);
        in(least_print, "least_print", 0.f, 1.f);
    }
};
const Tuning::Table<Weight> g_weight{"engine_snow_weight"};

struct Shine
{
    float bare_crown, glint_sun_height, glint_sun_from, glint_sun_gain, glint_range, detail_range;
    float dusting_depth, dusting_above, fresh_fall;
    Fvector3 settled_albedo;

    void Read(const Tuning::Section& in)
    {
        in(bare_crown, "bare_crown");
        in(glint_sun_height, "glint_sun_height");
        in(glint_sun_from, "glint_sun_from");
        in(glint_sun_gain, "glint_sun_gain");
        in(glint_range, "glint_range");
        in(detail_range, "detail_range");
        in(dusting_depth, "dusting_depth", EPS);
        in(dusting_above, "dusting_above");
        in(fresh_fall, "fresh_fall", EPS);
        in(settled_albedo, "settled_albedo");
    }
};
const Tuning::Table<Shine> g_light{"engine_snow_light"};

// A pair is the least and what the roll adds to it.
struct Stains
{
    float apart, wall_step, tree_share, thing_share, building_share;
    Fvector2 radius, tree_away, wall_away;
    int houses_round;
    u32 tree_roofs_most, thing_roofs_most, building_roofs_most;

    void Read(const Tuning::Section& in)
    {
        in(apart, "apart", 1.f);
        in(radius, "radius");
        in(houses_round, "houses_round", 0, 1000);
        in(tree_share, "tree_share");
        in(tree_roofs_most, "tree_roofs_most");
        in(tree_away, "tree_away");
        in(wall_step, "wall_step", 1.f);
        in(thing_share, "thing_share");
        in(thing_roofs_most, "thing_roofs_most");
        in(building_share, "building_share");
        in(building_roofs_most, "building_roofs_most");
        in(wall_away, "wall_away");
    }
};
const Tuning::Table<Stains> g_stains{"engine_snow_stains"};

constexpr pcstr k_name_fine = "$user$da_snow_fine";
constexpr pcstr k_name_roof = "$user$da_snow_roof"; // the prints on the shells, the near window's (da_snow_stamp.cs)
constexpr pcstr k_name_level = "$user$da_snow_level";
constexpr pcstr k_name_l0 = "$user$da_snow_l0";
constexpr pcstr k_name_l1 = "$user$da_snow_l1";
constexpr pcstr k_name_weights = "$user$da_snow_weights";
constexpr pcstr k_name_factors = "$user$da_snow_factors";
constexpr pcstr k_name_base = "$user$da_snow_base";
constexpr pcstr k_name_trod = "$user$da_snow_trod";
constexpr pcstr k_name_road = "$user$da_snow_road";
constexpr pcstr k_name_terrain = "$user$da_snow_ground";
constexpr pcstr k_name_shelter = "$user$da_snow_shelter";
constexpr pcstr k_name_clear = "$user$da_snow_clear";
constexpr pcstr k_name_top = "$user$da_snow_top";
constexpr pcstr k_name_walk = "$user$da_snow_walk";
constexpr pcstr k_name_overhang = "$user$da_snow_overhang";
// Yellow snow (stains_build): the stains by 8 m cells (R32_UINT: first << 12 | count) and the stains themselves
// (RGBA32F: x, z, radius, seed).
constexpr pcstr k_name_stain_cells = "$user$da_snow_stain_cells";
constexpr pcstr k_name_stains = "$user$da_snow_stains";
constexpr float k_stain_cell = 8.f;
constexpr pcstr k_name_ground_top = "$user$da_ground_top"; // da_ground.cpp
constexpr pcstr k_name_ground_base = "$user$da_ground_base"; // da_ground.cpp
constexpr pcstr k_name_ground_shore = "$user$da_ground_shore"; // da_ground.cpp
constexpr pcstr k_name_water_class = "$user$water_class";    // r4_water_field.cpp
// Metres to the road's edge the road texture holds at most (unorm 1).
constexpr float k_road_edge_max = 12.75f;

// What the composites read of the season, quantised to what the stored depth can show: S and Mc to one
// u16 depth step at the largest class factor (A_c up to 2.7, M_c up to 2), the residual shares to 1/256,
// the cap. Any change recomposites everything.
struct SeasonKey
{
    s32 v[10]{};
    float cap = 0.f;
    bool operator==(const SeasonKey& o) const { return !memcmp(v, o.v, sizeof(v)) && cap == o.cap; }
};

class CBlender_da_snow_grid : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: snow grid"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        constexpr u32 all = gvk::COLOR_WRITE_ENABLE_ALL;
        switch (C.iElement)
        {
        case 0:
            C.r_Pass("da_snow_grid", "da_snow_grid", false, TRUE, TRUE);
            C.r_Stencil(TRUE, gvk::CMP_ALWAYS, 0xff, 0x7f, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
            C.r_StencilRef(0x01);
            C.r_CullMode(gvk::LEGACY_CULL_NONE);
            // Targets: position, albedo, velocity. The albedo
            // under the grid stays for the layer's thin-snow see-through. Per-target masks need independent
            // blend: without it every target takes target 0's mask.
            C.RS.SetRS(XRRS_INDEPENDENTBLEND, TRUE);
            C.RS.SetRS(gvk::RS_COLORWRITEENABLE, all);
            C.RS.SetRS(gvk::RS_COLORWRITEENABLE1, 0u);
            C.RS.SetRS(gvk::RS_COLORWRITEENABLE2, all);
            C.RS.SetRS(gvk::RS_COLORWRITEENABLE3, 0u);
            C.r_Texture("s_da_snow_fine", k_name_fine);
            C.r_Texture("s_da_snow_level", k_name_level);
            C.r_Texture("s_da_sn_base", k_name_base);
            C.r_Texture("s_da_ground_base", k_name_ground_base);
            C.r_Texture("s_da_ground_shore", k_name_ground_shore);
            C.r_Texture("s_da_sn_weights", k_name_weights);
            // the frozen water the grid crosses (da_snow_ice.h)
            C.r_Texture("s_water_field", r2_RT_water_field);
            C.r_Texture("s_water_class", k_name_water_class);
            C.r_End();
            break;
        case 1:
            // The albedo under the sky pixels, before the grid can cover any of them.
            C.r_Pass("da_fullscreen", "da_snow_skyfill", false, FALSE, FALSE);
            C.r_Stencil(TRUE, gvk::CMP_EQUAL, 0xff, 0x00, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_KEEP);
            C.r_StencilRef(0x00);
            C.r_CullMode(gvk::LEGACY_CULL_NONE);
            C.RS.SetRS(XRRS_INDEPENDENTBLEND, TRUE);
            C.RS.SetRS(gvk::RS_COLORWRITEENABLE, 0u);
            C.RS.SetRS(gvk::RS_COLORWRITEENABLE1, all);
            C.RS.SetRS(gvk::RS_COLORWRITEENABLE2, 0u);
            C.RS.SetRS(gvk::RS_COLORWRITEENABLE3, 0u);
            C.r_End();
            break;
        case 2:
            // The snow shells (da_ground.cpp): written like the grid, the albedo under them kept.
            C.r_Pass("da_snow_shell", "da_snow_shell", false, TRUE, TRUE);
            C.r_Stencil(TRUE, gvk::CMP_ALWAYS, 0xff, 0x7f, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
            C.r_StencilRef(0x01);
            C.r_CullMode(gvk::LEGACY_CULL_NONE);
            C.RS.SetRS(XRRS_INDEPENDENTBLEND, TRUE);
            C.RS.SetRS(gvk::RS_COLORWRITEENABLE, all);
            C.RS.SetRS(gvk::RS_COLORWRITEENABLE1, 0u);
            C.RS.SetRS(gvk::RS_COLORWRITEENABLE2, all);
            C.RS.SetRS(gvk::RS_COLORWRITEENABLE3, 0u);
            C.r_Texture("s_da_sn_factors", k_name_factors);
            C.r_Texture("s_da_sn_roof", k_name_roof);
            C.r_End();
            break;
        case 3:
            // The grid in the near sun cascade: depth only.
            C.r_Pass("da_snow_grid_shadow", "null", FALSE, TRUE, TRUE, FALSE);
            C.r_CullMode(gvk::LEGACY_CULL_NONE);
            C.r_Texture("s_da_snow_fine", k_name_fine);
            C.r_Texture("s_da_snow_level", k_name_level);
            C.r_Texture("s_da_sn_base", k_name_base);
            C.r_Texture("s_da_ground_base", k_name_ground_base);
            C.r_Texture("s_da_ground_shore", k_name_ground_shore);
            C.r_Texture("s_water_field", r2_RT_water_field);
            C.r_Texture("s_water_class", k_name_water_class);
            C.r_End();
            break;
        default: break;
        }
    }
};

class CBlender_da_snow_layer : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: snow layer"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        constexpr u32 all = gvk::COLOR_WRITE_ENABLE_ALL;
        constexpr u32 r = gvk::COLORWRITEENABLE_RED, g = gvk::COLORWRITEENABLE_GREEN, a = gvk::COLORWRITEENABLE_ALPHA;
        switch (C.iElement)
        {
        case 0:
            C.r_Pass("da_fullscreen", "da_snow_layer", false, FALSE, FALSE);
            C.r_Stencil(TRUE, gvk::CMP_EQUAL, 0x01, 0x00, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_KEEP);
            C.r_StencilRef(0x01);
            C.r_CullMode(gvk::LEGACY_CULL_NONE);
            C.r_ColorWriteEnable(true, true, true, true);
            C.r_Texture("s_position", r2_RT_P);
            C.r_Texture("s_diffuse", r2_RT_albedo);
            C.r_Texture("s_da_snow_fine", k_name_fine);
            C.r_Texture("s_da_snow_level", k_name_level);
            C.r_Texture("s_da_sn_weights", k_name_weights);
            C.r_Texture("s_da_sn_factors", k_name_factors);
            C.r_Texture("s_da_sn_base", k_name_base);
            C.r_Texture("s_da_sn_shelter", k_name_shelter);
            C.r_Texture("s_da_sn_overhang", k_name_overhang);
            C.r_Texture("s_da_ground_base", k_name_ground_base);
            C.r_Texture("s_da_ground_shore", k_name_ground_shore);
            C.r_Texture("s_da_sn_trod", k_name_trod);
            C.r_Texture("s_da_sn_road", k_name_road);
            C.r_Texture("s_da_ground_top", k_name_ground_top);
            C.r_Texture("s_da_sn_top", k_name_top);
            C.r_Texture("s_da_sn_roof", k_name_roof);
            C.r_Texture("s_da_sn_stain_cells", k_name_stain_cells);
            C.r_Texture("s_da_sn_stains", k_name_stains);
            C.r_Texture("s_water_field", r2_RT_water_field);
            C.r_Texture("s_water_class", k_name_water_class);
            C.r_End();
            break;
        case 1:
            C.r_Pass("da_fullscreen", "da_snow_apply", false, FALSE, FALSE);
            C.r_Stencil(TRUE, gvk::CMP_EQUAL, 0x01, 0x00, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_KEEP);
            C.r_StencilRef(0x01);
            C.r_CullMode(gvk::LEGACY_CULL_NONE);
            // The position (the normal's xy and the material word; the depth stays) and the albedo.
            // (independent blend: else the albedo would take the position's mask and keep its old blue)
            C.RS.SetRS(XRRS_INDEPENDENTBLEND, TRUE);
            C.RS.SetRS(gvk::RS_COLORWRITEENABLE, r | g | a);
            C.RS.SetRS(gvk::RS_COLORWRITEENABLE1, all);
            C.RS.SetRS(gvk::RS_COLORWRITEENABLE2, 0u);
            C.RS.SetRS(gvk::RS_COLORWRITEENABLE3, 0u);
            C.r_Texture("s_da_sn_tmp0", r2_RT_accum);
            C.r_Texture("s_da_sn_tmp1", r2_RT_generic1);
            C.r_End();
            break;
        default: break;
        }
    }
};

struct State
{
    u32 preset = k_presets - 1;
    u32 preset_pending = k_presets - 1; // da_snow_apply_preset, taken at the next frame

    // passes
    Compute cs_clear, cs_stamp, cs_scroll, cs_refill, cs_pool, cs_composite, cs_level;
    CBlender_da_snow_grid b_grid;
    CBlender_da_snow_layer b_layer;
    ref_shader s_grid, s_layer;
    bool shaders_tried = false;
    bool shaders_ok = false;

    // the level's bake
    u32 field_stamp = u32(-1);
    bool field = false;
    bool uploaded = false;
    u32 dim_x = 0, dim_z = 0;
    float texel = 1.f;
    Fvector2 origin{};
    float ymin = 0.f, yrange = 1.f;
    Texture weights, factors, base, level, road, terrain, shelter, top, walk, overhang, clear;
    Texture stain_cells, stains;
    xr_vector<float> crowns;  // by species, the area of the level's crowns (crown_shade)
    size_t crowns_of = 0;     // the plants counted in it
    xr_vector<Fvector4> stain_list; // for r__snow_stats
    Fvector4 stain_xf{}; // xy the stain grid's origin, z its cell (m), w cells per row (0: none)
    u32 terrain_version = 0; // counts the terrain uploads (da_snow_level_terrain)
    u32 wanted_ms = 0;       // the clock (Device.dwTimeGlobal) the season last had snow
    bool level_fresh = true;

    // trails
    Map l0, l1;
    Texture fine, trod, roof;
    bool fine_fresh = true;
    float refill_acc = 0.f;
    bool trails_live = false;

    // frame history
    SeasonKey season{};
    bool season_moved_prev = true;
    bool refilled_prev = false;
    bool l1_changed_prev = false;
    Rect level_rect_prev{};
    xr_vector<u32> dirty, dirty_prev, tiles;
    xr_vector<Fvector4> stamps;
    Buffer stamp_buf, tile_buf;

    // this frame
    u32 publish_frame = u32(-1);
    const SSnowFrame* frame = nullptr;
    float cap = 0.f;
    float share_open = 0.f, share_road = 0.f;
    float rho_open = 0.f;   // kg/m3 of the open snow now: how far a planted foot sinks into it
    float shade = 1.f;      // of the crowns' summer shade, what the day's leaves keep (crown_shade)
    bool layer_on = false;
    bool depth_on = false;
    Fvector4 fine_xf{}, level_xf{}, misc{};

    // grid
    gvk::Buffer* grid_vb = nullptr;
    gvk::Buffer* grid_ib = nullptr;
    ref_geom grid_geom;
    ref_geom quad_geom;

    // statistics of the last frame (r__snow_stats)
    u32 stat_stamps_near = 0, stat_stamps_far = 0, stat_tiles = 0, stat_level_texels = 0, stat_grid_tiles = 0;
    u32 stat_shell_chunks = 0;
    bool stat_full = false;
};
State g;

bool ensure_shaders()
{
    if (g.shaders_tried)
        return g.shaders_ok;
    g.shaders_tried = true;
    const std::pair<pcstr, pcstr> fields[] = {{"s_da_sn_weights", k_name_weights}, {"s_da_sn_factors", k_name_factors}};
    const std::pair<pcstr, pcstr> bases[] = {{"s_da_sn_base", k_name_base}, {"s_da_ground_base", k_name_ground_base}};
    // the shelter of covers: the window's (in its base) and the level's; the clearance of the entrances
    const std::pair<pcstr, pcstr> shelter = {"s_da_sn_shelter", k_name_shelter}, clear = {"s_da_sn_clear", k_name_clear};
    bool ok = g.cs_clear.create("da_snow_clear", {});
    ok = ok && g.cs_stamp.create("da_snow_stamp", {fields[0], fields[1], bases[0], bases[1], shelter, clear,
        {"s_da_sn_top", k_name_top}, {"s_da_sn_terrain", k_name_terrain}});
    ok = ok && g.cs_scroll.create("da_snow_scroll", {{"s_da_sn_l1", k_name_l1}});
    ok = ok && g.cs_refill.create("da_snow_refill", {});
    ok = ok && g.cs_pool.create("da_snow_pool", {{"s_da_sn_l0", k_name_l0}, fields[0], fields[1], bases[1], shelter, clear});
    ok = ok && g.cs_composite.create("da_snow_composite", {{"s_da_sn_l0", k_name_l0}, fields[0], fields[1], bases[1], shelter, clear});
    ok = ok && g.cs_level.create("da_snow_level", {{"s_da_sn_l1", k_name_l1}, fields[0], fields[1], shelter, clear});
    for (pcstr file : {"da_snow_grid.vs", "da_snow_grid.ps", "da_snow_skyfill.ps", "da_snow_layer.ps", "da_snow_apply.ps",
             "da_fullscreen.vs", "da_snow_shell.vs", "da_snow_shell.ps", "da_snow_grid_shadow.vs"})
        ok = ok && shader_exists(file);
    if (ok)
    {
        g.s_grid.create(&g.b_grid, "r2" DELIMITER "da_snow_grid");
        g.s_layer.create(&g.b_layer, "r2" DELIMITER "da_snow_layer");
        ok = g.s_grid && g.s_grid->E[0] && g.s_grid->E[1] && g.s_grid->E[2] && g.s_grid->E[3] && g.s_layer &&
            g.s_layer->E[0] && g.s_layer->E[1];
    }
    if (!ok)
        Msg("! [snow] the snow shaders are missing from the content: no snow");
    g.shaders_ok = ok;
    return ok;
}

// The names every consumer binds resolve from the first frame on, as empty textures.
void placeholders()
{
    if (!g.fine.named)
        g.fine.placeholder(k_name_fine, gvk::FORMAT_R32_UINT);
    if (!g.level.named)
        g.level.placeholder(k_name_level, gvk::FORMAT_R32_UINT);
    if (!g.weights.named)
        g.weights.placeholder(k_name_weights, gvk::FORMAT_R8G8B8A8_UNORM);
    if (!g.factors.named)
        g.factors.placeholder(k_name_factors, gvk::FORMAT_R8G8B8A8_UNORM);
    if (!g.base.named)
        g.base.placeholder(k_name_base, gvk::FORMAT_R16_UNORM);
    if (!g.l0.tex.named)
        g.l0.tex.placeholder(k_name_l0, gvk::FORMAT_R32_UINT);
    if (!g.l1.tex.named)
        g.l1.tex.placeholder(k_name_l1, gvk::FORMAT_R32_UINT);
    if (!g.trod.named)
        g.trod.placeholder(k_name_trod, gvk::FORMAT_R8_UNORM);
    if (!g.roof.named)
        g.roof.placeholder(k_name_roof, gvk::FORMAT_R32_UINT);
    if (!g.road.named)
        g.road.placeholder(k_name_road, gvk::FORMAT_R8_UNORM);
    if (!g.terrain.named)
        g.terrain.placeholder(k_name_terrain, gvk::FORMAT_R16_UNORM);
    if (!g.shelter.named)
        g.shelter.placeholder(k_name_shelter, gvk::FORMAT_R8_UNORM);
    if (!g.top.named)
        g.top.placeholder(k_name_top, gvk::FORMAT_R16_UNORM);
    if (!g.walk.named)
        g.walk.placeholder(k_name_walk, gvk::FORMAT_R16_UNORM);
    if (!g.overhang.named)
        g.overhang.placeholder(k_name_overhang, gvk::FORMAT_R8_UNORM);
    if (!g.clear.named)
        g.clear.placeholder(k_name_clear, gvk::FORMAT_R8_UNORM);
    if (!g.stain_cells.named)
        g.stain_cells.placeholder(k_name_stain_cells, gvk::FORMAT_R32_UINT);
    if (!g.stains.named)
        g.stains.placeholder(k_name_stains, gvk::FORMAT_R32G32B32A32_FLOAT);
}

// The windows hold no trail: the next frame clears them.
void trails_forget()
{
    g.l0.valid = g.l1.valid = false;
    g.fine_fresh = true;
    g.refill_acc = 0.f;
    g.dirty.clear();
    g.dirty_prev.clear();
}

void trails_release()
{
    g.fine.placeholder(k_name_fine, gvk::FORMAT_R32_UINT);
    g.trod.placeholder(k_name_trod, gvk::FORMAT_R8_UNORM);
    g.roof.placeholder(k_name_roof, gvk::FORMAT_R32_UINT);
    g.l0.tex.placeholder(k_name_l0, gvk::FORMAT_R32_UINT);
    g.l1.tex.placeholder(k_name_l1, gvk::FORMAT_R32_UINT);
    g.l0.n = g.l1.n = 0;
    g.trails_live = false;
    trails_forget();
}

void level_release()
{
    g.weights.placeholder(k_name_weights, gvk::FORMAT_R8G8B8A8_UNORM);
    g.factors.placeholder(k_name_factors, gvk::FORMAT_R8G8B8A8_UNORM);
    g.base.placeholder(k_name_base, gvk::FORMAT_R16_UNORM);
    g.level.placeholder(k_name_level, gvk::FORMAT_R32_UINT);
    g.road.placeholder(k_name_road, gvk::FORMAT_R8_UNORM);
    g.terrain.placeholder(k_name_terrain, gvk::FORMAT_R16_UNORM);
    g.shelter.placeholder(k_name_shelter, gvk::FORMAT_R8_UNORM);
    g.top.placeholder(k_name_top, gvk::FORMAT_R16_UNORM);
    g.walk.placeholder(k_name_walk, gvk::FORMAT_R16_UNORM);
    g.overhang.placeholder(k_name_overhang, gvk::FORMAT_R8_UNORM);
    g.clear.placeholder(k_name_clear, gvk::FORMAT_R8_UNORM);
    g.stain_cells.placeholder(k_name_stain_cells, gvk::FORMAT_R32_UINT);
    g.stains.placeholder(k_name_stains, gvk::FORMAT_R32G32B32A32_FLOAT);
    g.stain_xf.set(0.f, 0.f, 0.f, 0.f);
    g.crowns.clear();
    g.crowns_of = 0;
    g.uploaded = false;
    g.level_fresh = true;
    g.season_moved_prev = true;
    g.refilled_prev = false;
    g.l1_changed_prev = false;
    g.level_rect_prev = {};
}

void sync_field()
{
    const u32 stamp = da_snow_field_stamp();
    if (stamp == g.field_stamp)
        return;
    g.field_stamp = stamp;
    level_release();
    trails_release();
    const SSnowField* f = da_snow_field();
    const size_t cells = f ? size_t(f->dim_x) * f->dim_z : 0;
    const auto whole = [cells](const auto&... fields) { return ((fields.size() == cells) && ...); };
    g.field = cells && f->texel > 0.f && whole(f->weights, f->factors, f->top, f->ground, f->solid, f->walk) &&
        whole(f->cover, f->shelter, f->clear);
    if (!g.field)
        return;
    g.dim_x = f->dim_x;
    g.dim_z = f->dim_z;
    g.texel = f->texel;
    g.origin = f->origin;
}

// Felzenszwalb and Huttenlocher's squared distance transform of n samples of f (stride apart) in place:
// each sample becomes the least (q - p)^2 + f(p). v and z are scratch of n and n + 1 entries.
void distance_1d(float* f, size_t stride, int n, xr_vector<float>& d, xr_vector<int>& v, xr_vector<float>& z)
{
    const auto at = [&](int i) { return f[size_t(i) * stride]; };
    // where the parabolas of samples q and p meet
    const auto meet = [&](int q, int p) { return ((at(q) + float(q) * q) - (at(p) + float(p) * p)) / float(2 * (q - p)); };
    int k = 0;
    v[0] = 0;
    z[0] = -flt_max;
    z[1] = flt_max;
    for (int q = 1; q < n; ++q)
    {
        float s = meet(q, v[k]);
        while (s <= z[k])
            s = meet(q, v[--k]);
        ++k;
        v[k] = q;
        z[k] = s;
        z[k + 1] = flt_max;
    }
    k = 0;
    for (int q = 0; q < n; ++q)
    {
        while (z[k + 1] < float(q))
            ++k;
        const float dq = float(q - v[k]);
        d[q] = dq * dq + at(v[k]);
    }
    for (int q = 0; q < n; ++q)
        f[size_t(q) * stride] = d[q];
}

// The road texture: metres from a road texel's centre to the road's edge (half a texel short of the
// nearest texel outside the road), unorm over k_road_edge_max; 0 off the roads. The snow layer lays the
// wheel tracks along its iso-lines.
void road_edges(const SSnowField& f, xr_vector<u8>& out)
{
    const int w = int(f.dim_x), h = int(f.dim_z);
    const size_t cells = size_t(w) * h;
    // squared distances in texels; far enough for every texel the texture can hold
    const float far2 = _sqr(k_road_edge_max / f.texel + 2.f);
    xr_vector<float> sq(cells);
    for (size_t i = 0; i < cells; ++i)
        sq[i] = ((f.weights[i] >> 16) & 0xFFu) >= 128u ? far2 : 0.f;
    const int n = std::max(w, h);
    xr_vector<float> d(n);
    xr_vector<int> v(n);
    xr_vector<float> z(size_t(n) + 1);
    for (int x = 0; x < w; ++x)
        distance_1d(&sq[x], size_t(w), h, d, v, z);
    for (int y = 0; y < h; ++y)
        distance_1d(&sq[size_t(y) * w], 1, w, d, v, z);
    out.resize(cells);
    for (size_t i = 0; i < cells; ++i)
    {
        const float metres = std::max(_sqrt(std::min(sq[i], far2)) - 0.5f, 0.f) * f.texel;
        out[i] = u8(clampr(metres / k_road_edge_max, 0.f, 1.f) * 255.f + 0.5f);
    }
}

// Yellow snow: where a man or a dog relieved himself - rarely, at the foot of a tree or a stump in the open, more
// rarely at a static object's or a wall's foot, never amid the houses (by the overhangs' density round it). A stain
// stands a little off what it was made against, some 20 to 60 cm across its core (the photo pack: a darker amber core
// melted into the snow, a pale lemon halo, a scatter of drops; at a tree's foot, a bench's leg, a path's edge).
struct StainBuild
{
    xr_vector<Fvector4> list, sorted;
    xr_vector<u32> grid;
    u32 gw = 0, gh = 0, trees = 0;
    Fvector4 xf{};
};

// Off the main thread, the field held: `trees` is the tree list copied when the build started.
void stains_build(const SSnowField& f, const xr_vector<Fvector>& trees, StainBuild& out)
{
    const u32 w = f.dim_x, h = f.dim_z;
    const Stains& told = *g_stains;
    // the overhangs' summed-area table: how built-up the square round a point is
    xr_vector<u32> sat((size_t(w) + 1) * (h + 1), 0);
    for (u32 z = 0; z < h; ++z)
        for (u32 x = 0; x < w; ++x)
            sat[size_t(z + 1) * (w + 1) + x + 1] = (f.cover[size_t(z) * w + x] == 2 ? 1u : 0u) +
                sat[size_t(z) * (w + 1) + x + 1] + sat[size_t(z + 1) * (w + 1) + x] - sat[size_t(z) * (w + 1) + x];
    const auto built = [&](float wx, float wz) {
        const int cx = int((wx - f.origin.x) / f.texel), cz = int((wz - f.origin.y) / f.texel);
        const int roofs_round = told.houses_round;
        const int x0 = clampr(cx - roofs_round, 0, int(w)), x1 = clampr(cx + roofs_round + 1, 0, int(w));
        const int z0 = clampr(cz - roofs_round, 0, int(h)), z1 = clampr(cz + roofs_round + 1, 0, int(h));
        return sat[size_t(z1) * (w + 1) + x1] - sat[size_t(z0) * (w + 1) + x1] - sat[size_t(z1) * (w + 1) + x0] +
            sat[size_t(z0) * (w + 1) + x0];
    };
    const auto hash = [](float a, float b, u32 salt) {
        u32 v = u32(int(std::floor(a * 4.f))) * 73856093u ^ u32(int(std::floor(b * 4.f))) * 19349663u ^ salt * 83492791u;
        v ^= v >> 13;
        v *= 0x5bd1e995u;
        v ^= v >> 15;
        return float(v & 0xFFFFFFu) / 16777216.f;
    };
    xr_vector<Fvector4> list;
    // apart from each other (a tree's several visuals share a root; a group of blocks gave a cluster of stains)
    xr_flat_hash_set<u64> taken;
    const auto add = [&](float x, float z, u32 salt) {
        const int kx = int(std::floor(x / told.apart)), kz = int(std::floor(z / told.apart));
        for (int dz = -1; dz <= 1; ++dz)
            for (int dx = -1; dx <= 1; ++dx)
                if (taken.count((u64(u32(kx + dx)) << 32) | u32(kz + dz)))
                    return;
        taken.insert((u64(u32(kx)) << 32) | u32(kz));
        const float r = told.radius.x + told.radius.y * hash(x, z, salt + 7u);
        list.push_back({x, z, r, hash(x, z, salt + 11u)});
    };
    // trees and stumps, in the open
    for (const Fvector& p : trees)
        {
            if (hash(p.x, p.z, 1u) > told.tree_share || built(p.x, p.z) > told.tree_roofs_most)
                continue;
            const float a = hash(p.x, p.z, 2u) * PI_MUL_2, d = told.tree_away.x + told.tree_away.y * hash(p.x, p.z, 3u);
            add(p.x + std::sin(a) * d, p.z + std::cos(a) * d, 4u);
        }
    // the foot of a static object or a wall: an edge texel of a cover in some of the steps along it, away from the
    // built-up middle
    static const int nb[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (u32 z = 1; z + 1 < h; ++z)
        for (u32 x = 1; x + 1 < w; ++x)
        {
            const u8 c = f.cover[size_t(z) * w + x];
            if (!c)
                continue;
            for (const auto& d : nb)
            {
                if (f.cover[size_t(int(z) + d[1]) * w + size_t(int(x) + d[0])])
                    continue;
                const float cx = f.origin.x + (float(x) + 0.5f) * f.texel, cz = f.origin.y + (float(z) + 0.5f) * f.texel;
                const u32 side = u32(d[0] + 2) * 3u + u32(d[1] + 2);
                const float step = told.wall_step;
                if (hash(std::floor(cx / step), std::floor(cz / step), 5u + side) > (c == 1 ? told.thing_share : told.building_share))
                    continue;
                if (built(cx, cz) > (c == 1 ? told.thing_roofs_most : told.building_roofs_most))
                    continue;
                const float off = 0.5f * f.texel + told.wall_away.x + told.wall_away.y * hash(cx, cz, 6u);
                const float along = (hash(cx, cz, 8u) - 0.5f) * f.texel;
                add(cx + float(d[0]) * off + float(d[1]) * along, cz + float(d[1]) * off + float(d[0]) * along, 9u);
            }
        }
    // by 8 m cells
    const u32 gw = u32(std::ceil(float(w) * f.texel / k_stain_cell)) + 1;
    const u32 gh = u32(std::ceil(float(h) * f.texel / k_stain_cell)) + 1;
    xr_vector<xr_vector<u32>> bins(size_t(gw) * gh);
    for (u32 i = 0; i < u32(list.size()); ++i)
    {
        const int bx = int((list[i].x - f.origin.x) / k_stain_cell), bz = int((list[i].y - f.origin.y) / k_stain_cell);
        if (bx >= 0 && bz >= 0 && bx < int(gw) && bz < int(gh))
            bins[size_t(bz) * gw + bx].push_back(i);
    }
    xr_vector<u32> grid(size_t(gw) * gh, 0);
    xr_vector<Fvector4> sorted;
    for (size_t b = 0; b < bins.size(); ++b)
    {
        const u32 n = std::min<u32>(u32(bins[b].size()), 8u);
        if (sorted.size() + n > 16384u)
            break;
        grid[b] = (u32(sorted.size()) << 12) | n;
        for (u32 k = 0; k < n; ++k)
            sorted.push_back(list[bins[b][k]]);
    }
    if (sorted.empty())
        sorted.push_back({0.f, 0.f, 0.f, 0.f});
    out.list = std::move(list);
    out.sorted = std::move(sorted);
    out.grid = std::move(grid);
    out.gw = gw;
    out.gh = gh;
    out.trees = u32(trees.size());
    out.xf.set(f.origin.x, f.origin.y, k_stain_cell, float(gw));
}

// The level fields, made off the main thread when the snow comes (build_start) and taken in by the next publish
// (build_poll): the snow's 56 MB on Cordon and its shells stay out of video memory through the seasons without it.
constexpr u32 k_maps = 10;
struct LevelBuild
{
    u32 stamp = 0;
    u32 w = 0, h = 0;
    float ymin = 0.f, yrange = 1.f;
    xr_vector<u32> weights, factors;
    xr_vector<u16> base, terrain, top, walk;
    xr_vector<u8> road, shelter, overhang, clear;
    gvk::Texture2D* maps[k_maps]{}; // in the order of k_map_names
    xr_vector<Fvector> trees;
    StainBuild stains;
    gvk::Texture2D* stain_maps[2]{};
    DaGroundShells* shells = nullptr;
    float ms = 0.f;
    bool ok = false;
    bool abandoned = false;
};
constexpr pcstr k_map_names[k_maps] = {k_name_weights, k_name_factors, k_name_base, k_name_road, k_name_terrain, k_name_shelter,
    k_name_top, k_name_walk, k_name_overhang, k_name_clear};
constexpr gvk::Format k_map_formats[k_maps] = {gvk::FORMAT_R8G8B8A8_UNORM, gvk::FORMAT_R8G8B8A8_UNORM, gvk::FORMAT_R16_UNORM,
    gvk::FORMAT_R8_UNORM, gvk::FORMAT_R16_UNORM, gvk::FORMAT_R8_UNORM, gvk::FORMAT_R16_UNORM, gvk::FORMAT_R16_UNORM,
    gvk::FORMAT_R8_UNORM, gvk::FORMAT_R8_UNORM};
std::unique_ptr<LevelBuild> g_build;
TaskHandle g_build_job;

// The CPU half, the field held (da_snow_field_read_begin): the weights, the factors, the shelter and the entrances'
// clearance as baked; the snow base - the ground under a cover, elsewhere what faces the sky (the ground itself, or a
// low thing on it) -, the ground and the topmost surface themselves and the highest one the AI walks on; the kinds of the
// covers and the road's edges.
void build_fields(const SSnowField* f, LevelBuild& b)
{
    const u32 w = b.w, h = b.h;
    const size_t cells = size_t(w) * h;

    xr_vector<float> top(cells), ground(cells);
    float lo = flt_max, hi = -flt_max;
    const auto valid = [](float y) { return y > -1e4f && y < 1e5f; };
    for (size_t i = 0; i < cells; ++i)
    {
        const bool grounded = valid(f->ground[i]);
        top[i] = valid(f->top[i]) ? f->top[i] : (grounded ? f->ground[i] : flt_max);
        ground[i] = grounded ? f->ground[i] : top[i];
        for (const float v : {top[i], ground[i]})
            if (v != flt_max)
            {
                lo = std::min(lo, v);
                hi = std::max(hi, v);
            }
    }
    if (lo > hi)
    {
        lo = 0.f;
        hi = 1.f;
    }
    for (size_t i = 0; i < cells; ++i)
    {
        if (top[i] == flt_max)
            top[i] = lo;
        if (ground[i] == flt_max)
            ground[i] = top[i];
    }

    b.ymin = lo - 1.f;
    b.yrange = std::max(hi - lo + 2.f, 1.f);
    const float ymin = b.ymin, yrange = b.yrange;
    const auto encode = [ymin, yrange](float y) { return u16(std::max(clampr((y - ymin) / yrange, 0.f, 1.f) * 65535.f + 0.5f, 1.f)); };
    xr_vector<u16>& base = b.base;
    xr_vector<u16>& terrain = b.terrain;
    xr_vector<u16>& top16 = b.top;
    xr_vector<u16>& walk = b.walk;
    base.resize(cells);
    terrain.resize(cells);
    top16.resize(cells);
    walk.assign(cells, 0);
    // The covers' kinds (SSnowField::cover) for the window's resolve and the layer - 255 an overhang (it shelters the
    // ground under it), 128 a solid object -, dilated by a texel: an eave's texels at the 1 m cell's edge are the
    // roof's, and 0 says that nothing stands over the ground within a metre.
    xr_vector<u8>& overhang = b.overhang;
    overhang.assign(cells, 0);
    for (u32 z = 0; z < h; ++z)
        for (u32 x = 0; x < w; ++x)
        {
            u8 v = 0;
            for (int dz = -1; dz <= 1 && v < 255; ++dz)
                for (int dx = -1; dx <= 1 && v < 255; ++dx)
                {
                    const int sx = int(x) + dx, sz = int(z) + dz;
                    if (sx < 0 || sz < 0 || sx >= int(w) || sz >= int(h))
                        continue;
                    const u8 kind = f->cover[size_t(sz) * w + sx];
                    v = std::max<u8>(v, kind == 2 ? 255 : (kind == 1 ? 128 : 0));
                }
            overhang[size_t(z) * w + x] = v;
        }
    // 0 is reserved: no collision under the texel (the backdrop beyond the playable area, where top is
    // the hole-filled ground). The layer still paints snow there; the grid does not stand on it.
    for (size_t i = 0; i < cells; ++i)
    {
        base[i] = f->solid[i] ? encode(f->cover[i] ? ground[i] : top[i]) : u16(0);
        terrain[i] = encode(ground[i]);
        top16[i] = encode(top[i]);
        // the highest surface the AI walks on (0: none), for the window's cover test (da_ground_resolve.cs)
        if (f->walk[i] > -1e4f)
            walk[i] = encode(f->walk[i]);
    }

    road_edges(*f, b.road);
    b.weights = f->weights;
    b.factors = f->factors;
    b.shelter = f->shelter;
    b.clear = f->clear;
}

gvk::Texture2D* make_map(u32 w, u32 h, gvk::Format fmt, const void* data, u32 pitch)
{
    gvk::Texture2DDesc desc{};
    desc.Width = w;
    desc.Height = h;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = fmt;
    desc.SampleDesc.Count = 1;
    desc.Usage = gvk::USAGE_IMMUTABLE;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
    const gvk::SubresourceData init{data, pitch, 0};
    gvk::Texture2D* surface = nullptr;
    return gvk::Succeeded(HW.pDevice->CreateTexture2D(&desc, &init, &surface)) ? surface : nullptr;
}

void build_run(LevelBuild* b)
{
    CTimer timer;
    timer.Start();
    if (da_snow_field_read_begin(b->stamp))
    {
        const SSnowField* f = da_snow_field();
        if (f && size_t(f->dim_x) * f->dim_z == size_t(b->w) * b->h)
        {
            build_fields(f, *b);
            stains_build(*f, b->trees, b->stains);
            b->shells = da_ground_shells_build(*f);
            b->ok = true;
        }
        da_snow_field_read_end();
    }
    if (b->ok)
    {
        const void* data[k_maps] = {b->weights.data(), b->factors.data(), b->base.data(), b->road.data(), b->terrain.data(),
            b->shelter.data(), b->top.data(), b->walk.data(), b->overhang.data(), b->clear.data()};
        const u32 texel[k_maps] = {4, 4, 2, 1, 2, 1, 2, 2, 1, 1};
        for (u32 i = 0; i < k_maps && b->ok; ++i)
            b->ok = (b->maps[i] = make_map(b->w, b->h, k_map_formats[i], data[i], b->w * texel[i])) != nullptr;
        const StainBuild& s = b->stains;
        if (b->ok && !s.grid.empty())
        {
            b->stain_maps[0] = make_map(s.gw, s.gh, gvk::FORMAT_R32_UINT, s.grid.data(), s.gw * 4);
            b->stain_maps[1] =
                make_map(u32(s.sorted.size()), 1, gvk::FORMAT_R32G32B32A32_FLOAT, s.sorted.data(), u32(s.sorted.size()) * 16);
        }
        da_ground_shells_upload(b->shells);
    }
    xr_release(b->trees, b->weights, b->factors, b->base, b->terrain, b->top, b->walk, b->road, b->shelter, b->overhang,
        b->clear);
    b->ms = timer.GetElapsed_sec() * 1000.f;
}

void build_discard(LevelBuild& b)
{
    for (gvk::Texture2D*& m : b.maps)
        release(m);
    for (gvk::Texture2D*& m : b.stain_maps)
        release(m);
    da_ground_shells_discard(b.shells);
    b.shells = nullptr;
}

// A build for the field of now, unless one runs.
void build_start()
{
    if (g_build)
        return;
    g_build = std::make_unique<LevelBuild>();
    g_build->stamp = g.field_stamp;
    g_build->w = g.dim_x;
    g_build->h = g.dim_z;
    if (g_pGamePersistent)
        g_build->trees = env::services().level_trees;
    g_build_job = TaskScheduler->AddJob(JobPriority::Normal, "snow: level fields", [b = g_build.get()] { build_run(b); });
}

// A build that ended: taken in when it is the current field's and nobody let it go.
void build_poll()
{
    if (!g_build || !TaskScheduler->IsFinished(g_build_job))
        return;
    std::unique_ptr<LevelBuild> b = std::move(g_build);
    const SSnowField* f = da_snow_field();
    if (b->abandoned || !b->ok || !f || b->stamp != g.field_stamp)
    {
        if (!b->abandoned && !b->ok && b->stamp == g.field_stamp)
        {
            Msg("! [snow] the %ux%u level fields could not be uploaded", b->w, b->h);
            g.field = false;
        }
        build_discard(*b);
        return;
    }
    Texture* const maps[k_maps] = {&g.weights, &g.factors, &g.base, &g.road, &g.terrain, &g.shelter, &g.top, &g.walk,
        &g.overhang, &g.clear};
    for (u32 i = 0; i < k_maps; ++i)
    {
        maps[i]->adopt(k_map_names[i], b->maps[i], b->w, b->h, k_map_formats[i]);
        b->maps[i] = nullptr;
    }
    if (!g.level.create(k_name_level, b->w, b->h, gvk::FORMAT_R32_UINT, true))
    {
        Msg("! [snow] the %ux%u level depth could not be created", b->w, b->h);
        build_discard(*b);
        level_release();
        g.field = false;
        return;
    }
    g.ymin = b->ymin;
    g.yrange = b->yrange;
    g.uploaded = true;
    g.level_fresh = true;
    ++g.terrain_version;
    const StainBuild& s = b->stains;
    if (b->stain_maps[0] && b->stain_maps[1])
    {
        g.stain_list = s.list;
        g.stain_cells.adopt(k_name_stain_cells, b->stain_maps[0], s.gw, s.gh, gvk::FORMAT_R32_UINT);
        g.stains.adopt(k_name_stains, b->stain_maps[1], u32(s.sorted.size()), 1, gvk::FORMAT_R32G32B32A32_FLOAT);
        b->stain_maps[0] = b->stain_maps[1] = nullptr;
        g.stain_xf = s.xf;
        Msg("* [snow] yellow snow: %u stain(s) (%u tree positions)", u32(s.list.size()), s.trees);
    }
    da_ground_shells_adopt(b->shells);
    b->shells = nullptr;
    // A stain map made without its pair.
    build_discard(*b);
    Msg("* [snow] level fields %ux%u at %.2f m, base %.1f..%.1f m, %.1f MB, %.0f ms off the main thread", b->w, b->h,
        g.texel, g.ymin, g.ymin + g.yrange, size_t(b->w) * b->h * 24.f / (1024.f * 1024.f), b->ms);
}

// The field changed or the renderer goes: a running build is let go of (or waited for, `wait`).
void build_abandon(bool wait)
{
    if (!g_build)
        return;
    g_build->abandoned = true;
    if (wait)
    {
        TaskScheduler->Wait(g_build_job);
        build_discard(*g_build);
        g_build.reset();
        return;
    }
    build_poll();
}

bool trails_create()
{
    const u32 l0 = g_maps->near_map[g.preset], l1 = g_maps->far_map[g.preset];
    const bool ok = g.l0.tex.create(k_name_l0, l0, l0, gvk::FORMAT_R32_UINT, true) &&
        g.l1.tex.create(k_name_l1, l1, l1, gvk::FORMAT_R32_UINT, true) &&
        g.fine.create(k_name_fine, l0, l0, gvk::FORMAT_R32_UINT, true) &&
        g.trod.create(k_name_trod, l0, l0, gvk::FORMAT_R8_UNORM, true) &&
        g.roof.create(k_name_roof, l0, l0, gvk::FORMAT_R32_UINT, true);
    if (!ok)
    {
        Msg("! [snow] the trail maps (%u / %u) could not be created", l0, l1);
        trails_release();
        return false;
    }
    g.l0.n = l0;
    g.l0.texel = g_prints->texel;
    g.l1.n = l1;
    g.l1.texel = g_prints->coarse_texel();
    g.l0.valid = g.l1.valid = false;
    g.fine_fresh = true;
    g.trails_live = true;
    return true;
}

void grid_create()
{
    if (g.grid_geom)
        return;
    constexpr u32 side = k_cells + 1;
    xr_vector<Fvector2> verts(side * side);
    for (u32 j = 0; j < side; ++j)
        for (u32 i = 0; i < side; ++i)
            verts[j * side + i].set(float(i), float(j));
    xr_vector<u16> indices;
    indices.reserve(k_cells * k_cells * 6 + (k_cells / 2) * (k_cells / 2) * 6);
    // the full cells, then cells of every other vertex (the far shadow cascade's: its texels are coarser)
    for (u32 step = 1; step <= 2; ++step)
        for (u32 j = 0; j < k_cells; j += step)
            for (u32 i = 0; i < k_cells; i += step)
            {
                const u16 v00 = u16(j * side + i), v10 = u16(v00 + step), v01 = u16(v00 + step * side), v11 = u16(v01 + step);
                // the diagonal alternates, so no slope gets a uniform grain
                if (((i + j) / step) & 1)
                    indices.insert(indices.end(), {v00, v01, v10, v10, v01, v11});
                else
                    indices.insert(indices.end(), {v00, v01, v11, v00, v11, v10});
            }
    gvk::BufferDesc desc{};
    desc.Usage = gvk::USAGE_IMMUTABLE;
    desc.ByteWidth = u32(verts.size() * sizeof(Fvector2));
    desc.BindFlags = gvk::BIND_VERTEX_BUFFER;
    const gvk::SubresourceData vdata{verts.data(), 0, 0};
    gvk::BufferDesc idesc = desc;
    idesc.ByteWidth = u32(indices.size() * sizeof(u16));
    idesc.BindFlags = gvk::BIND_INDEX_BUFFER;
    const gvk::SubresourceData idata{indices.data(), 0, 0};
    if (gvk::Failed(HW.pDevice->CreateBuffer(&desc, &vdata, &g.grid_vb)) ||
        gvk::Failed(HW.pDevice->CreateBuffer(&idesc, &idata, &g.grid_ib)))
    {
        release(g.grid_vb);
        release(g.grid_ib);
        return;
    }
    static const VertexElement decl[] = {
        {0, 0, gvk::DECLTYPE_FLOAT2, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 0},
        gvk::DECL_END()};
    g.grid_geom.create(decl, g.grid_vb, g.grid_ib);
}

void quad(CBackend& cmd)
{
    if (!g.quad_geom)
        g.quad_geom.create(FVF::F_TL, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
    // da_fullscreen.vs: xy clip position, zw texture coordinate
    u32 offset = 0;
    FVF::TL* pv = static_cast<FVF::TL*>(RImplementation.Vertex.Lock(4, g.quad_geom->vb_stride, offset));
    pv->set(-1.f, 1.f, 0.f, 1.f, 0u, 0.f, 0.f);
    pv++;
    pv->set(-1.f, -1.f, 0.f, 0.f, 0u, 0.f, 0.f);
    pv++;
    pv->set(1.f, 1.f, 1.f, 1.f, 0u, 0.f, 0.f);
    pv++;
    pv->set(1.f, -1.f, 1.f, 0.f, 0u, 0.f, 0.f);
    pv++;
    RImplementation.Vertex.Unlock(4, g.quad_geom->vb_stride);
    cmd.set_Geometry(g.quad_geom);
    cmd.Render(gvk::PT_TRIANGLELIST, offset, 0, 4, 0, 2);
}

// How much of their summer shade the level's crowns keep today: the leaves which are out and still hang, over the
// trees by the area of their crowns. Bare wood keeps a share of it.
float crown_shade()
{
    const da_veg::Population& plants = da_veg::plants();
    if (g.crowns_of != plants.instances.size())
    {
        g.crowns_of = plants.instances.size();
        g.crowns.assign(da_veg::kSpecies, 0.f);
        for (const da_veg::Instance& tree : plants.instances)
            if (!tree.bush && !tree.dead)
                g.crowns[tree.species] += _sqr(tree.bound.R);
    }
    float area = 0.f, leaves = 0.f;
    for (u32 s = 0; s < g.crowns.size(); ++s)
    {
        const Fvector4& day = da_veg::tables()[da_veg::kTabSeas + s * da_veg::kSeasF4]; // x the leaf out, w the fallen share
        area += g.crowns[s];
        leaves += g.crowns[s] * day.x * (1.f - day.w);
    }
    return std::max(area > 0.f ? leaves / area : 0.f, g_light->bare_crown);
}

// The frame's constants every snow pass reads (r3\da_snow_sample.h, da_snow_common.h).
void set_common(CBackend& cmd)
{
    const SSnowFrame& fr = *g.frame;
    cmd.set_c("da_snow_fine_xf", g.fine_xf);
    cmd.set_c("da_snow_level_xf", g.level_xf);
    cmd.set_c("da_snow_misc", g.misc);
    cmd.set_c("da_snow_S", fr.S);
    cmd.set_c("da_snow_Mc", fr.Mc);
    cmd.set_c("da_snow_S_prev", fr.S_prev);
    cmd.set_c("da_snow_Mc_prev", fr.Mc_prev);
    cmd.set_c("da_sn_lvl", g.ymin, g.yrange, g.shade, 0.f);
    Fvector4 win, win2;
    da_ground_window(win, win2);
    win2.z = float(ps_r__dbg_snow);
    cmd.set_c("da_sn_win", win);
    cmd.set_c("da_sn_win2", win2);
}

void set_map(CBackend& cmd, ConstantName name, const Map& m) { cmd.set_c(name, m.xf()); }

void clear_map(CBackend& cmd, const Map& m, const Rect& r, bool untouched)
{
    dispatch(cmd, g.cs_clear, u32(r.width() + 7) / 8, u32(r.height() + 7) / 8, 1, {}, {m.tex.uav}, [&] {
        cmd.set_c("da_sn_rect", float(r.x0), float(r.z0), float(r.width()), float(r.height()));
        cmd.set_c("da_sn_clear", float(m.n), untouched ? 1.f : 0.f, 0.f, 0.f);
    });
}

SeasonKey season_key(const SSnowFrame& fr)
{
    const float depth_step = g.cap / 65535.f / 2.7f;
    const auto q = [](float v, float step) { return s32(std::floor(v / step + 0.5f)); };
    SeasonKey k;
    const Fvector4* vectors[2] = {&fr.S, &fr.Mc};
    for (u32 i = 0; i < 2; ++i)
    {
        k.v[i * 4 + 0] = q(vectors[i]->x, depth_step);
        k.v[i * 4 + 1] = q(vectors[i]->y, depth_step);
        k.v[i * 4 + 2] = q(vectors[i]->z, depth_step);
        k.v[i * 4 + 3] = q(vectors[i]->w, depth_step);
    }
    k.v[8] = q(g.share_open, 1.f / 256.f);
    k.v[9] = q(g.share_road, 1.f / 256.f);
    k.cap = g.cap;
    return k;
}

void update_trails(CBackend& cmd, Rect fresh[2], u32& fresh_count, bool& l1_changed, bool& refilled)
{
    const SSnowFrame& fr = *g.frame;
    const Prints& prints = *g_prints;
    const float fine_texel = prints.texel, coarse_texel = prints.coarse_texel();
    const float dt = clampr(Device.fTimeDelta, 0.f, 0.1f);

    // 2. windows
    Rect r1[2];
    const u32 n1 = move_window(g.l1, r1);
    for (u32 i = 0; i < n1; ++i)
        clear_map(cmd, g.l1, r1[i], true);
    fresh_count = move_window(g.l0, fresh);
    for (u32 i = 0; i < fresh_count; ++i)
    {
        const Rect& r = fresh[i];
        dispatch(cmd, g.cs_clear, u32(r.width() + 7) / 8, u32(r.height() + 7) / 8, 1, {}, {g.roof.uav}, [&] {
            cmd.set_c("da_sn_rect", float(r.x0), float(r.z0), float(r.width()), float(r.height()));
            cmd.set_c("da_sn_clear", float(g.l0.n), 0.f, 0.f, 0.f);
        });
        dispatch(cmd, g.cs_scroll, u32(r.width() + 7) / 8, u32(r.height() + 7) / 8, 1, {}, {g.l0.tex.uav}, [&] {
            set_common(cmd);
            cmd.set_c("da_sn_rect", float(r.x0), float(r.z0), float(r.width()), float(r.height()));
            set_map(cmd, "da_sn_map", g.l0);
            set_map(cmd, "da_sn_map1", g.l1);
        });
    }
    l1_changed = n1 > 0;

    // 3. stamps: the ones reaching into L0 first, then the ones only L1 holds
    const xr_vector<SSnowStamp>& src = da_snow_stamps();
    g.stamps.clear();
    g.dirty.clear();
    const Rect w0 = g.l0.window(), w1 = g.l1.window();
    // a stamp is the capsule from xz0 to xz
    const auto overlaps = [](const Rect& w, float texel, const SSnowStamp& s) {
        return std::max(s.xz.x, s.xz0.x) + s.radius >= w.x0 * texel && std::min(s.xz.x, s.xz0.x) - s.radius < w.x1 * texel &&
            std::max(s.xz.y, s.xz0.y) + s.radius >= w.z0 * texel && std::min(s.xz.y, s.xz0.y) - s.radius < w.z1 * texel;
    };
    const auto push = [](const SSnowStamp& s) {
        g.stamps.push_back({s.xz.x, s.xz.y, s.foot_y, s.radius});
        g.stamps.push_back({s.sharp, float(s.kind), s.sink, s.pack});
        g.stamps.push_back({s.xz0.x, s.xz0.y, s.foot_y0, s.fall});
    };
    u32 near_count = 0;
    for (const SSnowStamp& s : src)
    {
        if (near_count >= prints.most_prints)
            break;
        // a negative sink: a swinging foot, the grass push only
        if (s.radius <= 0.f || s.sink < 0.f || !overlaps(w0, fine_texel, s))
            continue;
        push(s);
        ++near_count;
        const float reach = s.radius + prints.rim_reach;
        add_tiles(g.l0, {std::min(s.xz.x, s.xz0.x) - reach, std::min(s.xz.y, s.xz0.y) - reach},
            {std::max(s.xz.x, s.xz0.x) + reach, std::max(s.xz.y, s.xz0.y) + reach}, g.dirty);
    }
    u32 far_count = 0;
    for (const SSnowStamp& s : src)
    {
        if (near_count + far_count >= prints.most_prints)
            break;
        if (s.radius <= 0.f || s.sink < 0.f || overlaps(w0, fine_texel, s) || !overlaps(w1, coarse_texel, s))
            continue;
        push(s);
        ++far_count;
    }
    unique(g.dirty);
    g.stat_stamps_near = near_count;
    g.stat_stamps_far = far_count;
    const u32 total = near_count + far_count;
    if (total && g.stamp_buf.reserve(total * 3, sizeof(Fvector4), false))
    {
        g.stamp_buf.upload(cmd, g.stamps.data(), total * 3);
        const auto stamp = [&](const Map& m, u32 first, u32 count, float min_radius) {
            const bool in_l0 = &m == &g.l0;
            dispatch(cmd, g.cs_stamp, std::min(count, 1024u), (count + 1023) / 1024, 1, {{8, g.stamp_buf.srv}}, {m.tex.uav, g.roof.uav}, [&] {
                set_common(cmd);
                set_map(cmd, "da_sn_map", m);
                cmd.set_c("da_sn_map2", m.texel, prints.sink_speed * dt, g.rho_open, min_radius);
                cmd.set_c("da_sn_stamp", float(first), float(count), in_l0 ? 1.f : 0.f, 0.f);
            });
        };
        if (near_count)
            stamp(g.l0, 0, near_count, 0.f);
        if (far_count)
        {
            stamp(g.l1, near_count, far_count, g_maps->far_least_radius * coarse_texel);
            l1_changed = true;
        }
    }

    // refill from the snow that fell, in whole unorm steps
    refilled = false;
    const float unit = g.cap / 65535.f;
    g.refill_acc += std::max(fr.fall.y, 0.f) * dt;
    if (g.refill_acc >= prints.refill_steps * unit)
    {
        const float units = std::min(std::floor(g.refill_acc / unit), 65535.f);
        g.refill_acc -= units * unit;
        for (const Map* m : {&g.l0, &g.l1})
        {
            dispatch(cmd, g.cs_refill, (m->n + 7) / 8, (m->n + 7) / 8, 1, {}, {m->tex.uav},
                [&] { cmd.set_c("da_sn_refill", units, float(m->n), 0.f, 0.f); });
        }
        dispatch(cmd, g.cs_refill, (g.l0.n + 7) / 8, (g.l0.n + 7) / 8, 1, {}, {g.roof.uav},
            [&] { cmd.set_c("da_sn_refill", units, float(g.l0.n), 1.f, 0.f); });
        refilled = true;
        l1_changed = true;
    }

    // 4. pool the stamped tiles down into L1
    if (!g.dirty.empty() && g.tile_buf.reserve(u32(g.dirty.size()), sizeof(u32), false))
    {
        g.tile_buf.upload(cmd, g.dirty.data(), u32(g.dirty.size()));
        dispatch(cmd, g.cs_pool, u32(g.dirty.size()), 1, 1, {{8, g.tile_buf.srv}}, {g.l1.tex.uav}, [&] {
            set_common(cmd);
            set_map(cmd, "da_sn_map", g.l0);
            set_map(cmd, "da_sn_map1", g.l1);
        });
        l1_changed = true;
    }
}

void composite_fine(CBackend& cmd, bool full, const Rect fresh[2], u32 fresh_count)
{
    g.tiles.clear();
    if (full || g.fine_fresh)
        add_rect_tiles(g.l0.window(), g.tiles);
    else
    {
        g.tiles.insert(g.tiles.end(), g.dirty.begin(), g.dirty.end());
        g.tiles.insert(g.tiles.end(), g.dirty_prev.begin(), g.dirty_prev.end());
        for (u32 i = 0; i < fresh_count; ++i)
            add_rect_tiles(fresh[i], g.tiles);
        unique(g.tiles);
    }
    g.stat_tiles = u32(g.tiles.size());
    if (g.tiles.empty() || !g.tile_buf.reserve(u32(g.tiles.size()), sizeof(u32), false))
        return;
    g.tile_buf.upload(cmd, g.tiles.data(), u32(g.tiles.size()));
    Rect f[2]{};
    for (u32 i = 0; i < fresh_count && i < 2; ++i)
        f[i] = fresh[i];
    dispatch(cmd, g.cs_composite, 8, 8, u32(g.tiles.size()), {{8, g.tile_buf.srv}}, {g.fine.uav, g.trod.uav}, [&] {
        set_common(cmd);
        set_map(cmd, "da_sn_map", g.l0);
        cmd.set_c("da_sn_comp", g.share_open, g.share_road, g.fine_fresh ? 1.f : 0.f, 0.f);
        cmd.set_c("da_sn_fresh0", float(f[0].x0), float(f[0].z0), float(f[0].x1), float(f[0].z1));
        cmd.set_c("da_sn_fresh1", float(f[1].x0), float(f[1].z0), float(f[1].x1), float(f[1].z1));
    });
    g.fine_fresh = false;
}

void composite_level(CBackend& cmd, bool full, bool l1_changed)
{
    Rect r{};
    const Rect all{0, 0, int(g.dim_x), int(g.dim_z)};
    // The L1 window in level texels, one texel of margin for the bilinear reads.
    const Rect w1 = g.l1.window();
    const float inv = 1.f / g.texel, coarse_texel = g_prints->coarse_texel();
    const Rect around{int(std::floor((w1.x0 * coarse_texel - g.origin.x) * inv)) - 1,
        int(std::floor((w1.z0 * coarse_texel - g.origin.y) * inv)) - 1,
        int(std::ceil((w1.x1 * coarse_texel - g.origin.x) * inv)) + 1,
        int(std::ceil((w1.z1 * coarse_texel - g.origin.y) * inv)) + 1};
    if (full || g.level_fresh)
        r = all;
    else if (l1_changed || g.l1_changed_prev)
    {
        r = around;
        if (!g.level_rect_prev.empty())
        {
            r.x0 = std::min(r.x0, g.level_rect_prev.x0);
            r.z0 = std::min(r.z0, g.level_rect_prev.z0);
            r.x1 = std::max(r.x1, g.level_rect_prev.x1);
            r.z1 = std::max(r.z1, g.level_rect_prev.z1);
        }
    }
    g.level_rect_prev = around;
    r = {std::max(r.x0, 0), std::max(r.z0, 0), std::min(r.x1, all.x1), std::min(r.z1, all.z1)};
    g.stat_level_texels = r.empty() ? 0 : u32(r.width() * r.height());
    if (r.empty())
        return;
    dispatch(cmd, g.cs_level, u32(r.width() + 7) / 8, u32(r.height() + 7) / 8, 1, {}, {g.level.uav}, [&] {
        set_common(cmd);
        set_map(cmd, "da_sn_map1", g.l1);
        cmd.set_c("da_sn_rect", float(r.x0), float(r.z0), float(r.width()), float(r.height()));
        cmd.set_c("da_sn_comp", g.share_open, g.share_road, g.level_fresh ? 1.f : 0.f, g.l1.valid ? 1.f : 0.f);
    });
    g.level_fresh = false;
}

void publish_off()
{
    g.layer_on = false;
    g.depth_on = false;
    g.misc.set(g.cap, 0.f, 0.f, 1.f);
}

// The grid's rings and visible tiles of this frame; false when there is nothing to draw.
struct GridFrame
{
    Fvector4 rings[k_max_rings]{};
    Fvector4 holes[k_max_rings]{};
    Fvector4 tiles[k_max_tiles]{};
    u32 count = 0;
};

// The grid's tiles of this frame: in the view and the reach, or (shadow) all round the camera within the near
// sun cascade's reach, on the same rings, so the cascade holds the very surface the G-buffer draws.
// The tiles of the grid: in the view (and the grid's reach), or for a shadow cascade within `shadow_reach` of the
// eye and in the cascade's box (its sides: casters lie anywhere along the light), none wholly inside `inner`.
bool grid_frame(GridFrame& out, float shadow_reach = 0.f, const Fmatrix* cascade = nullptr, float inner = 0.f)
{
    const Preset p = g_surface->of(g.preset);
    if (!p.grid_n || !p.rings)
        return false;
    const bool shadow = shadow_reach > 0.f;
    const float reach = shadow ? std::min(shadow_reach, p.reach) : p.reach;
    const Fvector& cam = Device.vCameraPosition;
    CFrustum frustum;
    Fmatrix vp = shadow ? *cascade : Device.mFullTransform;
    frustum.CreateFromMatrix(vp, shadow ? FRUSTUM_P_LRTB : FRUSTUM_P_LRTB | FRUSTUM_P_FAR);
    const float y0 = g.ymin - 1.f, y1 = g.ymin + g.yrange + g.cap + 1.f;
    const u32 per_side = p.grid_n / k_cells;
    float prev_cx = 0.f, prev_cz = 0.f, prev_half = 0.f;
    for (u32 k = 0; k < p.rings && k < k_max_rings; ++k)
    {
        const float s = p.grid_s0 * float(1u << k);
        const float snap = 2.f * s;
        const float cx = std::floor(cam.x / snap) * snap, cz = std::floor(cam.z / snap) * snap;
        const float half = float(p.grid_n / 2) * s;
        // Geomorph over the outer band; the last ring has nothing coarser to meet.
        const float band = std::max(g_surface->blend_cells * s, g_surface->blend_share * half);
        const bool last = k + 1 == p.rings;
        out.rings[k].set(cx, cz, last ? 1e9f : half - band, 1.f / band);
        out.holes[k].set(prev_cx, prev_cz, k ? prev_half : 0.f, 0.f);
        for (u32 tz = 0; tz < per_side; ++tz)
        {
            for (u32 tx = 0; tx < per_side; ++tx)
            {
                if (out.count >= k_max_tiles)
                    break;
                const float ox = cx - half + float(tx * k_cells) * s, oz = cz - half + float(tz * k_cells) * s;
                const float ex = ox + float(k_cells) * s, ez = oz + float(k_cells) * s;
                // entirely inside the finer ring
                if (k && ox >= prev_cx - prev_half && ex <= prev_cx + prev_half && oz >= prev_cz - prev_half &&
                    ez <= prev_cz + prev_half)
                    continue;
                // beyond the reach
                const float dx = std::max(std::max(ox - cam.x, cam.x - ex), 0.f);
                const float dz = std::max(std::max(oz - cam.z, cam.z - ez), 0.f);
                if (dx * dx + dz * dz > reach * reach)
                    continue;
                const float fx = std::max(cam.x - ox, ex - cam.x), fz = std::max(cam.z - oz, ez - cam.z);
                if (fx * fx + fz * fz < inner * inner)
                    continue;
                Fbox box;
                box.vMin.set(ox, y0, oz);
                box.vMax.set(ex, y1, ez);
                u32 mask = shadow ? FRUSTUM_P_LRTB : FRUSTUM_P_LRTB | FRUSTUM_P_FAR;
                if (frustum.testAABB(&box.vMin.x, mask) == fcvNone)
                    continue;
                out.tiles[out.count++].set(ox, oz, s, float(k));
            }
        }
        prev_cx = cx;
        prev_cz = cz;
        prev_half = half;
    }
    return out.count > 0;
}
} // namespace

u32 da_snow_level_terrain(Fvector4& xf, Fvector4& lvl)
{
    if (!g.uploaded || !g.terrain.live())
    {
        xf.set(0.f, 0.f, 0.f, 0.f);
        lvl.set(0.f, 1.f, 0.f, 0.f);
        return 0;
    }
    xf.set(1.f / g.texel, 1.f / g.texel, -g.origin.x / g.texel, -g.origin.y / g.texel);
    lvl.set(g.ymin, g.yrange, 0.f, 0.f);
    return g.terrain_version;
}

void da_snow_level_load()
{
    placeholders();
    g.cap = g_surface->deepest;
    // (The level's field is taken by the first frame: it is still being baked.)
    g.field_stamp = u32(-1);
    g.publish_frame = u32(-1);
}

void da_snow_level_unload()
{
    level_release();
    trails_release();
    publish_off();
    g.field = false;
    g.field_stamp = u32(-1);
    g.publish_frame = u32(-1);
    g.frame = nullptr;
}

void da_snow_forget_trails()
{
    da_snow_stamps_forget();
    trails_forget();
    g.level_fresh = true;
}

bool da_snow_active() { return g.layer_on; }

bool da_snow_depth_active() { return g.depth_on; }

void da_snow_frame_publish()
{
    if (!g_pWorld || g.publish_frame == Device.dwFrame)
        return;
    g.publish_frame = Device.dwFrame;
    placeholders();
    g.frame = &da_snow_frame();
    const SSnowFrame& fr = *g.frame;
    g.cap = fr.dirt.w > 0.f ? fr.dirt.w : g_surface->deepest;
    if (g.preset_pending != g.preset)
    {
        // the trail maps take the new sizes below
        g.preset = g.preset_pending;
        if (g.trails_live)
            trails_release();
    }
    if (!ensure_shaders())
    {
        publish_off();
        return;
    }
    sync_field();
    // The fields are made off the main thread when the season brings snow, and go back to the driver a while after
    // it melted: the frames meanwhile draw no snow, as before the onset.
    build_poll();
    if (g.field && fr.mean_depth > 0.f)
    {
        g.wanted_ms = Device.dwTimeGlobal;
        if (!g.uploaded)
            build_start();
    }
    else if (g.uploaded && Device.dwTimeGlobal - g.wanted_ms > g_surface->kept)
    {
        level_release();
        da_ground_snow_release();
        Msg("* [snow] the season has no snow: the level fields and the shells are let go of");
    }
    // A level-mean depth of 0 skips every snow pass (da_snow_field.h); the cover keys of the onset and
    // melt days ride on a small positive mean (the layer's dusting term).
    if (!g.field || !g.uploaded || fr.mean_depth <= 0.f)
    {
        // The season melted the snow: the trails go with it, and the depth starts over when it returns.
        if (g.trails_live)
            trails_release();
        g.level_fresh = true;
        publish_off();
        return;
    }
    if (!g.trails_live && !trails_create())
    {
        publish_off();
        return;
    }
    g.layer_on = true;
    g.depth_on = true;

    // Compacted residual of a print: the open snow's density against packed snow's.
    const Weight& weight = *g_weight;
    const float slush = std::max(1.f - (fr.state.x + fr.state.y + fr.state.z + fr.state.w), 0.f);
    const float rho = weight.fresh * fr.state.x + weight.settled * fr.state.y + weight.old * fr.state.z +
        weight.wet * fr.state.w + weight.slush * slush;
    g.share_open = clampr(rho / weight.trodden, weight.least_print, 1.f);
    g.rho_open = rho;
    g.shade = crown_shade();
    g.share_road = clampr((rho + (weight.road - rho) * clampr(fr.dirt.z, 0.f, 1.f)) / weight.trodden,
        weight.least_print, 1.f);
    g.level_xf.set(1.f / g.texel, 1.f / g.texel, -g.origin.x / g.texel, -g.origin.y / g.texel);

    // The windows' places of this frame; the fine window's constants follow the new L0 window.
    place_window(g.l1, k_coarse_step);
    place_window(g.l0, k_fine_step);
    const float half = float(g.l0.n) * 0.5f, fine_texel = g_prints->texel;
    g.fine_xf.set(1.f / fine_texel, float(g.l0.n), (float(g.l0.next_x) + half) * fine_texel,
        (float(g.l0.next_z) + half) * fine_texel);
    const float valid_half = (half - 2.f) * fine_texel;
    g.misc.set(g.cap, valid_half, 1.f, g_prints->fade * valid_half);
}

void da_snow_frame_prepare(CBackend& cmd_list)
{
    // A frame the camera update did not reach publishes here.
    if (g.publish_frame != Device.dwFrame)
    {
        da_snow_frame_publish();
        ConstantEpoch::frame_changed();
    }
    if (!g.depth_on || !g.frame)
        return;
    const SSnowFrame& fr = *g.frame;

    GPU_MARK_CTX(cmd_list, DA_snow_prepare);
    const SeasonKey key = season_key(fr);
    const bool season_moved = !(key == g.season);
    g.season = key;

    // The windows move first.
    Rect fresh[2];
    u32 fresh_count = 0;
    bool l1_changed = false, refilled = false;
    update_trails(cmd_list, fresh, fresh_count, l1_changed, refilled);

    // 5. the depth where it changed; all of it when the season moved, and once more to settle
    const bool full = season_moved || g.season_moved_prev || refilled || g.refilled_prev;
    g.stat_full = full;
    composite_fine(cmd_list, full, fresh, fresh_count);
    composite_level(cmd_list, season_moved || g.season_moved_prev, l1_changed);

    g.season_moved_prev = season_moved;
    g.refilled_prev = refilled;
    g.l1_changed_prev = l1_changed;
    g.dirty_prev.swap(g.dirty);
}

void da_snow_render_grid(CBackend& cmd_list)
{
    if (!g.depth_on || !g.shaders_ok || !g.frame)
        return;
    GridFrame grid;
    if (!grid_frame(grid))
    {
        g.stat_grid_tiles = 0;
        return;
    }
    grid_create();
    if (!g.grid_geom)
        return;
    g.stat_grid_tiles = grid.count;
    GPU_MARK_CTX(cmd_list, DA_snow_grid);

    // the albedo under the sky pixels the grid may cover
    cmd_list.set_Element(g.s_grid->E[1]);
    quad(cmd_list);

    cmd_list.set_Element(g.s_grid->E[0]);
    set_common(cmd_list);
    const float reach = g_surface->reach[g.preset];
    cmd_list.set_c("da_sn_grid", reach, g_surface->reach_fade * reach, g_surface->thinnest, k_grid_bias);
    R_constant* rings = cmd_list.get_c("da_sn_rings");
    R_constant* holes = cmd_list.get_c("da_sn_holes");
    R_constant* tiles = cmd_list.get_c("da_sn_tiles");
    for (u32 k = 0; k < k_max_rings; ++k)
    {
        cmd_list.set_ca(rings, k, grid.rings[k]);
        cmd_list.set_ca(holes, k, grid.holes[k]);
    }
    for (u32 i = 0; i < grid.count; ++i)
        cmd_list.set_ca(tiles, i, grid.tiles[i]);
    cmd_list.set_Geometry(g.grid_geom);
    constexpr u32 side = k_cells + 1;
    cmd_list.RenderInstanced(gvk::PT_TRIANGLELIST, 0, 0, side * side, 0, k_cells * k_cells * 2, grid.count);

    // the snow on the covers: roofs, decks, vehicles, crates
    g.stat_shell_chunks = 0;
    if (!ps_r__snow_shells)
        return;
    // the scene so far, for the shells' test of what lies under them
    RImplementation.Target->copy_depth(cmd_list);
    cmd_list.set_Element(g.s_grid->E[2]);
    set_common(cmd_list);
    const float roof_reach = g_surface->roof_reach[g.preset];
    cmd_list.set_c("da_sn_shell", roof_reach, 0.f, k_grid_bias, 0.f);
    cmd_list.set_c("da_sn_shell2", 0.f, 0.f, Device.mProject.k.z, Device.mProject.c.z);
    g.stat_shell_chunks = da_ground_shells_render(cmd_list, roof_reach);
}

bool da_snow_casts(u32 cascade)
{
    return cascade <= 1 && ps_r__snow_shadow && g.depth_on && g.shaders_ok && g.frame && g.grid_geom && g_surface->cells[g.preset];
}

void da_snow_render_cascade(CBackend& cmd_list, u32 cascade, const Fmatrix& vp)
{
    if (!da_snow_casts(cascade))
        return;
    // The second cascade only where the first one hands over (the eye's nearest metres are always the first's),
    // in cells of every other vertex.
    const bool outer = cascade > 0;
    GridFrame grid;
    if (!grid_frame(grid, g_surface->shadow_reach, &vp, outer ? g_surface->second_shadow_from : 0.f))
        return;
    cmd_list.set_xform_world(Fidentity);
    cmd_list.set_Element(g.s_grid->E[3]);
    set_common(cmd_list);
    const float reach = g_surface->reach[g.preset];
    cmd_list.set_c("da_sn_grid", reach, g_surface->reach_fade * reach, g_surface->thinnest, 0.f);
    R_constant* rings = cmd_list.get_c("da_sn_rings");
    R_constant* holes = cmd_list.get_c("da_sn_holes");
    R_constant* tiles = cmd_list.get_c("da_sn_tiles");
    for (u32 k = 0; k < k_max_rings; ++k)
    {
        cmd_list.set_ca(rings, k, grid.rings[k]);
        cmd_list.set_ca(holes, k, grid.holes[k]);
    }
    for (u32 i = 0; i < grid.count; ++i)
        cmd_list.set_ca(tiles, i, grid.tiles[i]);
    cmd_list.set_Geometry(g.grid_geom);
    constexpr u32 side = k_cells + 1;
    constexpr u32 half_cells = (k_cells / 2) * (k_cells / 2);
    if (outer)
        cmd_list.RenderInstanced(gvk::PT_TRIANGLELIST, 0, 0, side * side, k_cells * k_cells * 6, half_cells * 2, grid.count);
    else
        cmd_list.RenderInstanced(gvk::PT_TRIANGLELIST, 0, 0, side * side, 0, k_cells * k_cells * 2, grid.count);
    cmd_list.set_CullMode(CULL_CCW);
}

void da_snow_apply_layer(CBackend& cmd_list)
{
    if (!g.layer_on || !g.shaders_ok || !g.frame)
        return;
    SceneTargets* T = RImplementation.Target;
    if (!T)
        return;
    const SSnowFrame& fr = *g.frame;
    GPU_MARK_CTX(cmd_list, DA_snow_layer);

    const env::WeatherFrame& weather = env::frame().weather;
    Fvector sun = weather.sun_dir;
    sun.invert();
    sun.normalize_safe();
    // How strongly the sun shines through: its colour's luminance, nothing while it is down. An overcast
    // weather's dim sun makes no glints.
    const Shine& shine = *g_light;
    const Fvector& sun_rgb = weather.sun_color;
    const float sun_lum = 0.2126f * sun_rgb.x + 0.7152f * sun_rgb.y + 0.0722f * sun_rgb.z;
    const float sun_strength = sun.y > shine.glint_sun_height ?
        clampr((sun_lum - shine.glint_sun_from) * shine.glint_sun_gain, 0.f, 1.f) :
        0.f;
    const float metres_per_px = 2.f * std::tan(deg2rad(Device.fFOV) * 0.5f) / float(std::max(Device.dwRenderHeight, 1u));
    const float covered = std::max(std::max(fr.cover.x, fr.cover.y), std::max(fr.cover.z, fr.cover.w));

    const auto constants = [&] {
        set_common(cmd_list);
        cmd_list.set_c("da_sn_v2w", Device.mInvView);
        cmd_list.set_c("da_sn_w2v", Device.mView);
        cmd_list.set_c("da_sn_sun", sun.x, sun.y, sun.z, sun_strength);
        // dusting from the cover keys only while the depth model has (almost) nothing to draw
        // the glints' strength (r__snow_glint) and reach
        cmd_list.set_c("da_sn_layer", covered > 0.f ? clampr(1.f - fr.mean_depth / shine.dusting_depth, 0.f, 1.f) : 0.f,
            shine.dusting_above, ps_r__snow_glint, metres_per_px);
        cmd_list.set_c("da_sn_layer2", clampr(fr.fall.x / shine.fresh_fall, 0.f, 1.f), shine.detail_range, shine.glint_range, 0.f);
        cmd_list.set_c("da_sn_stain", g.stain_xf);
        cmd_list.set_c("da_snow_cover", fr.cover);
        cmd_list.set_c("da_snow_state", fr.state);
        cmd_list.set_c("da_snow_surf", fr.surf);
        cmd_list.set_c("da_snow_dirt", fr.dirt);
        // the keys are DATA's; a frame without them falls back to settled snow
        const auto albedo = [&settled = shine.settled_albedo](const Fvector4& a) {
            return (a.x + a.y + a.z > 0.05f) ? a : Fvector4{settled.x, settled.y, settled.z, 0.f};
        };
        cmd_list.set_c("da_snow_albedo_open", albedo(fr.albedo_open));
        cmd_list.set_c("da_snow_albedo_road", albedo(fr.albedo_road));
        cmd_list.set_c("da_snow_albedo_trees", albedo(fr.albedo_trees));
    };

    // pass A: the G-buffer -> scratch (accumulator, generic 1), at the render size whatever the rain left
    T->u_setrt(cmd_list, T->rt_Accumulator, T->rt_Generic_1, T->rt_Render_Depth);
    RImplementation.rmNormal(cmd_list);
    cmd_list.set_Element(g.s_layer->E[0]);
    constants();
    quad(cmd_list);

    // pass B: the scratch -> the G-buffer, where pass A changed a pixel
    T->u_setrt(cmd_list, T->rt_Position, T->rt_Color, T->rt_Render_Depth);
    cmd_list.set_Element(g.s_layer->E[1]);
    quad(cmd_list);
}

void da_snow_apply_preset(u32 preset)
{
    const u32 p = std::min(preset, k_presets - 1);
    da_ground_apply_preset(p);
    g.preset_pending = p;
}

Fvector4 da_snow_fine_xf() { return g.fine_xf; }
// QA: the fine depth texture (r__snow_window_probe).
gvk::Texture2D* da_snow_fine_surface() { return g.fine.surface; }

Fvector4 da_snow_level_xf() { return g.level_xf; }

float da_snow_cap() { return g.cap; }

Fvector4 da_snow_misc() { return g.misc; }

void da_snow_destroy()
{
    build_abandon(true);
    g.fine.destroy();
    g.trod.destroy();
    g.roof.destroy();
    g.terrain.destroy();
    g.shelter.destroy();
    g.top.destroy();
    g.walk.destroy();
    g.overhang.destroy();
    g.clear.destroy();
    g.stain_cells.destroy();
    g.stains.destroy();
    g.level.destroy();
    g.road.destroy();
    g.weights.destroy();
    g.factors.destroy();
    g.base.destroy();
    g.l0.tex.destroy();
    g.l1.tex.destroy();
    g.l0 = {};
    g.l1 = {};
    g.stamp_buf.destroy();
    g.tile_buf.destroy();
    g.grid_geom = nullptr;
    g.quad_geom = nullptr;
    release(g.grid_vb);
    release(g.grid_ib);
    for (Compute* c : {&g.cs_clear, &g.cs_stamp, &g.cs_scroll, &g.cs_refill, &g.cs_pool, &g.cs_composite, &g.cs_level})
        c->destroy();
    g.s_grid = nullptr;
    g.s_layer = nullptr;
    g.shaders_tried = false;
    g.shaders_ok = false;
    g.field_stamp = u32(-1);
    g.field = false;
    g.uploaded = false;
    g.trails_live = false;
    g.publish_frame = u32(-1);
    g.frame = nullptr;
    publish_off();
    da_ground_destroy();
}

void da_snow_stats()
{
    const Preset p = g_surface->of(g.preset);
    Msg("* [snow] preset %u: layer %s, depth %s, field %s %ux%u @ %.2f m (uploaded %s), cap %.3f m", g.preset,
        g.layer_on ? "on" : "off", g.depth_on ? "on" : "off", g.field ? "yes" : "no", g.dim_x, g.dim_z, g.texel,
        g.uploaded ? "yes" : "no", g.cap);
    Msg("* [snow] trails: L0 %u @ %.4f m at (%d, %d), L1 %u @ %.3f m at (%d, %d), live %s", g.l0.n, g.l0.texel, g.l0.org_x,
        g.l0.org_z, g.l1.n, g.l1.texel, g.l1.org_x, g.l1.org_z, g.trails_live ? "yes" : "no");
    Msg("* [snow] last frame: stamps %u near / %u far, fine tiles %u (%s), level texels %u, grid tiles %u of %u (n %u, s0 %.3f, "
        "reach %.0f m)",
        g.stat_stamps_near, g.stat_stamps_far, g.stat_tiles, g.stat_full ? "full" : "dirty", g.stat_level_texels,
        g.stat_grid_tiles, p.rings * (p.grid_n / k_cells) * (p.grid_n / k_cells), p.grid_n, p.grid_s0, p.reach);
    Msg("* [snow] shells: %u chunks drawn (reach %.0f m)", g.stat_shell_chunks, g_surface->roof_reach[g.preset]);
    // (the last frame's near stamps as uploaded: where, how high, how big, of what kind)
    for (u32 i = 0; i < g.stat_stamps_near && i < 16 && size_t(i) * 3 + 1 < g.stamps.size(); ++i)
        Msg("* [snow]   stamp %u: %.2f %.2f y %.2f r %.2f kind %.0f", i, g.stamps[i * 3].x, g.stamps[i * 3].y, g.stamps[i * 3].z,
            g.stamps[i * 3].w, g.stamps[i * 3 + 1].y);
    if (g.frame)
    {
        const SSnowFrame& fr = *g.frame;
        Msg("* [snow] frame: mean depth %.3f m, cover %.2f/%.2f/%.2f/%.2f, S %.3f/%.3f/%.3f/%.3f, Mc %.3f/%.3f/%.3f/%.3f, "
            "fall %.4f m/h, refill %.2e m/s, state fresh %.2f settled %.2f old %.2f wet %.2f",
            fr.mean_depth, fr.cover.x, fr.cover.y, fr.cover.z, fr.cover.w, fr.S.x, fr.S.y, fr.S.z, fr.S.w, fr.Mc.x, fr.Mc.y,
            fr.Mc.z, fr.Mc.w, fr.fall.x, fr.fall.y, fr.state.x, fr.state.y, fr.state.z, fr.state.w);
    }
    Fvector4 win, win2;
    const bool window = da_ground_window(win, win2);
    Msg("* [snow] ground window: %s, centre (%.1f, %.1f), half %.1f m, %u texels @ %.3f m", window ? "valid" : "none", win.x,
        win.y, win.z, u32(win2.x), win2.y > 0.f ? 1.f / win2.y : 0.f);
    // the yellow snow nearest the camera
    {
        const Fvector& eye = Device.vCameraPosition;
        xr_vector<std::pair<float, Fvector4>> near_st;
        for (const Fvector4& st : g.stain_list)
            near_st.emplace_back(_sqr(st.x - eye.x) + _sqr(st.y - eye.z), st);
        std::sort(near_st.begin(), near_st.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (size_t k = 0; k < std::min<size_t>(near_st.size(), 8); ++k)
            Msg("* [snow]   stain %u: %.2f %.2f r %.2f, %.0f m", u32(k), near_st[k].second.x, near_st[k].second.y,
                near_st[k].second.z, std::sqrt(near_st[k].first));
    }
    da_prints_stats();
}
} // namespace xray::render

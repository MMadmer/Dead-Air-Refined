// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The level's snow fields at 1 m (docs/dead-air/WINTER.md), baked from the collision mesh and
// level.details and kept in the store of cooked data (docs/dead-air/ASSETS.md):
//   ground  - the surface open country goes on over (SnowGround.h), filled in under roofs, decks and objects;
//   top     - the topmost non-passable surface, where snow lies (roofs and decks get snow, nothing
//             under them); passable things - tree crowns, bushes, water, occluders - are skipped;
//   classes - open, under trees (passable crowns and tree visuals), road (paved collision materials
//             minus railway ballast, wide paved yards excepted), drift (the lee of walls, fences,
//             buildings and forest edges for the westerly winter wind, windward toes, hollows, yards);
//   clear   - the most snow that may lie before doorways, gates and low windows (SnowOpenings.h);
//   factors - accumulation A (slope, lee, hollows, canopy), melt M (sun aspect, tree wells, lee,
//             paving), a two-octave noise and the neglect N;
//   LUT     - this level's 365 days of (S_c, Mc_c) per class, solved from histograms of its own
//             A_c / M_c so that every class hits the cover and depth keys of [snow_keys].
// Thresholds and material names are data ([snow_bake] of dead_air_x64_seasons.ltx).

#include "StdAfx.h"
#include "level/da_snow_bake.h"
#include "level/SnowGround.h"
#include "level/SnowOpenings.h"
#include "object/da_snow_deformers.h"
#include "xrEngine/da_snow_field.h"
#include "xrEngine/Environment.h"
#include "xrEngine/VoxelTerrain.h"
#include "xrEngine/env/TopRaster.h"
#include "xrEngine/env/DrawnWater.h"
#include "xrAssets/Cooked.h"
#include "xrAssets/Lane.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrCore/Threading/ParallelFor.hpp"
#include "base/ai_space.h"
#include "xrAICore/Navigation/level_graph.h"

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <optional>
#include <span>
#include "xrCDB/xr_area.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/IGame_Persistent.h"

namespace
{
constexpr float none_y = snow::no_surface;
constexpr u32 max_dim = 4096;     // texels per axis; the largest shipped level is 1.6 km
// Rises with every change of what the bake makes of the same data and of how the store keeps it (cooked_snow).
constexpr u32 snow_bake_version = 2;

// ---- Data ---------------------------------------------------------------------------------------------

// [snow_bake] of dead_air_x64_seasons.ltx (docs/dead-air/SEASON_DATA.md has every field); the defaults
// below are the same values, so a missing file or line bakes the shipped level.
struct SBakeNumbers
{
    float texel = 1.f;
    float ground_band = 1.f;                  // ground_dy
    float receiver_ny = 0.5f;
    float slope_lo = 0.35f, slope_hi = 0.75f; // slope = a, b: saturate((ny - a) / b)
    float canopy_height = 2.f;                // crown_h
    float tree_disc_radius = 2.4f, tree_disc_weight = 0.7f; // tree_disc = a x the half-width, weight
    float canopy_blur = 3.f, canopy_class = 0.5f, canopy_soft = 0.2f, canopy_lee_cut = 0.3f, canopy_snow = 0.45f;
    float well_lo = 0.2f, well_hi = 0.6f;     // tree_well = a, b (the melt weight is melt's b)
    float forest_area = 300.f;
    float obstacle = 0.8f, lee_cap = 2.5f, blob_area = 4.f, wall_ny = 0.3f;
    float wind_from[8]{270.f, 247.5f, 292.5f}, wind_weight[8]{1.f, 0.7f, 0.7f};
    u32 wind_dirs = 3;
    float lee_reach = 15.f, lee_flat = 6.f, lee_end = 12.f;
    float toe_reach = 1.5f, toe_weight = 0.45f;
    float hollow_blur = 9.f, hollow_lo = 0.2f, hollow_range = 0.4f;
    float building_height = 2.5f, building_area = 25.f;
    float yard_weight = 0.7f, yard_decay = 10.f, yard_reach = 20.f;
    float fence_height = 0.6f, fence_weight = 0.5f, fence_reach = 5.f;
    float drift_class = 0.5f, class_blur = 3.f;
    float lee_gain = 0.6f, drift_min = 0.3f, drift_max = 1.6f; // drift_factor
    float depression_blur = 7.f, depression_gain = 2.5f, depression_min = 0.7f, depression_max = 1.4f;
    float sun_elevation = 15.f;
    float melt_sun = 0.35f, melt_treewell = 0.4f, melt_lee = 0.3f, melt_road = 0.4f;
    float noise_len[4]{3.f, 12.f}, noise_weight[4]{0.6f, 0.4f};
    u32 noise_octaves = 2;
    float floor_a = 0.001f, floor_m = 0.2f;
    float cover_eps = 0.01f;
    u32 lut_bins = 256;
    float rail_dilation = 8.f, wide_paved = 25.f;
    snow::GroundNumbers ground;
    snow::OpeningNumbers openings;
};
struct SBakeParams : SBakeNumbers
{
    xr_string road{"materials\\asphalt, materials\\gravel, materials\\concrete"};
    xr_string ballast{"materials\\gravel"};
    xr_string rail{"materials\\metal, materials\\metal_pipe"};
    xr_string skip{"materials\\bush, materials\\bush_sux, materials\\death, materials\\fake, materials\\occ, "
                   "materials\\water, materials\\water_radiation"};
    xr_string crown{"materials\\bush, materials\\bush_sux"};
    xr_string water{"materials\\water, materials\\water_radiation"};
    xr_string trunk{"materials\\tree_trunk"};
    xr_string soil{"default, materials\\earth, materials\\grass, materials\\earth_slide, materials\\dirt, materials\\sand, "
                   "materials\\earth_death"};
    xr_string fence{"materials\\setka_rabica, materials\\wooden_board, materials\\wood, materials\\concrete"};
};

// A tree visual's crown half-width the tree_disc factor scales (the game layer sees the root, not the
// bounding box; the shipped trees run 5-7 m across).
constexpr float tree_half_width = 3.f;

SBakeParams read_params()
{
    SBakeParams p;
    string_path path;
    FS.update_path(path, "$game_config$", "dead_air_x64_seasons.ltx");
    if (!FS.exist(path))
        return p;
    const CInifile ini(path, TRUE);
    constexpr pcstr S = "snow_bake";
    if (!ini.section_exist(S))
        return p;
    // Up to n comma-separated numbers: the ones present replace the defaults in order.
    const auto v = [&](pcstr line, std::initializer_list<float*> out) {
        if (!ini.line_exist(S, line))
            return;
        pcstr src = ini.r_string(S, line);
        const int n = std::min(_GetItemCount(src, ','), int(out.size()));
        auto it = out.begin();
        for (int i = 0; i < n; ++i, ++it)
        {
            string64 item;
            _GetItem(src, i, item, ',');
            float x;
            if (scan(item, x) == 1 && _valid(x))
                **it = x;
        }
    };
    const auto list = [&](pcstr line, float* out, u32 cap) {
        if (!ini.line_exist(S, line))
            return 0u;
        pcstr src = ini.r_string(S, line);
        const u32 n = std::min(u32(_GetItemCount(src, ',')), cap);
        u32 got = 0;
        for (u32 i = 0; i < n; ++i)
        {
            string64 item;
            _GetItem(src, int(i), item, ',');
            float x;
            if (scan(item, x) == 1 && _valid(x))
                out[got++] = x;
        }
        return got;
    };
    const auto l = [&](pcstr line, xr_string& out) {
        if (ini.line_exist(S, line))
            out = ini.r_string(S, line);
    };

    v("texel", {&p.texel});
    v("receiver_ny", {&p.receiver_ny});
    v("ground_dy", {&p.ground_band});
    float slope_b = p.slope_hi - p.slope_lo;
    v("slope", {&p.slope_lo, &slope_b});
    p.slope_hi = p.slope_lo + std::max(slope_b, 0.01f);
    v("crown_h", {&p.canopy_height});
    float disc_factor = p.tree_disc_radius / tree_half_width;
    v("tree_disc", {&disc_factor, &p.tree_disc_weight});
    p.tree_disc_radius = disc_factor * tree_half_width;
    v("canopy_blur", {&p.canopy_blur});
    v("canopy_class", {&p.canopy_class, &p.canopy_soft});
    v("canopy_lee", {&p.canopy_lee_cut});
    v("canopy_shield", {&p.canopy_snow});
    v("tree_well", {&p.well_lo, &p.well_hi});
    v("forest_area", {&p.forest_area});
    v("obstacle_h", {&p.obstacle});
    v("obstacle_cap", {&p.lee_cap});
    v("obstacle_area", {&p.blob_area});
    v("wall_ny", {&p.wall_ny});
    {
        float from[8], weight[8];
        const u32 nf = list("wind_from", from, 8);
        if (nf)
        {
            const u32 nw = list("wind_weight", weight, 8);
            p.wind_dirs = nf;
            for (u32 i = 0; i < nf; ++i)
            {
                p.wind_from[i] = from[i];
                p.wind_weight[i] = i < nw ? weight[i] : 1.f;
            }
        }
    }
    v("lee_reach", {&p.lee_reach});
    v("lee_flat", {&p.lee_flat});
    v("lee_end", {&p.lee_end});
    v("toe_reach", {&p.toe_reach});
    v("toe_weight", {&p.toe_weight});
    v("hollow", {&p.hollow_blur, &p.hollow_lo, &p.hollow_range});
    v("building", {&p.building_height, &p.building_area});
    v("yard", {&p.yard_weight, &p.yard_decay, &p.yard_reach});
    v("fence", {&p.fence_height, &p.fence_weight, &p.fence_reach});
    v("drift_class", {&p.drift_class});
    v("class_blur", {&p.class_blur});
    v("drift_factor", {&p.lee_gain, &p.drift_min, &p.drift_max});
    v("depression", {&p.depression_blur, &p.depression_gain, &p.depression_min, &p.depression_max});
    v("sun_elevation", {&p.sun_elevation});
    v("melt", {&p.melt_sun, &p.melt_treewell, &p.melt_lee, &p.melt_road});
    {
        float pairs[8];
        const u32 n = list("noise", pairs, 8) / 2;
        if (n)
        {
            p.noise_octaves = n;
            for (u32 i = 0; i < n; ++i)
            {
                p.noise_len[i] = pairs[2 * i];
                p.noise_weight[i] = pairs[2 * i + 1];
            }
        }
    }
    // The noise amplitudes and the drift shape belong to the field's depth formula (SSnowField), which
    // the renderer evaluates too: the data can only confirm them.
    {
        float amp_open = 0.35f, amp_road = 0.15f, shape_a = 0.5f, shape_b = 0.3f;
        v("noise_amp", {&amp_open, &amp_road});
        v("drift_shape", {&shape_a, &shape_b});
        if (_abs(amp_open - 0.35f) > 1e-4f || _abs(amp_road - 0.15f) > 1e-4f || _abs(shape_a - 0.5f) > 1e-4f ||
            _abs(shape_b - 0.3f) > 1e-4f)
            Msg("! [snow] [snow_bake] noise_amp / drift_shape differ from the snow field's fixed formula "
                "(0.35, 0.15 / 0.5, 0.3): the formula's values are used");
    }
    v("floor", {&p.floor_a, &p.floor_m});
    v("cover_eps", {&p.cover_eps});
    float bins = float(p.lut_bins);
    v("lut_bins", {&bins});
    p.lut_bins = u32(clampr(bins, 32.f, 1024.f));
    v("rail_dilation", {&p.rail_dilation});
    v("wide_paved", {&p.wide_paved});
    v("ground_step", {&p.ground.slope, &p.ground.agree, &p.ground.kerb});
    v("ground_object", {&p.ground.object_area, &p.ground.terrace});
    v("ground_room", {&p.ground.room});
    v("opening", {&p.openings.narrowest, &p.openings.widest, &p.openings.depth, &p.openings.entered});
    v("clear", {&p.openings.trodden, &p.openings.rise, &p.openings.pad});
    v("clear_sill", {&p.openings.sill});
    l("road", p.road);
    l("ballast", p.ballast);
    l("rail", p.rail);
    l("skip", p.skip);
    l("crown", p.crown);
    l("water", p.water);
    l("trunk", p.trunk);
    l("soil", p.soil);
    l("fence_materials", p.fence);

    p.texel = clampr(p.texel, 0.5f, 4.f);
    p.hollow_range = std::max(p.hollow_range, 0.01f);
    p.lee_flat = clampr(p.lee_flat, 0.f, p.lee_end - 0.01f);
    p.floor_m = clampr(p.floor_m, 0.05f, 1.f);
    p.floor_a = clampr(p.floor_a, 1e-5f, 0.1f);
    p.cover_eps = clampr(p.cover_eps, 0.001f, 0.05f);
    p.wind_dirs = clampr(p.wind_dirs, 1u, 8u);
    p.canopy_soft = std::max(p.canopy_soft, 0.01f);
    p.openings.narrowest = clampr(p.openings.narrowest, 0.1f, 10.f);
    p.openings.widest = clampr(p.openings.widest, p.openings.narrowest, 20.f);
    p.openings.depth = clampr(p.openings.depth, 0.1f, 3.f);
    p.openings.entered = clampr(p.openings.entered, 0.1f, p.openings.depth);
    p.openings.trodden = clampr(p.openings.trodden, 0.f, 1.f);
    p.openings.pad = clampr(p.openings.pad, 0.f, 10.f);
    p.openings.rise = clampr(p.openings.rise, 0.05f, 5.f);
    return p;
}

// ---- Materials ------------------------------------------------------------------------------------------

enum : u16
{
    mc_road = 1 << 0,
    mc_ballast = 1 << 1,
    mc_rail = 1 << 2,
    mc_skip = 1 << 3,
    mc_crown = 1 << 4,
    mc_water = 1 << 5,
    mc_trunk = 1 << 6,
    mc_soil = 1 << 7,
    mc_fence = 1 << 8,
    mc_clear = 1 << 9, // seen through: a window's pane
};

// A data name matches the full material name ("materials\asphalt") or its last part ("asphalt").
bool in_list(const xr_string& list, pcstr name)
{
    pcstr leaf = strrchr(name, '\\');
    leaf = leaf ? leaf + 1 : name;
    const int n = _GetItemCount(list.c_str(), ',');
    for (int i = 0; i < n; ++i)
    {
        string128 item;
        _GetItem(list.c_str(), i, item, ',');
        if (*item && (!xr_stricmp(item, name) || !xr_stricmp(item, leaf)))
            return true;
    }
    return false;
}

xr_vector<u16> material_classes(const SBakeParams& p)
{
    xr_vector<u16> cls(GMLib.CountMaterial(), 0);
    for (u32 i = 0; i < cls.size(); ++i)
    {
        const SGameMtl* m = GMLib.GetMaterialByIdx(u16(i));
        if (!m)
            continue;
        pcstr name = m->m_Name.c_str();
        u16 c = 0;
        const bool passable = m->Flags.test(SGameMtl::flPassable);
        const bool liquid = m->Flags.test(SGameMtl::flLiquid);
        if (in_list(p.road, name))
            c |= mc_road;
        if (in_list(p.ballast, name))
            c |= mc_ballast;
        if (in_list(p.rail, name))
            c |= mc_rail;
        if (passable || in_list(p.skip, name))
            c |= mc_skip;
        if (in_list(p.crown, name))
            c |= mc_crown | mc_skip;
        // Liquid AND passable: a tiled floor carries flLiquid too, and it is a floor.
        if (in_list(p.water, name) || (liquid && passable))
            c |= mc_water | mc_skip;
        if (in_list(p.trunk, name))
            c |= mc_trunk;
        if (in_list(p.soil, name))
            c |= mc_soil;
        if (in_list(p.fence, name))
            c |= mc_fence;
        if (m->fVisTransparencyFactor > 0.5f)
            c |= mc_clear;
        cls[i] = c;
    }
    return cls;
}

// ---- Grid ---------------------------------------------------------------------------------------------

using env::raster_centres;
using env::raster_cover;

using snow::parallel_rows;
using SGrid = snow::Grid;

// Box blur of radius r (window 2r + 1), edges replicated, separable.
xr_vector<float> box_blur(const SGrid& g, const xr_vector<float>& src, int r)
{
    xr_vector<float> tmp(src.size()), out(src.size());
    if (r <= 0)
        return src;
    const float inv = 1.f / float(2 * r + 1);
    parallel_rows(g.nz, [&](int z) {
        const float* s = &src[g.at(0, z)];
        float* d = &tmp[g.at(0, z)];
        double acc = 0.0;
        for (int k = -r; k <= r; ++k)
            acc += s[clampr(k, 0, g.nx - 1)];
        for (int x = 0; x < g.nx; ++x)
        {
            d[x] = float(acc) * inv;
            acc += s[std::min(x + r + 1, g.nx - 1)] - s[std::max(x - r, 0)];
        }
    });
    xr_parallel_for("snow: bake", TaskRange<size_t>(0, size_t(g.nx)), [&](const TaskRange<size_t>& rng) {
        for (int x = int(rng.begin()); x != int(rng.end()); ++x)
        {
            double acc = 0.0;
            for (int k = -r; k <= r; ++k)
                acc += tmp[g.at(x, clampr(k, 0, g.nz - 1))];
            for (int z = 0; z < g.nz; ++z)
            {
                out[g.at(x, z)] = float(acc) * inv;
                acc += tmp[g.at(x, std::min(z + r + 1, g.nz - 1))] - tmp[g.at(x, std::max(z - r, 0))];
            }
        }
    });
    return out;
}

// A blur without the box's corners: a tree stays round in it.
xr_vector<float> round_blur(const SGrid& g, const xr_vector<float>& src, int r) { return box_blur(g, box_blur(g, src, r), r); }

// Chamfer distance (m) to the nearest seed texel, two passes with 1 and sqrt(2) steps.
xr_vector<float> distance_to(const SGrid& g, const xr_vector<u8>& seed)
{
    const float inf = 1e9f, s1 = g.texel, s2 = g.texel * 1.41421356f;
    xr_vector<float> d(g.size());
    for (size_t i = 0; i < d.size(); ++i)
        d[i] = seed[i] ? 0.f : inf;
    for (int z = 0; z < g.nz; ++z)
        for (int x = 0; x < g.nx; ++x)
        {
            float v = d[g.at(x, z)];
            if (x > 0)
                v = std::min(v, d[g.at(x - 1, z)] + s1);
            if (z > 0)
            {
                v = std::min(v, d[g.at(x, z - 1)] + s1);
                if (x > 0)
                    v = std::min(v, d[g.at(x - 1, z - 1)] + s2);
                if (x < g.nx - 1)
                    v = std::min(v, d[g.at(x + 1, z - 1)] + s2);
            }
            d[g.at(x, z)] = v;
        }
    for (int z = g.nz - 1; z >= 0; --z)
        for (int x = g.nx - 1; x >= 0; --x)
        {
            float v = d[g.at(x, z)];
            if (x < g.nx - 1)
                v = std::min(v, d[g.at(x + 1, z)] + s1);
            if (z < g.nz - 1)
            {
                v = std::min(v, d[g.at(x, z + 1)] + s1);
                if (x < g.nx - 1)
                    v = std::min(v, d[g.at(x + 1, z + 1)] + s2);
                if (x > 0)
                    v = std::min(v, d[g.at(x - 1, z + 1)] + s2);
            }
            d[g.at(x, z)] = v;
        }
    return d;
}

// Keeps (or drops) the 8-connected components of `mask` by their area in texels.
void filter_components(const SGrid& g, xr_vector<u8>& mask, float min_area_texels, bool keep_large)
{
    xr_vector<int> label(mask.size(), -1);
    xr_vector<size_t> stack, members;
    for (size_t start = 0; start < mask.size(); ++start)
    {
        if (!mask[start] || label[start] >= 0)
            continue;
        members.clear();
        stack.clear();
        stack.push_back(start);
        label[start] = 1;
        while (!stack.empty())
        {
            const size_t i = stack.back();
            stack.pop_back();
            members.push_back(i);
            const int x = int(i % size_t(g.nx)), z = int(i / size_t(g.nx));
            for (int dz = -1; dz <= 1; ++dz)
                for (int dx = -1; dx <= 1; ++dx)
                {
                    const int xx = x + dx, zz = z + dz;
                    if ((!dx && !dz) || xx < 0 || zz < 0 || xx >= g.nx || zz >= g.nz)
                        continue;
                    const size_t j = g.at(xx, zz);
                    if (mask[j] && label[j] < 0)
                    {
                        label[j] = 1;
                        stack.push_back(j);
                    }
                }
        }
        const bool large = float(members.size()) >= min_area_texels;
        if (large != keep_large)
            for (const size_t i : members)
                mask[i] = 0;
    }
}

// Hermite step of x from a to b, 0..1.
float smooth_step(float a, float b, float x)
{
    const float t = clampr((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

// 2D value noise on a hashed lattice (smooth-step fade), -1..1, a pure function of the world position.
float value_noise2(float x, float z, u32 seed)
{
    const float fx = std::floor(x), fz = std::floor(z);
    const int ix = int(fx), iz = int(fz);
    float tx = x - fx, tz = z - fz;
    tx = tx * tx * (3.f - 2.f * tx);
    tz = tz * tz * (3.f - 2.f * tz);
    const auto h = [seed](int cx, int cz) {
        u32 v = u32(cx) * 0x8da6b343u ^ u32(cz) * 0xd8163841u ^ seed;
        v ^= v >> 15;
        v *= 0x2c1b3c6du;
        v ^= v >> 12;
        v *= 0x297a2d39u;
        v ^= v >> 15;
        return float(v >> 8) * (2.f / 16777216.f) - 1.f;
    };
    const float a = h(ix, iz) + (h(ix + 1, iz) - h(ix, iz)) * tx;
    const float b = h(ix, iz + 1) + (h(ix + 1, iz + 1) - h(ix, iz + 1)) * tx;
    return a + (b - a) * tz;
}

// ---- level.details ------------------------------------------------------------------------------------

// The slot heightmap of level.details (DetailFormat.h: DetailHeader, DetailSlot of 16 bytes, 2 m
// slots; y_base 12 bits of 20 cm from -200 m, y_height 8 bits of 10 cm).
struct SDetailSlots
{
    IReader* file{};
    IReader* body{}; // the slots lie in it
    const u8* slots{};
    u32 count{};
    int size_x{}, size_z{}, offs_x{}, offs_z{};

    bool open()
    {
        if (!FS.exist("$level$", "level.details"))
            return false;
        string_path fn;
        FS.update_path(fn, "$level$", "level.details");
        file = FS.r_open(fn);
        if (!file)
            return false;
        bool ok = false;
        if (IReader* head = file->open_chunk(0))
        {
            if (head->length() >= 6 * sizeof(u32) && head->r_u32() == 3)
            {
                head->r_u32();
                offs_x = head->r_s32();
                offs_z = head->r_s32();
                size_x = head->r_s32();
                size_z = head->r_s32();
                ok = size_x > 0 && size_z > 0;
            }
            head->close();
        }
        if (ok)
            body = file->open_chunk(2);
        if (body)
        {
            slots = static_cast<const u8*>(body->pointer());
            count = u32(body->length() / 16);
        }
        return ok && slots;
    }
    void close()
    {
        if (body)
            body->close();
        if (file)
            FS.r_close(file);
        body = nullptr;
        file = nullptr;
        slots = nullptr;
    }
    // The ground span of the slot under a world XZ; false where the compiler wrote nothing.
    bool span(float wx, float wz, float& lo, float& hi) const
    {
        const int dx = iFloor(wx * 0.5f) + offs_x, dz = iFloor(wz * 0.5f) + offs_z;
        if (dx < 0 || dz < 0 || dx >= size_x || dz >= size_z)
            return false;
        const u32 at = u32(dz) * u32(size_x) + u32(dx);
        if (at >= count)
            return false;
        const u8* p = slots + size_t(at) * 16;
        const u32 packed = u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16) | (u32(p[3]) << 24);
        const u32 y_base = packed & 0xfffu;
        if (!y_base)
            return false;
        lo = float(y_base) * 0.2f - 200.f;
        hi = lo + float((packed >> 12) & 0xffu) * 0.1f;
        return true;
    }
};

// ---- Season LUT ------------------------------------------------------------------------------------------

struct SBin
{
    float w, a, m;
};

struct SClassSamples
{
    xr_vector<SBin> bins;
    bool p90 = false;     // the drift key is the 90th percentile of the covered texels
    float eps = 0.01f;    // covered above this depth
};

// Bins (A_c, M_c) of one class: lut_bins along A by 16 along M, each over the class's own range and
// holding its weight and the mean of its members. Fine along A, where the cover quantile cuts.
SClassSamples make_bins(const xr_vector<Fvector2>& am, bool p90, u32 lut_bins, float eps)
{
    SClassSamples out;
    out.p90 = p90;
    out.eps = eps;
    if (am.empty())
        return out;
    const int na = int(lut_bins), nm = 16;
    float a_lo = flt_max, a_hi = -flt_max, m_lo = flt_max, m_hi = -flt_max;
    for (const Fvector2& v : am)
    {
        a_lo = std::min(a_lo, v.x);
        a_hi = std::max(a_hi, v.x);
        m_lo = std::min(m_lo, v.y);
        m_hi = std::max(m_hi, v.y);
    }
    const float a_scale = float(na) / std::max(a_hi - a_lo, 1e-4f);
    const float m_scale = float(nm) / std::max(m_hi - m_lo, 1e-4f);
    xr_vector<double> w(size_t(na) * nm, 0.0), sa(size_t(na) * nm, 0.0), sm(size_t(na) * nm, 0.0);
    for (const Fvector2& v : am)
    {
        const int ia = clampr(int((v.x - a_lo) * a_scale), 0, na - 1);
        const int im = clampr(int((v.y - m_lo) * m_scale), 0, nm - 1);
        const size_t k = size_t(im) * na + size_t(ia);
        w[k] += 1.0;
        sa[k] += v.x;
        sm[k] += v.y;
    }
    for (size_t k = 0; k < w.size(); ++k)
        if (w[k] > 0.0)
            out.bins.push_back({float(w[k]), float(sa[k] / w[k]), float(sm[k] / w[k])});
    return out;
}

struct SSolveScratch
{
    xr_vector<std::pair<float, float>> rw; // value, weight
};

// Weighted q-quantile of rw (sorted in place).
float weighted_quantile(xr_vector<std::pair<float, float>>& rw, float q)
{
    std::sort(rw.begin(), rw.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    double total = 0.0;
    for (const auto& v : rw)
        total += v.second;
    const double target = total * double(clampr(q, 0.f, 1.f));
    double acc = 0.0;
    for (const auto& v : rw)
    {
        acc += v.second;
        if (acc >= target)
            return v.first;
    }
    return rw.empty() ? 0.f : rw.back().first;
}

// S, Mc of one class for one day: Mc puts the covered share at `cover` in closed form, S is bisected
// until the covered mean (or 90th percentile) reaches `depth`.
void solve_class(const SClassSamples& c, float cover, float depth, float cap, SSolveScratch& s, float& S_out,
    float& Mc_out)
{
    S_out = Mc_out = 0.f;
    if (c.bins.empty() || cover <= 1e-4f || depth <= 1e-4f)
        return;
    if (c.p90)
        depth = std::min(depth, cap - 1e-4f);
    const auto at = [&](float S, float& Mc) {
        if (cover >= 0.9999f)
            Mc = 0.f;
        else
        {
            s.rw.clear();
            for (const SBin& b : c.bins)
                s.rw.emplace_back((S * b.a - c.eps) / b.m, b.w);
            Mc = std::max(0.f, weighted_quantile(s.rw, 1.f - cover));
        }
        s.rw.clear();
        double sum = 0.0, wsum = 0.0;
        for (const SBin& b : c.bins)
        {
            const float D = clampr(S * b.a - Mc * b.m, 0.f, cap);
            if (D <= c.eps)
                continue;
            if (c.p90)
                s.rw.emplace_back(D, b.w);
            sum += double(D) * b.w;
            wsum += b.w;
        }
        if (wsum <= 0.0)
            return 0.f;
        return c.p90 ? weighted_quantile(s.rw, 0.9f) : float(sum / wsum);
    };
    float lo = 1e-4f, hi = 50.f, Mc = 0.f;
    for (int it = 0; it < 28; ++it)
    {
        const float mid = std::sqrt(lo * hi);
        if (at(mid, Mc) < depth)
            lo = mid;
        else
            hi = mid;
    }
    at(hi, Mc);
    S_out = hi;
    Mc_out = Mc;
}
// ---- The bake -------------------------------------------------------------------------------------------

// All that a bake is made of, but level.details.
struct SBakeSource
{
    const CDB::MODEL& model;
    const CVoxelTerrain& terrain;
    SBakeParams P;
    xr_vector<u16> mtl; // the classes of the game's materials
    SGrid g;
    xr_vector<float> walk; // SSnowField::walk
    xr_vector<u8> links; // snow::Links
    std::span<const Fvector> trees; // the places of the tree visuals

    [[nodiscard]] u16 material(u32 index) const { return index < mtl.size() ? mtl[index] : u16(0); }
};
// What a bake says of itself in the log.
struct SBakeFigures
{
    u32 classes[da_snow_classes]{}; // the texels that receive snow
    u32 ground{}, parts{}, elevated{}; // texels of the ground the sky sees, its pieces, texels of what stands over it
    u32 overhangs{}, solid_objects{};
    u32 openings{};
};

SBakeSource bake_source(CObjectSpace& space, const CVoxelTerrain& terrain)
{
    SBakeSource source{.model = *space.GetStaticModel(), .terrain = terrain, .P = read_params()};
    source.mtl = material_classes(source.P);

    const Fbox& bb = space.GetBoundingVolume();
    SGrid& g = source.g;
    g.texel = source.P.texel;
    g.x0 = std::floor(bb.vMin.x);
    g.z0 = std::floor(bb.vMin.z);
    g.nx = clampr(iCeil((bb.vMax.x - g.x0) / g.texel) + 1, 1, int(max_dim));
    g.nz = clampr(iCeil((bb.vMax.z - g.z0) / g.texel) + 1, 1, int(max_dim));

    xr_vector<float>& walk = source.walk;
    walk.assign(g.size(), -flt_max);
    source.links.assign(g.size(), 0);
    if (ai().get_level_graph())
    {
        const CLevelGraph& graph = ai().level_graph();
        const u32 nodes = graph.header().vertex_count();
        const auto texel_of = [&g](const Fvector& p, int& x, int& z) {
            x = iFloor((p.x - g.x0) / g.texel);
            z = iFloor((p.z - g.z0) / g.texel);
            return g.has(x, z);
        };
        xr_vector<float> lowest(g.size(), flt_max);
        for (u32 v = 0; v < nodes; ++v)
        {
            const Fvector p = graph.vertex_position(v);
            int x, z;
            if (!texel_of(p, x, z))
                continue;
            const size_t i = g.at(x, z);
            walk[i] = std::max(walk[i], p.y);
            lowest[i] = std::min(lowest[i], p.y);
        }
        // The nodes of a texel within this of its highest, or of its lowest, stand on the same floor.
        constexpr float floor_of = 0.3f;
        for (u32 v = 0; v < nodes; ++v)
        {
            const Fvector p = graph.vertex_position(v);
            int x, z;
            if (!texel_of(p, x, z))
                continue;
            const size_t i = g.at(x, z);
            for (u32 side = 0; side < 4; ++side)
            {
                // (a link goes both ways: of the two nodes the first tells of it)
                const u32 to = graph.value(v, side);
                if (to <= v || !graph.valid_vertex_id(to))
                    continue;
                const Fvector q = graph.vertex_position(to);
                int qx, qz;
                if (!texel_of(q, qx, qz) || std::abs(qx - x) + std::abs(qz - z) != 1)
                    continue;
                const size_t j = g.at(qx, qz);
                u8& links = source.links[std::min(i, j)];
                if (p.y >= walk[i] - floor_of && q.y >= walk[j] - floor_of)
                    links |= qx != x ? snow::links_high_x : snow::links_high_z;
                if (p.y <= lowest[i] + floor_of && q.y <= lowest[j] + floor_of)
                    links |= qx != x ? snow::links_low_x : snow::links_low_z;
            }
        }
    }
    if (g_pGamePersistent)
        source.trees = env::services().level_trees;
    return source;
}

// The field without its place and `walk`, which are the source's. Without `slots` the voxel terrain says the ground.
SSnowField bake_snow(const SBakeSource& source, const SDetailSlots* slots, SBakeFigures& figures)
{
    const CDB::MODEL* model = &source.model;
    const CDB::TRI* tris = model->get_tris();
    const Fvector* verts = model->get_verts();
    const CVoxelTerrain& terrain = source.terrain;
    const SBakeParams& P = source.P;
    const SGrid& g = source.g;
    const xr_vector<float>& walk = source.walk;
    const auto mclass = [&](u32 idx) { return source.material(idx); };
    const size_t n = g.size();

    // ---- Collision raster: top, floors, walls, crowns, water sheets ------------------------------------
    xr_vector<float> top(n, none_y), top_ny(n, 0.f), wall(n, none_y), crown(n, none_y), water(n, none_y);
    xr_vector<float> floor(n, flt_max); // the lowest surface facing up
    xr_vector<Fvector2> top_slope(n, Fvector2{0.f, 0.f});
    xr_vector<u16> top_mtl(n, 0xffff), wall_mtl(n, 0xffff);
    const u32 tcount = u32(model->get_tris_count());
    const xr_vector<u8> drawn_water = env::drawn_water(*model);
    for (u32 t = 0; t < tcount; ++t)
    {
        const CDB::TRI& tri = tris[t];
        const Fvector& a = verts[tri.verts[0]];
        const Fvector& b = verts[tri.verts[1]];
        const Fvector& c = verts[tri.verts[2]];
        Fvector nrm;
        nrm.mknormal_non_normalized(a, b, c);
        const float len = nrm.magnitude();
        if (len < 1e-8f)
            continue;
        const float ny = nrm.y / len;
        const u16 mc = mclass(tri.face.material);
        const float ymax = std::max({a.y, b.y, c.y});
        if (mc & mc_crown)
        {
            raster_cover(g, a, b, c, [&](size_t i) { crown[i] = std::max(crown[i], ymax); });
            continue;
        }
        if (mc & mc_water)
        {
            if (drawn_water[t])
                raster_centres(g, a, b, c, [&](size_t i, float y) { water[i] = std::max(water[i], y); });
            continue;
        }
        if (mc & mc_skip)
            continue;
        if (_abs(ny) < P.wall_ny)
            raster_cover(g, a, b, c, [&](size_t i) {
                if (ymax > wall[i])
                {
                    wall[i] = ymax;
                    wall_mtl[i] = u16(tri.face.material);
                }
            });
        // Trunks and branches stand in the snow, they carry no snow surface (their walls still count).
        if (ny > 0.05f && !(mc & mc_trunk))
            raster_centres(g, a, b, c, [&](size_t i, float y) {
                floor[i] = std::min(floor[i], y);
                if (y > top[i])
                {
                    top[i] = y;
                    top_ny[i] = ny;
                    top_slope[i] = {-nrm.x / nrm.y, -nrm.z / nrm.y};
                    top_mtl[i] = u16(tri.face.material);
                }
            });
    }

    // The voxel terrain is one more surface under the static geometry: its height and slope at each texel's centre.
    if (terrain.Exists())
        parallel_rows(g.nz, [&](int z) {
            const float step = 0.5f * g.texel;
            for (int x = 0; x < g.nx; ++x)
            {
                const size_t i = g.at(x, z);
                const float px = g.cx(x), pz = g.cz(z);
                float y;
                if (!terrain.Height(px, pz, y))
                    continue;
                float l = y, r = y, d = y, u = y;
                terrain.Height(px - step, pz, l);
                terrain.Height(px + step, pz, r);
                terrain.Height(px, pz - step, d);
                terrain.Height(px, pz + step, u);
                const float gx = (r - l) / g.texel, gz = (u - d) / g.texel;
                const float ny = 1.f / _sqrt(1.f + gx * gx + gz * gz);
                const u16 material = terrain.TopMaterial(px, pz)->game_material;
                if (ny < P.wall_ny && y > wall[i])
                {
                    wall[i] = y;
                    wall_mtl[i] = material;
                }
                if (mclass(material) & mc_skip)
                    continue;
                floor[i] = std::min(floor[i], y);
                if (y > top[i])
                {
                    top[i] = y;
                    top_ny[i] = ny;
                    top_slope[i] = {gx, gz};
                    top_mtl[i] = material;
                }
            }
        });

    // The highest solid surface facing up anywhere in each texel, sampled at nine points of it, and where it was: what
    // the covers are told by (the centre alone missed a stump or a post narrower than the metre, and the window, finding
    // no cover there, laid the snow's base on its top and tore the snow round it).
    xr_vector<float> top_max(top);
    xr_vector<Fvector2> top_max_at(n);
    for (int z = 0; z < g.nz; ++z)
        for (int x = 0; x < g.nx; ++x)
            top_max_at[g.at(x, z)].set(g.cx(x), g.cz(z));
    {
        SGrid g3 = g;
        g3.texel = g.texel / 3.f;
        g3.nx = g.nx * 3;
        g3.nz = g.nz * 3;
        for (u32 t = 0; t < tcount; ++t)
        {
            const CDB::TRI& tri = tris[t];
            const u16 mc = mclass(tri.face.material);
            if (mc & (mc_crown | mc_water | mc_skip | mc_trunk))
                continue;
            const Fvector& a = verts[tri.verts[0]];
            const Fvector& b = verts[tri.verts[1]];
            const Fvector& c = verts[tri.verts[2]];
            Fvector nrm;
            nrm.mknormal_non_normalized(a, b, c);
            const float len = nrm.magnitude();
            if (len < 1e-8f || nrm.y / len <= 0.05f)
                continue;
            raster_centres(g3, a, b, c, [&](size_t k, float y) {
                const size_t sx = k % size_t(g3.nx), sz = k / size_t(g3.nx);
                const size_t i = g.at(int(sx / 3), int(sz / 3));
                if (y > top_max[i])
                {
                    top_max[i] = y;
                    top_max_at[i].set(g3.cx(int(sx)), g3.cz(int(sz)));
                }
            });
        }
    }

    // ---- Ground: the surface open country goes on over ------------------------------------------------
    xr_vector<Fvector2> described(n); // the span the level's description or its voxel terrain has for the ground
    parallel_rows(g.nz, [&](int z) {
        for (int x = 0; x < g.nx; ++x)
        {
            float lo, hi;
            Fvector2& span = described[g.at(x, z)];
            if (slots)
                span = slots->span(g.cx(x), g.cz(z), lo, hi) ? Fvector2{lo, hi} : Fvector2{1.f, 0.f};
            else
                span = terrain.Height(g.cx(x), g.cz(z), lo) ? Fvector2{lo, lo} : Fvector2{1.f, 0.f};
        }
    });
    snow::Ground found = snow::find_ground(g,
        {.top = top,
            .slope = top_slope,
            .high = top_max,
            .high_at = top_max_at,
            .floor = floor,
            .terrain = described,
            .walk = walk,
            .links = source.links},
        P.ground);
    const xr_vector<float> ground = std::move(found.height);
    figures.ground = found.texels;
    figures.parts = found.parts;
    figures.elevated = found.elevated;
    xr_release(described, top_slope, floor);

    // ---- Masks -----------------------------------------------------------------------------------------
    xr_vector<u8> is_ground(n, 0), recv(n, 0), is_water(n, 0);
    for (size_t i = 0; i < n; ++i)
    {
        const bool has_top = top[i] > none_y;
        is_ground[i] = has_top && _abs(top[i] - ground[i]) < P.ground_band;
        recv[i] = is_ground[i] && top_ny[i] > P.receiver_ny;
        // A water sheet over the solid top: the bed of a pond. A roof over an indoor pool is a roof.
        is_water[i] = water[i] > none_y && (!has_top || water[i] > top[i] + 0.02f);
    }
    xr_vector<float>().swap(water);

    // Canopy: passable crowns well above the ground, plus a disc round every tree visual.
    xr_vector<float> canopy(n, 0.f);
    for (size_t i = 0; i < n; ++i)
        if (crown[i] > none_y && crown[i] - ground[i] >= P.canopy_height)
            canopy[i] = 1.f;
    {
        // (half its weight at its radius, all of it near the trunk: the crown thins out toward its edge)
        const float inner = 0.5f * P.tree_disc_radius, outer = 1.5f * P.tree_disc_radius;
        const int r = std::max(iCeil(outer / g.texel), 1);
        for (const Fvector& t : source.trees)
        {
            const int cx = iFloor(g.fx(t.x) + 0.5f), cz = iFloor(g.fz(t.z) + 0.5f);
            for (int dz = -r; dz <= r; ++dz)
                for (int dx = -r; dx <= r; ++dx)
                {
                    const int x = cx + dx, z = cz + dz;
                    if (!g.has(x, z))
                        continue;
                    const float ax = g.cx(x) - t.x, az = g.cz(z) - t.z;
                    float& c = canopy[g.at(x, z)];
                    c = std::max(c, P.tree_disc_weight * (1.f - smooth_step(inner, outer, _sqrt(ax * ax + az * az))));
                }
        }
    }
    const xr_vector<float> T = round_blur(g, canopy, std::max(int(P.canopy_blur / g.texel) / 2, 1));
    xr_vector<float>().swap(canopy);

    // Roads: paved collision at ground level, without the railway ballast; wide paved yards apart.
    xr_vector<u8> road(n, 0), road_line(n, 0);
    {
        xr_vector<u8> rail(n, 0);
        for (size_t i = 0; i < n; ++i)
            rail[i] = top_mtl[i] != 0xffff && (mclass(top_mtl[i]) & mc_rail);
        const xr_vector<float> rail_d = distance_to(g, rail);
        for (size_t i = 0; i < n; ++i)
        {
            const u16 mc = top_mtl[i] != 0xffff ? mclass(top_mtl[i]) : u16(0);
            road[i] = is_ground[i] && (mc & mc_road) && !((mc & mc_ballast) && rail_d[i] <= P.rail_dilation);
        }
        // A yard, a plaza, an apron: wherever a disc of wide_paved fits inside the paving.
        xr_vector<u8> off_road(n);
        for (size_t i = 0; i < n; ++i)
            off_road[i] = !road[i];
        const xr_vector<float> inside = distance_to(g, off_road);
        const float half = 0.5f * P.wide_paved;
        xr_vector<u8> centre(n, 0);
        for (size_t i = 0; i < n; ++i)
            centre[i] = road[i] && inside[i] >= half;
        const xr_vector<float> to_centre = distance_to(g, centre);
        for (size_t i = 0; i < n; ++i)
            road_line[i] = road[i] && to_centre[i] > half;
    }

    // ---- Drifts: lee, windward toe, hollows, yards ------------------------------------------------------
    xr_vector<float> lee(n, 0.f), toe(n, 0.f), solid(n, 0.f), ob(n, 0.f);
    {
        for (size_t i = 0; i < n; ++i)
        {
            float h = 0.f;
            if (top[i] > none_y)
                h = std::max(h, top[i] - ground[i]);
            if (wall[i] > none_y)
                h = std::max(h, wall[i] - ground[i]);
            const bool trunk = (top_mtl[i] != 0xffff && (mclass(top_mtl[i]) & mc_trunk)) ||
                (wall_mtl[i] != 0xffff && (mclass(wall_mtl[i]) & mc_trunk));
            solid[i] = trunk ? 0.f : clampr(h, 0.f, 50.f);
        }
        // Posts and tiny props make no drift worth the name.
        xr_vector<u8> blob(n);
        for (size_t i = 0; i < n; ++i)
            blob[i] = solid[i] >= P.obstacle;
        filter_components(g, blob, P.blob_area / (g.texel * g.texel), true);
        for (size_t i = 0; i < n; ++i)
            if (solid[i] >= P.obstacle && !blob[i])
                solid[i] = 0.f;
        // Forest edges: connected crown cover large enough to act as a wall (a lone tree is porous).
        xr_vector<u8> forest(n);
        for (size_t i = 0; i < n; ++i)
            forest[i] = crown[i] > none_y && crown[i] - ground[i] >= P.canopy_height;
        filter_components(g, forest, P.forest_area / (g.texel * g.texel), true);
        for (size_t i = 0; i < n; ++i)
            ob[i] = std::max(solid[i], forest[i] ? clampr(crown[i] - ground[i], 0.f, 50.f) : 0.f);

        // Wind the drifts build in: from wind_from (compass degrees, 0 = from +z) and the two headings
        // wind_spread either side, which count wind_side_weight.
        struct SDir
        {
            float x, z, w;
        };
        SDir dirs[8];
        for (u32 k = 0; k < P.wind_dirs; ++k)
        {
            const float from = deg2rad(P.wind_from[k]);
            dirs[k] = {-_sin(from), -_cos(from), P.wind_weight[k]};
        }
        const int reach = std::max(iCeil(P.lee_reach / g.texel), 1);
        const float span = std::max(P.lee_end - P.lee_flat, 0.01f);
        parallel_rows(g.nz, [&](int z) {
            for (int x = 0; x < g.nx; ++x)
            {
                float l = 0.f, t = 0.f;
                for (u32 k = 0; k < P.wind_dirs; ++k)
                    for (int s = 1; s <= reach; ++s)
                    {
                        const float dist = float(s) * g.texel;
                        const SDir& d = dirs[k];
                        // The obstacle `dist` upwind of this texel.
                        const int ux = iFloor(float(x) - d.x * float(s) + 0.5f), uz = iFloor(float(z) - d.z * float(s) + 0.5f);
                        if (ux >= 0 && uz >= 0 && ux < g.nx && uz < g.nz)
                        {
                            const float up = ob[g.at(ux, uz)];
                            if (up >= P.obstacle)
                            {
                                const float h = std::min(up, P.lee_cap);
                                const float ratio = dist / std::max(h, 1e-3f);
                                l = std::max(l, d.w * clampr((P.lee_end - ratio) / span, 0.f, 1.f));
                            }
                        }
                        // A solid obstacle just downwind: the windward toe in front of it.
                        const int wx = iFloor(float(x) + d.x * float(s) + 0.5f), wz = iFloor(float(z) + d.z * float(s) + 0.5f);
                        if (wx >= 0 && wz >= 0 && wx < g.nx && wz < g.nz)
                        {
                            const float dn = solid[g.at(wx, wz)];
                            if (dn >= P.obstacle && dist <= P.toe_reach * std::min(dn, P.lee_cap))
                                t = std::max(t, P.toe_weight * d.w);
                        }
                    }
                const size_t i = g.at(x, z);
                // Crowns calm the drifting snow under them by their density: a lone tree a little, a wood
                // all of it. (Cut off at one T, the drift behind a fence ended along the crown's contour in a
                // 15 cm step: under every yard tree a flat sheet in a hard outline.)
                lee[i] = l * (1.f - smooth_step(P.canopy_lee_cut, 1.f, T[i]));
                toe[i] = t;
            }
        });
    }
    xr_vector<float>().swap(crown);

    // Hollows: ground lower than its neighbourhood mean.
    xr_vector<float> H(n);
    for (size_t i = 0; i < n; ++i)
        H[i] = recv[i] ? top[i] : ground[i];
    xr_vector<float> hollow(n, 0.f);
    {
        const xr_vector<float> hb = box_blur(g, H, std::max(int(P.hollow_blur / g.texel) / 2, 1));
        for (size_t i = 0; i < n; ++i)
            hollow[i] = clampr((hb[i] - H[i] - P.hollow_lo) / P.hollow_range, 0.f, 1.f);
    }

    // Yards: near buildings, and along fences.
    xr_vector<float> yard(n, 0.f);
    {
        xr_vector<u8> bld(n);
        for (size_t i = 0; i < n; ++i)
            bld[i] = top[i] > none_y && top[i] - ground[i] >= P.building_height &&
                !(top_mtl[i] != 0xffff && (mclass(top_mtl[i]) & mc_trunk));
        filter_components(g, bld, P.building_area / (g.texel * g.texel), true);
        const xr_vector<float> db = distance_to(g, bld);
        xr_vector<u8> fence(n);
        for (size_t i = 0; i < n; ++i)
            fence[i] = wall[i] > none_y && wall_mtl[i] != 0xffff && (mclass(wall_mtl[i]) & mc_fence) &&
                wall[i] - ground[i] >= P.fence_height;
        const xr_vector<float> df = distance_to(g, fence);
        for (size_t i = 0; i < n; ++i)
        {
            const float yb = (db[i] > 0.f && db[i] <= P.yard_reach) ? P.yard_weight * std::exp(-db[i] / P.yard_decay) : 0.f;
            const float yf = df[i] <= P.fence_reach ? P.fence_weight : 0.f;
            yard[i] = std::max(yb, yf);
        }
    }
    xr_vector<float>().swap(wall);

    xr_vector<float> neglect(n, 0.f);
    for (size_t i = 0; i < n; ++i)
    {
        const bool soil = is_ground[i] && top_mtl[i] != 0xffff && (mclass(top_mtl[i]) & mc_soil);
        if (soil && !road[i])
            neglect[i] = std::max({lee[i], toe[i], hollow[i], yard[i]});
    }
    xr_vector<float>().swap(toe);
    xr_vector<float>().swap(hollow);
    xr_vector<float>().swap(yard);

    // ---- Classes: road over drift over trees over open; water carries none ----------------------------
    constexpr u8 cls_none = 255;
    xr_vector<u8> cls(n, da_snow_open);
    // How much of an open or a wooded texel is under trees: over a band of T, so that the crowns have no outline.
    xr_vector<float> wooded(n, 0.f);
    for (size_t i = 0; i < n; ++i)
    {
        if (recv[i])
            wooded[i] = smooth_step(P.canopy_class - P.canopy_soft, P.canopy_class + P.canopy_soft, T[i]);
        if (is_water[i])
            cls[i] = cls_none;
        else if (recv[i])
        {
            if (road_line[i])
                cls[i] = da_snow_road;
            else if (neglect[i] >= P.drift_class)
                cls[i] = da_snow_drift;
            else if (T[i] >= P.canopy_class)
                cls[i] = da_snow_trees;
        }
        if (cls[i] != cls_none && recv[i])
            ++figures.classes[cls[i]];
    }

    SSnowField field;
    field.top.resize(n);
    field.solid.resize(n);
    for (size_t i = 0; i < n; ++i)
    {
        field.solid[i] = top[i] > none_y ? 1 : 0;
        field.top[i] = top[i] > none_y ? top[i] : ground[i];
    }
    // A cover's kind, along a ray down from over its top: the top entered, the next solid face met either leaves the
    // solid (faces down) or is a floor (faces up). A slab left well over the ground under it (a roof's or a deck's
    // underside, a ceiling) or a floor more than 1.2 m under a roof of one sheet with nothing between is an overhang;
    // a solid left at the ground (a block's, a car's bottom) or a low object of one surface (a stump) is solid.
    // And the floor under it at about the ground's height, where there is one: the ground itself, going on in there.
    const auto cover_at = [&](CDB::COLLIDER& xrc, float x, float z, float y_top, float y_ground) {
        const float y0 = y_top + 0.1f, y1 = y_ground - 0.7f;
        xrc.ray_query(0, model, Fvector{x, y0, z}, Fvector{0.f, -1.f, 0.f}, y0 - y1);
        struct Hit
        {
            float y, ny;
        };
        Hit hits[64];
        u32 k = 0;
        for (size_t r = 0; r < xrc.r_count() && k < std::size(hits); ++r)
        {
            const CDB::RESULT& res = xrc.r_begin()[r];
            const CDB::TRI& tri = tris[res.id];
            if (mclass(tri.face.material) & mc_skip)
                continue;
            Fvector nrm;
            nrm.mknormal_non_normalized(verts[tri.verts[0]], verts[tri.verts[1]], verts[tri.verts[2]]);
            const float len = nrm.magnitude();
            // (the walls along the ray say nothing)
            if (len < 1e-8f || _abs(nrm.y / len) < 0.3f)
                continue;
            hits[k++] = {y0 - res.range, nrm.y / len};
        }
        std::sort(hits, hits + k, [](const Hit& a, const Hit& b) { return a.y > b.y; });
        const auto overhangs = [&] {
            u32 i = 0;
            while (i < k && hits[i].ny < 0.f)
                ++i;
            if (i >= k)
                return false;
            if (i + 1 >= k)
                return hits[i].y - y_ground > 1.2f;
            const Hit& next = hits[i + 1];
            if (next.ny > 0.f)
                return hits[i].y - next.y > 1.2f;
            float below = y_ground;
            for (u32 j = i + 2; j < k; ++j)
                if (hits[j].ny > 0.f)
                {
                    below = hits[j].y;
                    break;
                }
            // (a vehicle's or a cart's body under 1.5 m: no roof - the wind fills the snow in under it, bare it read as
            // a pit round its wheels)
            return next.y - below > 1.5f;
        };
        const Hit* const floor_hit =
            std::find_if(hits, hits + k, [&](const Hit& h) { return h.ny > 0.f && h.y <= y_ground + 0.1f; });
        const bool level = floor_hit != hits + k && floor_hit->y >= y_ground - 0.6f;
        return std::pair{overhangs(), level ? floor_hit->y : y_ground};
    };
    // The covers: what stands over the ground (SnowGround.h) and no node of the 3 x 3 texels round it walks on (a deck's
    // own nodes stop short of its edge), an overhang or a solid object; the shelter, the overhangs eroded by a texel.
    field.cover.assign(n, 0);
    xr_vector<float> under(ground);
    parallel_rows(g.nz, [&](int z) {
        CDB::COLLIDER xrc;
        for (int x = 0; x < g.nx; ++x)
        {
            const size_t i = g.at(x, z);
            if (!found.stands[i])
                continue;
            const float tm = top_max[i];
            bool walked = false;
            for (int dz = -1; dz <= 1 && !walked; ++dz)
                for (int dx = -1; dx <= 1 && !walked; ++dx)
                {
                    const int sx = x + dx, sz = z + dz;
                    walked = sx >= 0 && sz >= 0 && sx < g.nx && sz < g.nz && da_snow_walkable(tm, walk[g.at(sx, sz)]) &&
                        da_snow_deck_node(walk[g.at(sx, sz)], ground[g.at(sx, sz)]);
                }
            if (walked)
                continue;
            const auto [overhang, level] = cover_at(xrc, g.cx(x), g.cz(z), tm, ground[i]);
            field.cover[i] = overhang ? 2 : 1;
            if (ground[i] < top[i])
                under[i] = level;
        }
    });
    field.ground = std::move(under);
    // An overhang is a roof over open space, broad enough to keep the snow off: a cover's connected texels with fewer
    // than five of overhang are a solid object (a tall stump or a post open at its bottom read as a sheet over a floor
    // more than 1.2 m under it, and sheltered a bare pit round itself).
    {
        constexpr u32 overhang_min = 5;
        xr_vector<u8> seen(n, 0);
        xr_vector<size_t> part, stack;
        for (size_t s = 0; s < n; ++s)
        {
            if (seen[s] || !field.cover[s])
                continue;
            part.clear();
            stack.assign(1, s);
            seen[s] = 1;
            u32 over = 0;
            while (!stack.empty())
            {
                const size_t i = stack.back();
                stack.pop_back();
                part.push_back(i);
                over += field.cover[i] == 2 ? 1u : 0u;
                const int x = int(i % size_t(g.nx)), z = int(i / size_t(g.nx));
                for (const auto [dx, dz] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}})
                {
                    const int sx = x + dx, sz = z + dz;
                    if (sx < 0 || sz < 0 || sx >= g.nx || sz >= g.nz)
                        continue;
                    const size_t j = g.at(sx, sz);
                    if (!seen[j] && field.cover[j])
                    {
                        seen[j] = 1;
                        stack.push_back(j);
                    }
                }
            }
            if (over < overhang_min)
                for (const size_t i : part)
                    field.cover[i] = std::min<u8>(field.cover[i], 1);
        }
    }
    field.shelter.assign(n, 0);
    parallel_rows(g.nz, [&](int z) {
        if (z == 0 || z + 1 >= g.nz)
            return;
        for (int x = 1; x + 1 < g.nx; ++x)
        {
            bool all = true;
            for (int dz = -1; dz <= 1 && all; ++dz)
                for (int dx = -1; dx <= 1 && all; ++dx)
                    all = field.cover[g.at(x + dx, z + dz)] == 2;
            field.shelter[g.at(x, z)] = all ? 255 : 0;
        }
    });
    for (const u8 c : field.cover)
    {
        figures.overhangs += c == 2 ? 1u : 0u;
        figures.solid_objects += c == 1 ? 1u : 0u;
    }

    // ---- Entrances: the snow trodden down before doorways, gates and low windows ------------------------
    {
        xr_vector<u8> roofed(n, 0);
        xr_vector<float> base(n, none_y);
        for (size_t i = 0; i < n; ++i)
        {
            if (!field.solid[i])
                continue;
            base[i] = field.cover[i] ? field.ground[i] : field.top[i];
            // (a flat roof the AI walks on is no cover, and has a house under it all the same)
            roofed[i] = field.cover[i] == 2 || (!field.cover[i] && field.top[i] - field.ground[i] > 1.5f);
        }
        xr_vector<snow::Front> fronts = snow::find_fronts(g, base, roofed);
        const auto stops = [](const void* context, u32 material) {
            return !(static_cast<const SBakeSource*>(context)->material(material) & (mc_skip | mc_clear));
        };
        xr_parallel_for("snow: bake", TaskRange<size_t>(0, fronts.size()), [&](const TaskRange<size_t>& r) {
            for (size_t f = r.begin(); f != r.end(); ++f)
            {
                snow::Front& front = fronts[f];
                const Fvector direction = front.direction();
                for (u32 place = 0; place < snow::Front::places; ++place)
                    for (u32 height = 0; height < snow::Front::heights.size(); ++height)
                    {
                        CDB::RAY_HIT hit;
                        front.free[place][height] = CDB::ray_nearest(0, *model, front.from(g, place, height), direction,
                            snow::Front::reach, stops, &source, hit) ? hit.range : snow::Front::reach;
                    }
            }
        });
        const snow::Openings openings = snow::find_openings(g, fronts, roofed, source.links, P.openings);
        figures.openings = openings.count;
        field.clear = snow::clear_before(g, openings.samples, P.openings);
    }

    // Soft weights: the classes over the class_blur neighbourhood, normalised; water stays at zero.
    field.weights.assign(n, 0);
    const int blur_r = std::max(int(P.class_blur / g.texel) / 2, 0);
    parallel_rows(g.nz, [&](int z) {
        for (int x = 0; x < g.nx; ++x)
        {
            const size_t i = g.at(x, z);
            if (cls[i] == cls_none)
                continue;
            float w[da_snow_classes]{};
            float sum = 0.f;
            for (int dz = -blur_r; dz <= blur_r; ++dz)
                for (int dx = -blur_r; dx <= blur_r; ++dx)
                {
                    const int xx = x + dx, zz = z + dz;
                    if (xx < 0 || zz < 0 || xx >= g.nx || zz >= g.nz)
                        continue;
                    const size_t j = g.at(xx, zz);
                    const u8 c = cls[j];
                    if (c == cls_none)
                        continue;
                    if (c == da_snow_open || c == da_snow_trees)
                    {
                        w[da_snow_open] += 1.f - wooded[j];
                        w[da_snow_trees] += wooded[j];
                    }
                    else
                        w[c] += 1.f;
                    sum += 1.f;
                }
            // Rounded to bytes that sum to exactly 255; the dominant class takes the rounding.
            int q[da_snow_classes], acc = 0;
            u32 big = 0;
            for (u32 c = 0; c < da_snow_classes; ++c)
            {
                q[c] = iFloor(w[c] / sum * 255.f + 0.5f);
                acc += q[c];
                if (w[c] > w[big])
                    big = c;
            }
            q[big] += 255 - acc;
            u32 packed = 0;
            for (u32 c = 0; c < da_snow_classes; ++c)
                packed |= u32(clampr(q[c], 0, 255)) << (8 * c);
            field.weights[i] = packed;
        }
    });

    // ---- Accumulation, melt, noise ----------------------------------------------------------------------
    field.factors.assign(n, 0);
    {
        const xr_vector<float> lap_blur = box_blur(g, H, std::max(int(P.depression_blur / g.texel) / 2, 1));
        // Ground aspect from a smoothed height (~2 m), for the noon sun of a winter day from the south.
        const xr_vector<float> hs = box_blur(g, box_blur(g, H, 2), 2);
        const float se = deg2rad(P.sun_elevation);
        const Fvector sun{0.f, _sin(se), -_cos(se)};
        xr_vector<float> noise(n);
        float noise_max = 1e-6f;
        for (int z = 0; z < g.nz; ++z)
            for (int x = 0; x < g.nx; ++x)
            {
                const float wx = g.cx(x), wz = g.cz(z);
                float v = 0.f;
                for (u32 o = 0; o < P.noise_octaves; ++o)
                {
                    const float inv = 1.f / std::max(P.noise_len[o], 0.1f);
                    v += P.noise_weight[o] * value_noise2(wx * inv, wz * inv, 0x51A7E5u + 0x9E3779B9u * o);
                }
                noise[g.at(x, z)] = v;
                noise_max = std::max(noise_max, _abs(v));
            }
        parallel_rows(g.nz, [&](int z) {
            for (int x = 0; x < g.nx; ++x)
            {
                const size_t i = g.at(x, z);
                const float dep = clampr(1.f + P.depression_gain * (lap_blur[i] - H[i]), P.depression_min, P.depression_max);
                const float drift = clampr(1.f + P.lee_gain * lee[i], P.drift_min, P.drift_max);
                float ny = top_ny[i];
                const float gx = (hs[g.at(std::min(x + 1, g.nx - 1), z)] - hs[g.at(std::max(x - 1, 0), z)]) / (2.f * g.texel);
                const float gz = (hs[g.at(x, std::min(z + 1, g.nz - 1))] - hs[g.at(x, std::max(z - 1, 0))]) / (2.f * g.texel);
                Fvector nrm{-gx, 1.f, -gz};
                nrm.normalize();
                if (top[i] <= none_y)
                    ny = nrm.y;
                const float slope = clampr((ny - P.slope_lo) / (P.slope_hi - P.slope_lo), 0.f, 1.f);
                const float can = 1.f - P.canopy_snow * T[i];
                const float A = clampr(slope * drift * dep * can, 0.f, 2.f);
                // The well round a trunk rises and falls smoothly across its band: a step in M cut a ring of
                // bare ground into a thin snow in hard outlines.
                const float wt = clampr((T[i] - P.well_lo) / std::max(P.well_hi - P.well_lo, 1e-3f), 0.f, 1.f);
                const float well = _sqr(1.f - _sqr(2.f * wt - 1.f));
                const float M = clampr(1.f + P.melt_sun * nrm.dotproduct(sun) + P.melt_treewell * well -
                        P.melt_lee * clampr(lee[i], 0.f, 1.f) - P.melt_road * (road[i] ? 1.f : 0.f),
                    P.floor_m, 2.f);
                const float nn = clampr(noise[i] / noise_max, -1.f, 1.f);
                const auto q = [](float v) { return u32(clampr(iFloor(v * 255.f + 0.5f), 0, 255)); };
                field.factors[i] = q(A * 0.5f) | (q(M * 0.5f) << 8) | (q(nn * 0.5f + 0.5f) << 16) |
                    (q(clampr(neglect[i], 0.f, 1.f)) << 24);
            }
        });
    }

    // ---- The season LUT: per class and day, S_c and Mc_c that hit this level's keys --------------------
    // Calibrated on the hard classes of the ground receivers that can hold snow at all, from the very
    // quantised factors the renderer will read.
    xr_vector<Fvector2> am[da_snow_classes];
    for (size_t i = 0; i < n; ++i)
    {
        const u8 c = cls[i];
        if (c == cls_none || !recv[i])
            continue;
        const u32 f = field.factors[i];
        const float A = float(f & 0xff) * (2.f / 255.f);
        const float M = float((f >> 8) & 0xff) * (2.f / 255.f);
        const float nq = float((f >> 16) & 0xff) * (2.f / 255.f) - 1.f;
        const float Nq = float(f >> 24) * (1.f / 255.f);
        // Texels too steep to hold snow (A = 0) are not part of any class's cover.
        if (A <= 0.f)
            continue;
        float a, m;
        switch (c)
        {
        case da_snow_road:
            a = 1.f + 0.15f * nq;
            m = 1.f;
            break;
        case da_snow_drift:
            a = (1.f + 0.35f * nq) * (0.5f + Nq);
            m = 1.f - 0.3f * Nq;
            break;
        default:
            a = A * (1.f + 0.35f * nq);
            m = M;
            break;
        }
        am[c].push_back({std::max(a, P.floor_a), clampr(m, P.floor_m, 2.f)});
    }
    SClassSamples samples[da_snow_classes];
    for (u32 c = 0; c < da_snow_classes; ++c)
    {
        samples[c] = make_bins(am[c], c == da_snow_drift, P.lut_bins, P.cover_eps);
        xr_vector<Fvector2>().swap(am[c]);
    }

    const SSnowTargets& targets = da_snow_targets();
    field.lut_S.assign(365, Fvector4().set(0.f, 0.f, 0.f, 0.f));
    field.lut_Mc.assign(365, Fvector4().set(0.f, 0.f, 0.f, 0.f));
    xr_parallel_for("snow: bake", TaskRange<size_t>(0, 365, 8), [&](const TaskRange<size_t>& r) {
        SSolveScratch scratch;
        for (int day = int(r.begin()); day != int(r.end()); ++day)
        {
            float S[da_snow_classes], Mc[da_snow_classes];
            for (u32 c = 0; c < da_snow_classes; ++c)
                solve_class(samples[c], targets.cover_at(c, float(day)), targets.depth_at(c, float(day)), targets.cap,
                    scratch, S[c], Mc[c]);
            field.lut_S[day].set(S[0], S[1], S[2], S[3]);
            field.lut_Mc[day].set(Mc[0], Mc[1], Mc[2], Mc[3]);
        }
    });
    return field;
}

// ---- The store of cooked data ----------------------------------------------------------------------------

Assets::Recipe snow_recipe(const SBakeSource& source)
{
    Assets::Recipe recipe("snow", snow_bake_version);
    const auto add_all = [&recipe](const auto& values) {
        recipe.add_bytes(std::data(values), std::size(values) * sizeof(*std::data(values)));
    };
    const SBakeNumbers& numbers = source.P;
    recipe.add_bytes(&numbers, sizeof(numbers));
    add_all(source.mtl);
    for (const float corner : {source.g.x0, source.g.z0})
        recipe.add(corner);
    for (const int side : {source.g.nx, source.g.nz})
        recipe.add(side);
    add_all(std::span(source.model.get_tris(), source.model.get_tris_count()));
    add_all(std::span(source.model.get_verts(), source.model.get_verts_count()));
    string_path details;
    FS.update_path(details, "$level$", "level.details");
    recipe.add_file(details);
    add_all(source.walk);
    add_all(source.links);
    add_all(source.trees);
    const SSnowTargets& targets = da_snow_targets();
    recipe.add(targets.cap);
    for (u32 c = 0; c < da_snow_classes; ++c)
        for (int day = 0; day < 365; ++day)
        {
            recipe.add(targets.cover_at(c, float(day)));
            recipe.add(targets.depth_at(c, float(day)));
        }
    return recipe;
}

// The parts of a piece after the figures.
void cooked_snow(auto& field, const auto& part)
{
    part(field.ground);
    part(field.top);
    part(field.solid);
    part(field.cover);
    part(field.shelter);
    part(field.clear);
    part(field.weights);
    part(field.factors);
    part(field.lut_S);
    part(field.lut_Mc);
}

bool take_cooked_snow(const Assets::Recipe& recipe, SSnowField& field, SBakeFigures& figures)
{
    const Assets::Cooked piece = Assets::cooked().find(recipe);
    const SBakeFigures* known = piece.one<SBakeFigures>(0);
    if (!known)
        return false;
    figures = *known;
    size_t index = 0;
    cooked_snow(field, [&](auto& values) {
        const auto from = piece.all<typename std::remove_reference_t<decltype(values)>::value_type>(++index);
        values.assign(from.begin(), from.end());
    });
    return true;
}

// The field of the level is written into the store beside the game, unless the level ends before.
class KeepSnow final : public Assets::Work
{
public:
    KeepSnow(const Assets::Recipe& recipe, const SBakeFigures& figures)
        : m_recipe(recipe), m_figures(figures), m_stamp(da_snow_field_stamp())
    {
    }
    void load() override
    {
        if (!da_snow_field_read_begin(m_stamp))
            return;
        xr_vector<Platform::Bytes> parts{Platform::bytes_of(&m_figures, sizeof(m_figures))};
        cooked_snow(*da_snow_field(), [&](const auto& values) { parts.push_back(Platform::bytes_of(values)); });
        Assets::cooked().keep(m_recipe, parts);
        da_snow_field_read_end();
    }

private:
    Assets::Recipe m_recipe;
    SBakeFigures m_figures;
    u32 m_stamp;
};

void report_snow(pcstr level, const SSnowField& field, const SBakeFigures& figures, float ms, bool cooked)
{
    Msg("* [snow] ground: %u texels in %u parts, %u stand over it", figures.ground, figures.parts, figures.elevated);
    Msg("* [snow] covers: %u texels of overhangs, %u of solid objects, %u openings kept clear", figures.overhangs,
        figures.solid_objects, figures.openings);
    const u32* classes = figures.classes;
    const u32 receivers = classes[0] + classes[1] + classes[2] + classes[3];
    const float inv_r = receivers ? 1.f / float(receivers) : 0.f;
    Msg("* [snow] %s: %u x %u texels of %.1f m, classes open %.3f trees %.3f road %.3f drift %.3f, %.0f ms%s", level,
        field.dim_x, field.dim_z, field.texel, classes[0] * inv_r, classes[1] * inv_r, classes[2] * inv_r,
        classes[3] * inv_r, ms, cooked ? " out of the store" : "");
    static constexpr pcstr months[12] = {"jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"};
    for (int m = 0; m < 12; ++m)
    {
        // The 15th of the month (0-based day of the year of a 365-day year).
        static constexpr int key_day[12] = {14, 45, 73, 104, 134, 165, 195, 226, 257, 287, 318, 348};
        const Fvector4& S = field.lut_S[key_day[m]];
        const Fvector4& Mc = field.lut_Mc[key_day[m]];
        if (S.x + S.y + S.z + S.w > 0.f)
            Msg("* [snow]   15 %s: S %.3f %.3f %.3f %.3f, Mc %.3f %.3f %.3f %.3f", months[m], S.x, S.y, S.z, S.w, Mc.x,
                Mc.y, Mc.z, Mc.w);
    }
}
} // namespace

void da_snow_bake_level()
{
    // A new level: nothing of the old one's deformer memory survives.
    da_snow_deform_reset();

    //  The world the renderer draws: a level of the game, or the level under the main menu.
    IGame_Level* world = g_pWorld;
    if (!world)
        return;
    CTimer timer;
    timer.Start();

    CObjectSpace& space = world->ObjectSpace;
    const CDB::MODEL* model = space.GetStaticModel();
    const CVoxelTerrain& terrain = voxel_terrain(*world);
    if (!model || !model->get_tris() || !model->get_verts() || !(model->get_tris_count() || terrain.Exists()))
        return;

    // Underground and interior levels carry no level.details: no snow there. A level that stands on a voxel terrain
    // is out in the open whatever it carries, and its terrain is the ground the slots would say.
    const auto no_snow = [world] { Msg("* [snow] %s: no level.details - no snow on this level", world->name().c_str()); };
    if (!terrain.Exists() && !FS.exist("$level$", "level.details"))
    {
        no_snow();
        return;
    }

    SBakeSource source = bake_source(space, terrain);
    SSnowField field;
    SBakeFigures figures;
    // (A voxel terrain is as the save dug it: a bake of it is seldom asked for twice.)
    std::optional<Assets::Recipe> recipe;
    if (!terrain.Exists())
        recipe = snow_recipe(source);
    const bool cooked = recipe && take_cooked_snow(*recipe, field, figures);
    if (!cooked)
    {
        SDetailSlots details;
        const bool slots = details.open();
        if (slots || terrain.Exists())
            field = bake_snow(source, slots ? &details : nullptr, figures);
        details.close();
        if (field.ground.empty())
        {
            no_snow();
            return;
        }
    }
    field.dim_x = u32(source.g.nx);
    field.dim_z = u32(source.g.nz);
    field.origin.set(source.g.x0, source.g.z0);
    field.texel = source.g.texel;
    field.walk = std::move(source.walk);
    report_snow(world->name().c_str(), field, figures, timer.GetElapsed_sec() * 1000.f, cooked);
    da_snow_field_set(std::move(field));
    if (recipe && !cooked && da_snow_field())
        Assets::lane().add(std::make_unique<KeepSnow>(*recipe, figures), {.priority = Assets::Priority::Derived, .of_level = true});
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The upgraded level trees (docs/dead-air/TREES.md): the trees' population of the vegetation core (da_veg.cpp).
//
// Level load: the species, communities, kinds and policy of dead_air_x64_trees.ltx; every stock tree the core's census
// keyed (an FLOD of tree parts) whose kind the data names a TREE or a YOUNG tree becomes a placement on its exact stock
// transform, its species the kind's or one of its community's (a habitat's tree the level's own community's); one
// template per kind, species and tilt bucket - the species' grown tree (gamedata/meshes/da/trees/<model>.dtgr) nearest
// the stock model in height and crown, fitted to its crown and trunk - is made on the task pool by generate_grown (or read back from the disk cache), packed into the trees' element, axis and aux buffers; the
// stock FLOD leaves its hierarchy whole, its parts staying alive as wind roots and ray tracing stand-ins. Per frame a tree
// in the view takes its tiers by the on-screen size of its species' leaf - hulls, quads, spray cards, clusters, blobs,
// then its own stock billboard from the module's atlas -, each sun cascade its own tier, the rain map its crown, the
// shadowed local lights near the camera its main wood and clusters; its record carries its stock root's oscillator as
// the trunk's sway.

#include "stdafx.h"
#include "da_trees.h"
#include "da_trees_bake.h"
#include "da_veg.h"
#include "da_veg_internal.h"
#include "da_shrub_gen.h"
#include "da_st9.h"
#include "da_grass_data.h"
#include "da_temporal.h"
#include "FTreeVisual.h"
#include "FHierrarhyVisual.h"
#include "FLOD.h"
#include "xrRender_console.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/Environment.h"
#include "xrCDB/xr_area.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrCore/Threading/ParallelFor.hpp"
#include "xrCommon/xr_unordered_map.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"

// The wind field's maths, shared with the vertex shaders (one file, two compilers).
#include "../../../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/da_wind_core.h"

#include <bit>
#include <cstdio>
#include <map>
#include <numeric>
#include <queue>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace xray::render::RENDER_NAMESPACE
{
namespace
{
using namespace da_veg;

constexpr u32 kCommunities = 64;
// The generator's version in the disk cache's names: a template another one grew is grown again.
constexpr u32 kGenVer = 45;
// The trees' leaf elements over a level's templates at most (with their wood and far tiers some 400 MB of buffers),
// shared out among them.
constexpr double kLeafBudget = 9.0e6;
// A grown tree fitted to a stock model of another height: scaled by their heights' ratio within these.
constexpr float kFitScale[2] = {0.6f, 1.4f};
// A SpeedTree model's levels of detail by the tree's height on the render (px): its finest from kStPx of the preset on,
// each next one from kStStep of the one before; the last on to the trees' far distance. At most kStLevels a model.
constexpr float kStPx[5] = {950.f, 820.f, 700.f, 600.f, 520.f};
constexpr float kStStep = 0.45f;
constexpr u32 kStLevels = 8;
// A SpeedTree model's foliage is the file's finest level on every level of its wood, thinned tree by tree by the size
// of a leaf on the render: while a leaf is kStLeafPx long and longer the tree wears every leaf as the file has it; past
// that the first leaves by their rank stay, each grown about its middle by s = (kStLeafPx over the leaf's length in
// px) ^ kStLeafThin, and 1 / s^2 of them, so the foliage's area stays and no leaf on the screen is ever much larger
// than a leaf near the eye. A tree's place in that is z (item_word): its height on the render under kStZTop levels
// over the finest one's threshold, in the logarithm, 1 at the last level's end.
// The last leaves a tree wears shrink into their middles over kStThinEdge of the leaves it wears whole
// (r3\da_tree_mesh_leaf_vs.h TREE_MESH_THIN_EDGE).
constexpr float kStLeafPx = 11.f;
constexpr float kStLeafThin = 1.f;
constexpr float kStThinEdge = 0.2f;
constexpr u32 kStZTop = 2;
// A level's trees are drawn in kStParts parts by their z, each part the leaves its nearest tree wears: the vertex
// shader drops the rest of a farther tree's, and a level in one part ran it for twice the leaves it kept.
constexpr u32 kStParts = 4;
// A part whose nearest tree's leaf is under kStTriPx long on the render draws each leaf as one triangle over its
// texture's square (three vertices a leaf for four: the foliage's cost is its vertices), the pixel shader cutting what
// reaches past the square.
constexpr float kStTriPx = 16.f;
// The billboards' atlas: its width and its cell (px), the cell halved when the level's templates do not fit 4096 lines.
constexpr u32 kBbWidth = 4096, kBbCell = 128;
// The atlas pair's names (the facet shader's s_base and s_hemi) and the bake's foliage atlas's (its s_tree_mtl).
constexpr pcstr kBbAlbedo = "$user$da_tree_bb", kBbNormal = "$user$da_tree_bb_nm", kBbMaterial = "$user$da_tree_bb_mtl";

// The stock classes of [tree_kinds].
enum TreeClass : u8
{
    tcNone,
    tcTree,  // a standing tree: a grown tree of its species
    tcYoung, // an oversize bush model grown as a young tree
    tcStock, // stays stock
    tcCount
};
constexpr pcstr kClassNames[tcCount] = {"NONE", "TREE", "YOUNG", "STOCK"};

TreeClass class_by_name(pcstr s)
{
    s = skip_space(s);
    for (u32 c = tcCount - 1; c > tcNone; --c)
    {
        const size_t n = xr_strlen(kClassNames[c]);
        if (!_strnicmp(s, kClassNames[c], n) && !isalnum(u8(s[n])) && s[n] != '_')
            return TreeClass(c);
    }
    return tcNone;
}

u32 class_bits(pcstr v)
{
    u32 bits = 0;
    string64 item;
    for (u32 i = 0, n = _GetItemCount(v); i < n; ++i)
        if (const TreeClass c = class_by_name(_GetItem(v, i, item)); c != tcNone)
            bits |= 1u << c;
    return bits;
}

// A stock model the data names: its class, its look (dead, the Red Forest's red, a conifer, a sapling), its species or
// community (a habitat's: the level's own community - its thick-trunked trees' for a thick trunk - stands in for it where
// the data names one), its height, the height
// its crown starts at and the crown's span (m, model space) and its trunk's centre line from the root up with the
// trunk's radius at each point: the grown tree that stands for it is its species' model nearest it in height and crown,
// fitted to them (da_shrub fit_grown); the stock trunk's collision is found along that line.
struct Kind
{
    TreeClass cls{tcNone};
    bool dead{}, red{}, conifer{}, sapling{}, habitat{}, thick{};
    s32 species{-1}, community{-1};
    float h{}, crown_base{}, span{};
    xr_vector<da_shrub::V3> trunk;
    xr_vector<float> trunk_r;
};

struct Data
{
    bool file{};
    Species species[kTreeSpecies];
    u64 species_hash[kTreeSpecies]{}; // its section's text (the disk cache's key)
    xr_vector<shared_str> models[kTreeSpecies]; // its grown trees (`models`), of several heights
    // Its SpeedTree models (`st_models`, file names with .st9) and the grown models they stand for (`st_replaces`).
    xr_vector<shared_str> st_models[kTreeSpecies], st_replaces[kTreeSpecies];
    Community communities[kCommunities];
    xr_unordered_map<u64, Kind> kinds;
    std::unordered_multimap<u64, FamilyRow> families;
    // [tree_policy]: the tilt over which a template's limbs turn to its tilt bucket's vertical, the smallest scale, the
    // species templates of one kind on a level at most; a tree's youth by its height (young_h0: a sapling up to it,
    // young_h1: grown from it), the days a sapling's spring leads the old trees' by.
    float max_tilt_graft{15.f}, min_scale{0.05f}, young_lead{8.f};
    float young_h[2]{4.f, 10.f};
    u32 kinds_per_level_species{3};
    s8 red_comm{-1};
    s8 grass_comm[16]{};
    s8 class_comm[tcCount]{};
    // [tree_levels]: the community each level's habitat trees take.
    xr_vector<std::pair<shared_str, s8>> level_comm;
};
Data g_data;

s32 species_by_name(pcstr name)
{
    for (u32 i = 0; i < kTreeSpecies; ++i)
        if (g_data.species[i].used && !xr_stricmp(g_data.species[i].name.c_str(), name))
            return s32(i);
    return -1;
}

s32 community_by_name(pcstr name)
{
    for (u32 i = 0; i < kCommunities; ++i)
        if (g_data.communities[i].used && !xr_stricmp(g_data.communities[i].name.c_str(), name))
            return s32(i);
    return -1;
}

bool conifer_species(const Species& S) { return S.evergreen > 0.5f || S.arch.leaf_kind == da_shrub::lkNeedles; }

void data_reload()
{
    g_data.~Data();
    new (&g_data) Data();
    for (s8& c : g_data.grass_comm)
        c = -1;
    for (s8& c : g_data.class_comm)
        c = -1;
    if (!FS.exist("$game_config$", "dead_air_x64_trees.ltx"))
        return;
    string_path fn;
    FS.update_path(fn, "$game_config$", "dead_air_x64_trees.ltx");
    CInifile ini(fn, TRUE);
    g_data.file = true;
    for (u32 i = 0; i < kTreeSpecies; ++i)
    {
        string64 name;
        xr_sprintf(name, "tree_species_%u", i + 1);
        if (!ini.section_exist(name))
            continue;
        const CInifile::Sect& s = ini.r_section(name);
        parse_species(s, g_data.species[i], &class_bits);
        pcstr id = da_ini_value(s, "name");
        g_data.species[i].name = id ? skip_space(id) : name;
        const auto names = [&s](pcstr key, xr_vector<shared_str>& out) {
            if (pcstr m = da_ini_value(s, key))
            {
                string256 item;
                for (u32 k = 0, n = _GetItemCount(m); k < n; ++k)
                    if (pcstr v = skip_space(_GetItem(m, k, item)); *v)
                        out.emplace_back(v);
            }
        };
        names("models", g_data.models[i]);
        names("st_models", g_data.st_models[i]);
        names("st_replaces", g_data.st_replaces[i]);
        // (A SpeedTree model is named by st_models alone: in `models` it is no grown tree.)
        for (auto it = g_data.models[i].begin(); it != g_data.models[i].end();)
            if (const size_t n = it->size(); n > 4 && !xr_stricmp(it->c_str() + n - 4, ".st9"))
            {
                Msg("! [trees] species %s: unknown model %s in models, skipped", g_data.species[i].name.c_str(), it->c_str());
                it = g_data.models[i].erase(it);
            }
            else
                ++it;
        u64 h = kFnvOffset;
        for (const CInifile::Item& item : s.Data)
        {
            if (item.first.c_str())
                h = fnv(item.first.c_str(), xr_strlen(item.first.c_str()) + 1, h);
            if (item.second.c_str())
                h = fnv(item.second.c_str(), xr_strlen(item.second.c_str()) + 1, h);
        }
        g_data.species_hash[i] = h;
    }
    for (u32 i = 0; i < kCommunities; ++i)
    {
        string64 name;
        xr_sprintf(name, "tree_community_%u", i + 1);
        if (!ini.section_exist(name))
            continue;
        const CInifile::Sect& s = ini.r_section(name);
        Community& c = g_data.communities[i];
        pcstr id = da_ini_value(s, "name");
        c.name = id ? skip_space(id) : name;
        parse_community(s, c, 16, &species_by_name);
    }
    // The optional plant communities of a spot: by the grass community under the root, by the class.
    if (ini.section_exist("tree_grass_community"))
    {
        const DaSeasonData& grass = da_season_data();
        for (const CInifile::Item& item : ini.r_section("tree_grass_community").Data)
        {
            if (!item.first.c_str() || !item.second.c_str())
                continue;
            const s32 tc = community_by_name(skip_space(item.second.c_str()));
            for (u32 gc = 0; gc < da_grass_communities && tc >= 0; ++gc)
                if (grass.communities[gc].used && !xr_stricmp(da_grass_community_name(gc), item.first.c_str()))
                    g_data.grass_comm[gc] = s8(tc);
        }
    }
    if (ini.section_exist("tree_class_community"))
        for (const CInifile::Item& item : ini.r_section("tree_class_community").Data)
        {
            if (!item.first.c_str() || !item.second.c_str())
                continue;
            const TreeClass cls = class_by_name(item.first.c_str());
            const s32 tc = community_by_name(skip_space(item.second.c_str()));
            if (cls != tcNone && tc >= 0)
                g_data.class_comm[cls] = s8(tc);
        }
    g_data.level_comm.clear();
    if (ini.section_exist("tree_levels"))
        for (const CInifile::Item& item : ini.r_section("tree_levels").Data)
            if (item.first.c_str() && item.second.c_str())
                if (const s32 tc = community_by_name(skip_space(item.second.c_str())); tc >= 0)
                    g_data.level_comm.emplace_back(item.first, s8(tc));
    // (The Red Forest's community is the data's: the policy's red_community, none without it.)
    g_data.red_comm = -1;
    if (ini.section_exist("tree_policy"))
    {
        const CInifile::Sect& s = ini.r_section("tree_policy");
        read_float(s, "max_tilt_graft", g_data.max_tilt_graft);
        read_float(s, "min_scale", g_data.min_scale);
        read_float(s, "young_lead", g_data.young_lead);
        g_data.young_lead = std::clamp(g_data.young_lead, 0.f, 60.f);
        read_float(s, "young_h0", g_data.young_h[0]);
        read_float(s, "young_h1", g_data.young_h[1]);
        g_data.young_h[1] = std::max(g_data.young_h[1], g_data.young_h[0] + 0.5f);
        float per = float(g_data.kinds_per_level_species);
        read_float(s, "kinds_per_level_species", per);
        g_data.kinds_per_level_species = u32(std::clamp(per, 1.f, 8.f));
        if (pcstr v = da_ini_value(s, "red_community"))
            g_data.red_comm = s8(community_by_name(skip_space(v)));
    }
    // The stock models: "<kind key> = CLASS[, dead][, red][, conifer][, sapling][, habitat[, thick]][, species=<id>|community=<name>]
    // [, h=<m>][, cb=<m>][, w=<m>]" (the height, the crown's base, its span).
    if (ini.section_exist("tree_kinds"))
        for (const CInifile::Item& item : ini.r_section("tree_kinds").Data)
        {
            if (!item.first.c_str() || !item.second.c_str())
                continue;
            Kind k;
            string256 field;
            pcstr v = item.second.c_str();
            const u32 n = _GetItemCount(v);
            k.cls = class_by_name(_GetItem(v, 0, field));
            if (k.cls == tcNone)
                continue;
            for (u32 i = 1; i < n; ++i)
            {
                _GetItem(v, i, field);
                pcstr f = skip_space(field);
                if (!xr_stricmp(f, "dead"))
                    k.dead = true;
                else if (!xr_stricmp(f, "red"))
                    k.red = true;
                else if (!xr_stricmp(f, "conifer"))
                    k.conifer = true;
                else if (!xr_stricmp(f, "sapling"))
                    k.sapling = true;
                else if (!xr_stricmp(f, "habitat"))
                    k.habitat = true;
                else if (!xr_stricmp(f, "thick"))
                    k.thick = true;
                else if (!_strnicmp(f, "species=", 8))
                    k.species = species_by_name(skip_space(f + 8));
                else if (!_strnicmp(f, "community=", 10))
                    k.community = community_by_name(skip_space(f + 10));
                else if (!_strnicmp(f, "h=", 2))
                    k.h = float(atof(f + 2));
                else if (!_strnicmp(f, "cb=", 3))
                    k.crown_base = float(atof(f + 3));
                else if (!_strnicmp(f, "w=", 2))
                    k.span = float(atof(f + 2));
            }
            g_data.kinds[u64(strtoull(item.first.c_str(), nullptr, 16))] = k;
        }
    // Their trunks' centre lines: "<kind key> = x y z r, x y z r, ..." from the root up.
    if (ini.section_exist("tree_trunks"))
        for (const CInifile::Item& item : ini.r_section("tree_trunks").Data)
        {
            if (!item.first.c_str() || !item.second.c_str())
                continue;
            const auto it = g_data.kinds.find(u64(strtoull(item.first.c_str(), nullptr, 16)));
            if (it == g_data.kinds.end())
                continue;
            float v[4];
            u32 k = 0;
            for (pcstr c = item.second.c_str(); *c;)
            {
                char* end = nullptr;
                const float f = std::strtof(c, &end);
                if (end == c)
                {
                    ++c;
                    continue;
                }
                c = end;
                v[k++] = f;
                if (k == 4)
                {
                    // (A line that sinks is no trunk's: its points climb.)
                    if (it->second.trunk.empty() || v[1] > it->second.trunk.back().y)
                    {
                        it->second.trunk.push_back(da_shrub::v3(v[0], v[1], v[2]));
                        it->second.trunk_r.push_back(v[3]);
                    }
                    k = 0;
                }
            }
        }
    if (ini.section_exist("tree_families"))
        parse_families(ini.r_section("tree_families"), g_data.families);
    u32 species = 0, communities = 0;
    for (const Species& s : g_data.species)
        species += s.used ? 1 : 0;
    for (const Community& c : g_data.communities)
        communities += c.used ? 1 : 0;
    Msg("* [trees] data: %u species in %u communities, %u stock models (%u other compiles)", species, communities,
        u32(g_data.kinds.size()), u32(g_data.families.size()));
}

// A species' grown tree (.dtgr), read once a level.
struct Grown
{
    bool tried{}, ok{};
    da_shrub::GrownWood G;
    da_shrub::GrownCrown crown;
    u64 hash{};
};

// The columns of preset 0..4 (minimum..extreme): where each foliage tier ends by its species' leaf on the screen (the
// leaf hulls from 16-40 px, the quads, then the quads thinned to the leaf floor - their survivors grown to it - on to
// 1.5-4 px, the clusters to 0.6-2, the blobs under it), the billboard's height on the screen (render pixels: a tree of
// 20 m becomes its billboard at that height - the atlas's cells are 128 px), the pixel floor (the hulls', the clusters'
// and blobs' by it), the leaves' floor past the quads (px), the near cascade's leaves' floor (texels), the sun cascades.
// The crowns' fine detail (`crown`): the leaves' floor past the quads and a leafy crown's wood floors (its limbs, its
// branches, its twigs over the wire rule) divided by it, never under the pixel floor and the wire rule; from 2 a leafy
// crown keeps its twigs and shoots a tier longer as a bare one does. Its price on the QA rig at Extreme: 0.1-0.35 ms of
// the GPU (the thinning saved next to nothing, and drew a near crown's leaves big and few, its twigs gone - leaves
// floating round bare limbs, popping in and out as one walked).
// The share of a SpeedTree model's leaves a level draws (`st_leaves`), each grown by its inverse square root: the
// foliage's area stays.
struct PresetColumns
{
    float hull_px, quad_px, leaf_px, clu_px;
    float bb_px;
    float kpx, leaf_kpx, shadow_kpx;
    u32 cascades;
    float crown;
    float st_leaves;
};
// The thinned leaves and the clusters end at half the leaf pixels on Extreme (a third less on High, a fifth on Default)
// of what they did: a poplar's crown stood in clusters - a grainy dot pattern - from 30 m on; 0.15-0.45 ms.
constexpr PresetColumns kPresets[5] = {{40.f, 14.f, 4.f, 2.f, 110.f, 3.f, 8.f, 7.f, 2, 1.f, 0.5f},
    {32.f, 11.f, 3.f, 1.5f, 100.f, 2.5f, 6.6f, 8.f, 3, 1.5f, 0.6f}, {24.f, 8.f, 2.f, 0.8f, 90.f, 2.f, 5.5f, 9.f, 3, 2.f, 0.75f},
    {20.f, 7.f, 1.33f, 0.53f, 80.f, 1.75f, 4.4f, 10.5f, 3, 3.f, 0.9f}, {16.f, 6.f, 0.75f, 0.3f, 72.f, 1.5f, 3.4f, 12.f, 3, 4.f, 1.f}};
// The billboard's reference tree (m).
constexpr float kBbTreeHeight = 20.f;
// The grown trees nearer than this (m) take the GPU cut's first phase: in a stand the crowns of the first rows hide the rest.
constexpr float kCutNearPhase = 40.f;
// A wood group's draws by the sides its silhouette needs (r3\da_tree_cut.cs takes the same caps): the trunk and the
// main limbs up to thirty-two sides, the twigs eight at the most, the shoots five; the far wood past them.
constexpr Draw kWoodDraws[3][4] = {{drWood32, drWood16, drWood8, drWoodFar}, {drWood8, drWood8, drWood, drWoodFar},
    {drWood, drWood, drWood, drWoodFar}};

// A stock tree's placement: its FLOD, its exact transform, its wind root, its light, its kind, its species.
struct Placement
{
    u32 candidate{};
    FHierrarhyVisual* parent{};
    dxRender_Visual* flod{};
    u64 kind{};
    const Kind* k{};
    const FTreeVisual* wind{};
    Fmatrix xf{};
    float hemi{1.f}, sun{1.f};
    float top{};
    s32 species{-1};
    bool dead{}, red{};
    float youth{};
    u32 bucket{};
    da_shrub::V3 up{0.f, 1.f, 0.f};
    u32 tmpl{~0u};
};

// The collision of a grown tree, model space: its trunk and its thickest limbs as chains of rings (x y z r), a ring where
// the line has gone a few radii on, each chain ending where the wood thins below its floor. The stock tree's own
// triangles give way to it in the level's collision (Trees::collide).
struct Hull
{
    xr_vector<Fvector4> rings;
    xr_vector<u32> chains; // the first ring of each chain, then the end
};
// The floors (m): a trunk's wood collides down to 3 cm, a limb's from 5 cm; at most kHullLimbs limbs a tree, the
// largest by their wood's volume.
constexpr float kHullTrunkR = 0.03f, kHullLimbR = 0.05f;
constexpr u32 kHullLimbs = 16;

void make_hull(const da_shrub::GrownWood& W, Hull& out)
{
    out = Hull{};
    struct Chain
    {
        u32 axis, n;
        float volume;
        bool root;
    };
    xr_vector<Chain> chains;
    for (u32 a = 0; a < W.axes.size(); ++a)
    {
        const da_shrub::GrownAxis& A = W.axes[a];
        // (A root lies on and in the ground: a walker steps over it.)
        if (A.flags & 2u)
            continue;
        const bool root = A.parent < 0;
        const float floor = root ? kHullTrunkR : kHullLimbR;
        const da_shrub::GrownPoint* q = &W.points[A.first_point];
        u32 n = 0;
        float volume = 0.f;
        while (n < A.n_points && q[n].r >= floor)
        {
            if (n)
            {
                const da_shrub::V3 d = q[n].p - q[n - 1].p;
                volume += q[n].r * q[n].r * std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
            }
            ++n;
        }
        if (n >= 2)
            chains.push_back({a, n, volume, root});
    }
    std::stable_sort(chains.begin(), chains.end(), [](const Chain& a, const Chain& b) {
        return a.root != b.root ? a.root : a.volume > b.volume;
    });
    u32 limbs = 0;
    for (const Chain& c : chains)
    {
        if (!c.root && limbs++ >= kHullLimbs)
            break;
        const da_shrub::GrownPoint* q = &W.points[W.axes[c.axis].first_point];
        out.chains.push_back(u32(out.rings.size()));
        out.rings.push_back(Fvector4{q[0].p.x, q[0].p.y, q[0].p.z, q[0].r});
        float run = 0.f;
        for (u32 k = 1; k < c.n; ++k)
        {
            const da_shrub::V3 d = q[k].p - q[k - 1].p;
            run += std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
            if (run >= std::clamp(2.5f * out.rings.back().w, 0.3f, 1.5f) || k + 1 == c.n)
            {
                out.rings.push_back(Fvector4{q[k].p.x, q[k].p.y, q[k].p.z, q[k].r});
                run = 0.f;
            }
        }
    }
    out.chains.push_back(u32(out.rings.size()));
}

// The collision of a SpeedTree model the same way, template space (the model times fit): its collision objects, each
// capsule a chain of two rings (the lowest first - the trunk -, a sphere a capsule of its radius upright); a model without
// them, its bones - the trunk's chain from the root bone on through the thickest child at every fork, and the thickest
// limbs off it by their volume, each a chain of its bones' joints, every chain ending where its bones thin below the
// floors.
void make_hull(const da_st9::Model& M, float fit, Hull& out)
{
    out = Hull{};
    const auto ring = [fit](const da_st9::V3& p, float r) { return Fvector4{p.x * fit, p.y * fit, p.z * fit, r * fit}; };
    if (!M.collision.empty())
    {
        xr_vector<da_st9::Collision> caps(M.collision.begin(), M.collision.end());
        for (da_st9::Collision& c : caps)
        {
            if (c.b.y < c.a.y)
                std::swap(c.a, c.b);
            if (std::abs(c.a.x - c.b.x) + std::abs(c.a.y - c.b.y) + std::abs(c.a.z - c.b.z) < 1e-3f)
            {
                c.a.y -= 0.5f * c.radius;
                c.b.y += 0.5f * c.radius;
            }
        }
        std::stable_sort(caps.begin(), caps.end(), [](const da_st9::Collision& a, const da_st9::Collision& b) { return a.a.y < b.a.y; });
        for (const da_st9::Collision& c : caps)
        {
            out.chains.push_back(u32(out.rings.size()));
            out.rings.push_back(ring(c.a, c.radius));
            out.rings.push_back(ring(c.b, c.radius));
        }
        out.chains.push_back(u32(out.rings.size()));
        return;
    }
    const u32 n = u32(M.bones.size());
    if (!n)
        return;
    const auto index_of = [&M, n](u32 id) {
        for (u32 k = 0; k < n; ++k)
            if (M.bones[k].id == id)
                return k;
        return ~0u;
    };
    xr_vector<u32> parent(n);
    for (u32 k = 0; k < n; ++k)
        parent[k] = M.bones[k].parent ? index_of(M.bones[k].parent) : ~0u;
    const auto thickest_child = [&](u32 b) {
        u32 best = ~0u;
        for (u32 k = 0; k < n; ++k)
            if (parent[k] == b && (best == ~0u || M.bones[k].radius > M.bones[best].radius))
                best = k;
        return best;
    };
    // (The chain from bone b on: the bones while they hold the floor.)
    const auto follow = [&](u32 b, float floor, xr_vector<u32>& chain) {
        chain.clear();
        for (; b != ~0u && M.bones[b].radius >= floor; b = thickest_child(b))
            chain.push_back(b);
    };
    const auto volume = [&M](const xr_vector<u32>& chain) {
        float v = 0.f;
        for (const u32 b : chain)
        {
            const da_st9::Bone& B = M.bones[b];
            const float dx = B.end.x - B.start.x, dy = B.end.y - B.start.y, dz = B.end.z - B.start.z;
            v += B.radius * B.radius * std::sqrt(dx * dx + dy * dy + dz * dz);
        }
        return v;
    };
    u32 root = ~0u;
    for (u32 k = 0; k < n; ++k)
        if (parent[k] == ~0u && (root == ~0u || M.bones[k].radius > M.bones[root].radius))
            root = k;
    xr_vector<u32> trunk;
    follow(root, kHullTrunkR, trunk);
    xr_vector<u8> on_trunk(n, 0);
    for (const u32 b : trunk)
        on_trunk[b] = 1;
    xr_vector<std::pair<float, xr_vector<u32>>> limbs;
    for (u32 k = 0; k < n; ++k)
        if (!on_trunk[k] && parent[k] != ~0u && on_trunk[parent[k]])
        {
            xr_vector<u32> chain;
            follow(k, kHullLimbR, chain);
            if (!chain.empty())
                limbs.emplace_back(volume(chain), std::move(chain));
        }
    std::stable_sort(limbs.begin(), limbs.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    if (limbs.size() > kHullLimbs)
        limbs.resize(kHullLimbs);
    const auto add = [&](const xr_vector<u32>& chain) {
        if (chain.empty())
            return;
        out.chains.push_back(u32(out.rings.size()));
        out.rings.push_back(ring(M.bones[chain[0]].start, M.bones[chain[0]].radius));
        for (const u32 b : chain)
            out.rings.push_back(ring(M.bones[b].end, M.bones[b].radius));
    };
    add(trunk);
    for (const auto& [v, chain] : limbs)
        add(chain);
    out.chains.push_back(u32(out.rings.size()));
}

// A view of a template's billboard: its facet's rect in the module's atlas (its cell inset by the gutter), the stock cell
// its facet had in the level's atlas (uv rects u0 v0 u1 v1), the facet's quad in the template's model space (the stock
// vertex order), each corner's uv in the module's atlas, and its normal.
struct BbView
{
    Fvector4 rect{}, stock{};
    Fvector corner[4]{};
    Fvector2 uv[4]{};
    Fvector normal{};
};
// A template's billboard: its eight views, the stock atlas its cells were first filled from, whether they are to be
// filled again (the bake, da_trees_bake.cpp); the look the bake gives it (its living trees' mean youth, every one dead,
// the Red Forest's needles, their mean hemisphere light over their facets' vertex light). A template some of whose trees
// stand dead among living ones has a second cell set for them in the dead look (bare, the dead bark, the snow; the Red
// Forest's red pines keep their needles: not dead): its index among the atlas's sets (past the templates'; ~0u none, or
// no room), its views and flags, its dead trees' mean youth and light.
struct BbCell
{
    BbView view[8];
    ref_texture stock_d, stock_nm;
    u32 placement{};
    bool filled{}, dirty{true};
    float youth{}, hemi{};
    bool dead_look{}, red{};
    u32 dead_set{~0u};
    BbView dead_view[8];
    bool dead_filled{}, dead_dirty{true};
    float dead_youth{}, dead_hemi{};
};

// The 3x3 of a transform: its determinant, a world direction in its model's space.
float det3(const Fmatrix& m)
{
    Fvector c;
    c.crossproduct(m.j, m.k);
    return m.i.dotproduct(c);
}

Fvector model_dir(const Fmatrix& m, const Fvector& w)
{
    Fvector a, b, c;
    a.crossproduct(m.j, m.k);
    b.crossproduct(m.k, m.i);
    c.crossproduct(m.i, m.j);
    const float d = det3(m);
    Fvector r{a.dotproduct(w), b.dotproduct(w), c.dotproduct(w)};
    r.div(std::abs(d) > 1e-12f ? d : 1.f);
    return r;
}

Fvector model_point(const Fmatrix& m, const Fvector& p)
{
    Fvector d;
    d.sub(p, m.c);
    return model_dir(m, d);
}

// The stock tree's trunk sway on its root's oscillator (da_tree_bend.h da_tree_bend_ex with the shared root sample):
// the downwind push per metre of height (times the height's share of the tree's in the shader). s: the root's state,
// frequency factor, gust and deviation; wave, wind: FTreeVisual's frame-wide sway; field: the wind service's.
Fvector2 trunk_push(const Fvector4& s, const Fvector4& wave, const Fvector4& wind, const Fvector4& field, const Fvector& root, float gate)
{
    const float amp = da_wind_field_amp(s.z), lean = da_wind_field_lean(s.z, field.w);
    const float ang = da_wind_dev_angle(s.w, field.z);
    const float sa = std::sin(ang), ca = std::cos(ang);
    const float wx = wind.x * ca - wind.z * sa, wz = wind.x * sa + wind.z * ca;
    const float resp = s.x > 0.001f ? s.x : amp;
    const float mean = 0.45f + 0.35f * DA_SAT(field.z);
    const float dp = mean + (1.f - mean) * da_sway(wave.w * s.y + root.x * wave.x + root.y * wave.y + root.z * wave.z);
    const float m = (dp * resp + lean * 0.5f) * gate;
    return {wx * m, wz * m};
}

// ======================================================================================================
// Templates
// ======================================================================================================
// One generated tree into the trees' element, axis and aux buffers (the wide layout, r3\da_shrub_common.h): the axes;
// the junction records (two aux slots each); the wood ordered by group; the leaves and the spray cards by importance;
// the blooms from the top; the clusters by importance; the blobs by area. The element words reference the aux slots from
// the template's first (the record's aux0), the axes from its first (axis0): the arrays are position-free (the disk
// cache keeps them as they are).
void pack_tree(const da_shrub::Template& T, Template& out, xr_vector<u32>& elems, xr_vector<u32>& axes, xr_vector<u32>& aux, u32 salt)
{
    using namespace da_shrub;
    for (u32 i = 0; i < T.axes.size(); ++i)
    {
        const Axis& a = T.axes[i];
        const u32 parent = a.parent < 0 ? 0xFFFFFFu : u32(a.parent);
        const u32 level = std::min(a.level, 63u);
        put(axes, a.base, parent | (level << 24), oct(a.dir), h2(a.length, a.attach), h2(a.flex, a.freq),
            f16(a.r_base) | ((hash32(i * 2654435761u + salt) >> 16) << 16));
    }
    // Aux (r3\da_shrub_wood_vs.h), from the template's first slot: a header (the junction table and its length, the
    // junction records and their count), the axes' junction table (u16 an axis: its record + 1, 0 none), the junction
    // records.
    const auto aux_put = [&aux](std::initializer_list<u32> words) { aux.insert(aux.end(), words); };
    const size_t aux_at = aux.size();
    const auto aux_slot = [&aux, aux_at] { return u32((aux.size() - aux_at) / 8); };
    // An axis's frame at an arclength as its tube draws it - its segment's there (the wood's reference: its base
    // direction across the segment) -, its sky, its level byte and the segment (its first and last ring's radii and
    // arclengths: the tiles round it step between them).
    const auto frame_at = [&](const Axis& ax, float s, V3& c, V3& t, V3& n, float& r, float& vis, u32& lvl, float (&seg)[4]) {
        if (!ax.segs || ax.first_seg + ax.segs > T.segments.size())
            return false;
        u32 g = ax.first_seg;
        while (g + 1 < ax.first_seg + ax.segs && T.segments[g + 1].s0 <= s)
            ++g;
        const Segment& S = T.segments[g];
        const float len = length(S.b - S.a);
        const float u = len > 1e-6f ? std::clamp((s - S.s0) / len, 0.f, 1.f) : 0.f;
        c = S.a + (S.b - S.a) * u;
        t = normalize(S.b - S.a, ax.dir);
        const V3 ref = std::abs(ax.dir.y) < 0.9f ? cross(ax.dir, v3(0.f, 1.f, 0.f)) : cross(ax.dir, v3(1.f, 0.f, 0.f));
        n = normalize(ref - t * dot(ref, t), normalize(cross(t, v3(1.f, 0.f, 0.f))));
        r = S.ra + (S.rb - S.ra) * u;
        vis = S.vis;
        lvl = std::min(ax.level, 3u) | (ax.dead ? 0x80u : 0u) | (ax.leafless && !ax.dead ? 0x40u : 0u);
        seg[0] = S.ra;
        seg[1] = S.rb;
        seg[2] = S.s0;
        seg[3] = S.s0 + len;
        return true;
    };
    // The junctions: where a branch of 8 mm and more leaves its parent, the parent's frame at the attach - its axis's
    // point and tangent, the child's way out across it (the zero of the child's turn round the parent: the child's own
    // reach stays within half a turn of it), the parent's radius (its bark's tiles round it, its surface there: the blend
    // starts on it), its arclength there, the turn of the way out in the parent's own bark, its sky and level byte; then
    // the parent's segment there (its rings' radii and arclengths from the attach: the parent's tiles round it step along
    // it as its tube's do). The blend's length is the shaders' (80 % of the child's radius, 1.2 .. 25 cm). Near the
    // parent the child's tube wears the parent's bark (the pixel shader: the child's place against the junction's frame,
    // its turn round the parent and its weight per pixel), light and zone: no seam where the two meet. Two slots a record.
    struct Junction
    {
        V3 c, t, d0;
        float r{}, s{}, reach{};
        float seg[4]{};
        u32 tail{};
    };
    xr_vector<Junction> joins;
    xr_vector<u32> join_of(T.axes.size(), ~0u);
    for (u32 i = 0; i < T.axes.size() && joins.size() < 0xFFFFu; ++i)
    {
        const Axis& a = T.axes[i];
        if (a.parent < 0 || u32(a.parent) >= T.axes.size() || u32(a.parent) == i || a.r_base < 0.008f)
            continue;
        V3 c, t, n;
        float r = 0.f, vis = 0.6f, seg[4]{};
        u32 lvl = 0;
        if (!frame_at(T.axes[a.parent], a.attach, c, t, n, r, vis, lvl, seg) || r < 0.015f || length(a.base - c) > r + 2.f * a.r_base + 0.05f)
            continue;
        Junction J;
        std::copy(std::begin(seg), std::end(seg), J.seg);
        J.reach = 2.f * (r + std::clamp(0.8f * a.r_base, 0.012f, 0.25f)) + 0.05f;
        V3 d0 = a.dir - t * dot(a.dir, t);
        if (dot(d0, d0) < 1e-6f)
            d0 = (a.base - c) - t * dot(a.base - c, t);
        J.c = c;
        J.t = t;
        J.d0 = normalize(d0, n);
        J.r = r;
        J.s = a.attach;
        const float th = std::atan2(dot(J.d0, cross(t, n)), dot(J.d0, n)), turn = th * (1.f / 6.2831853f);
        J.tail = (u32(std::lround((turn - std::floor(turn)) * 65536.f)) & 0xFFFFu) | (u8f(vis) << 16) | (lvl << 24);
        join_of[i] = u32(joins.size());
        joins.push_back(J);
    }
    // (A stretch of the child within the junction's reach of its point carries it; the shaders fade it out by then.)
    const auto join_near = [&](u32 axis, V3 at, float r) {
        if (axis >= join_of.size() || join_of[axis] == ~0u)
            return false;
        const Junction& J = joins[join_of[axis]];
        return length(at - J.c) - r < J.reach;
    };
    u32 jtab_len = 0;
    for (u32 i = 0; i < T.axes.size(); ++i)
        if (join_of[i] != ~0u)
            jtab_len = i + 1;
    // The header (filled below), the junction table and records.
    aux.resize(aux.size() + 8, 0u);
    const u32 jtab_slot0 = aux_slot();
    for (u32 i = 0; i < jtab_len; i += 2)
    {
        const auto entry = [&](u32 k) { return k < jtab_len && join_of[k] != ~0u ? join_of[k] + 1u : 0u; };
        aux.push_back(entry(i) | (entry(i + 1) << 16));
    }
    aux.resize(aux_at + (aux.size() - aux_at + 7) / 8 * 8, 0u);
    const u32 jrec_slot0 = aux_slot();
    for (const Junction& J : joins)
        aux_put({std::bit_cast<u32>(J.c.x), std::bit_cast<u32>(J.c.y), std::bit_cast<u32>(J.c.z), oct(J.t), oct(J.d0), h2(J.r, J.r),
            std::bit_cast<u32>(J.s), J.tail, h2(J.seg[0], J.seg[1]), std::bit_cast<u32>(J.seg[2] - J.s), std::bit_cast<u32>(J.seg[3] - J.s),
            0u, 0u, 0u, 0u, 0u});
    const u32 header[8] = {jtab_slot0, jtab_len, jrec_slot0, u32(joins.size()), 0u, 0u, 0u, 0u};
    std::copy(std::begin(header), std::end(header), aux.begin() + ptrdiff_t(aux_at));
    xr_vector<u32> order;
    // The wood by group - levels 0-1, 2, 3 -, each axis by axis (the vertex shader shares a joint's ring with the
    // next segment beside it), its axes by their thickest mean radius falling (WoodCut); each group's table.
    out.first[kKindWood] = u32(elems.size() / 8);
    for (u32 i = 0; i < T.segments.size(); ++i)
        order.push_back(i);
    const auto group_of = [&T](u32 i) { return std::clamp(T.axes[T.segments[i].axis].level, 1u, 3u) - 1u; };
    xr_vector<float> axis_key(T.axes.size(), 0.f);
    for (u32 i : order)
    {
        const Segment& sg = T.segments[i];
        axis_key[sg.axis] = std::max(axis_key[sg.axis], 0.5f * (sg.ra + sg.rb));
        out.cut.wood_r[group_of(i)] = std::max(out.cut.wood_r[group_of(i)], 0.5f * (sg.ra + sg.rb));
    }
    std::stable_sort(order.begin(), order.end(), [&](u32 a, u32 b) {
        const u32 ga = group_of(a), gb = group_of(b), xa = T.segments[a].axis, xb = T.segments[b].axis;
        if (ga != gb)
            return ga < gb;
        return axis_key[xa] != axis_key[xb] ? axis_key[xa] > axis_key[xb] : xa < xb;
    });
    const auto fill_rq = [](float (&rq)[kRq], const xr_vector<float>& k) {
        for (u32 q = 0; q < kRq; ++q)
            rq[q] = k.empty() ? 0.f : k[std::min(size_t(k.size() - 1), size_t(q) * k.size() / (kRq - 1))];
    };
    {
        xr_vector<float> k[3];
        for (u32 i : order)
            k[group_of(i)].push_back(axis_key[T.segments[i].axis]);
        for (u32 g = 0; g < 3; ++g)
            fill_rq(out.cut.wood[g], k[g]);
    }
    for (u32 i : order)
    {
        const Segment& sg = T.segments[i];
        const Axis& ax = T.axes[sg.axis];
        const u32 level = std::min(ax.level, 3u);
        for (u32 l = level; l < 4; ++l)
            ++out.wood_level[l];
        const V3 d = sg.b - sg.a;
        // (The axis word's top byte, bit 0: within its junction's reach.)
        put(elems, sg.a, (sg.axis & 0xFFFFFFu) | (join_near(sg.axis, sg.a, sg.ra) ? 1u << 24 : 0u), oct(normalize(d)), h2(length(d), sg.ra),
            h2(sg.rb, sg.s0),
            level | (ax.dead ? 0x80u : 0u) | (ax.leafless && !ax.dead ? 0x40u : 0u) | (u8f(sg.vis) << 8) | ((hash32(i + salt) >> 16) << 16));
    }
    out.count[kKindWood] = u32(order.size());
    // The crown's normal: the gradient of the ellipsoid of the foliage's bounds (the tiers are lit alike).
    V3 flo{1e9f, 1e9f, 1e9f}, fhi{-1e9f, -1e9f, -1e9f};
    for (const Leaf& f : T.leaves)
    {
        flo = v3(std::min(flo.x, f.p.x), std::min(flo.y, f.p.y), std::min(flo.z, f.p.z));
        fhi = v3(std::max(fhi.x, f.p.x), std::max(fhi.y, f.p.y), std::max(fhi.z, f.p.z));
    }
    if (T.leaves.empty())
    {
        flo = T.bmin;
        fhi = T.bmax;
    }
    const V3 cc = (flo + fhi) * 0.5f, ce = (fhi - flo) * 0.5f;
    const V3 inv_e2{1.f / std::max(ce.x * ce.x, 1e-4f), 1.f / std::max(ce.y * ce.y, 1e-4f), 1.f / std::max(ce.z * ce.z, 1e-4f)};
    const auto crown_at = [&cc, &inv_e2](V3 p) {
        const V3 m = p - cc;
        return normalize(v3(m.x * inv_e2.x, m.y * inv_e2.y, m.z * inv_e2.z), v3(0.f, 1.f, 0.f));
    };
    const auto leaf_put = [&](const Leaf& f, u32 i) {
        const V3 crown = crown_at(f.p + f.dir * (0.5f * f.len));
        put(elems, f.p, (f.axis & 0xFFFFFFu) | (u8f(f.rank) << 24), oct12(f.dir) | (u8f(f.fall) << 24),
            leaf_roll8(f.dir, f.side) | (oct12(crown) << 8), h2(f.len, f.wid),
            f16(f.s) | (u8f(f.light) << 16) | ((hash32(i * 3u + 1u + salt) & 0xFFu) << 24));
    };
    // The leaves alike from every part of the crown (the pixel floor draws a prefix: da_shrub::even_order).
    out.first[kKindLeaf] = u32(elems.size() / 8);
    std::vector<da_shrub::V3> at(T.leaves.size());
    std::vector<float> pri(T.leaves.size());
    float leaf_len = 0.f;
    for (u32 i = 0; i < T.leaves.size(); ++i)
    {
        at[i] = T.leaves[i].p;
        pri[i] = hash01(i + 7u + salt);
        leaf_len += T.leaves[i].len;
    }
    for (u32 i : da_shrub::even_order(at, pri, salt ^ 0x5EAFu))
        leaf_put(T.leaves[i], i);
    out.count[kKindLeaf] = u32(T.leaves.size());
    out.leaf_len = T.leaves.empty() ? 0.05f : leaf_len / float(T.leaves.size());
    // The blooms, from the top.
    out.first[kKindBloom] = u32(elems.size() / 8);
    order.resize(T.blooms.size());
    for (u32 i = 0; i < order.size(); ++i)
        order[i] = i;
    std::sort(order.begin(), order.end(), [&T](u32 a, u32 b) { return T.blooms[a].p.y > T.blooms[b].p.y; });
    for (u32 i : order)
    {
        const Bloom& b = T.blooms[i];
        put(elems, b.p, (b.axis & 0xFFFFFFu) | (u8f(b.rank) << 24), oct(b.dir), h2(b.size, b.s),
            u32(b.kind) | ((hash32(i * 5u + 3u + salt) >> 8) << 8), u8f(b.vis));
    }
    out.count[kKindBloom] = u32(T.blooms.size());
    // The clusters alike from every part of the crown, a part's largest first.
    out.first[kKindCluster] = u32(elems.size() / 8);
    at.resize(T.clusters.size());
    pri.resize(T.clusters.size());
    float cr = 0.f;
    for (u32 i = 0; i < T.clusters.size(); ++i)
    {
        at[i] = T.clusters[i].c;
        pri[i] = (0.7f + 0.3f * hash01(i + 11u + salt)) * std::sqrt(T.clusters[i].area);
        cr += T.clusters[i].r;
    }
    for (u32 i : da_shrub::even_order(at, pri, salt ^ 0xC1u))
    {
        const Cluster& c = T.clusters[i];
        put(elems, c.c, (c.axis & 0xFFFFFFu) | (u8f(c.rank) << 24), oct12(crown_at(c.c)) | (u8f(c.fall) << 24), h2(c.r, c.area),
            f16(c.s) | (u8f(c.light) << 16) | (std::min(c.blooms, 255u) << 24),
            std::min(c.leaves, 65535u) | ((hash32(i * 7u + salt) >> 16) << 16));
    }
    out.count[kKindCluster] = u32(T.clusters.size());
    out.cluster_r = T.clusters.empty() ? 0.1f : cr / float(T.clusters.size());
    // The blobs, by area: they ride the trunk (axis 0, fixed: its sway alone).
    out.first[kKindBlob] = u32(elems.size() / 8);
    order.resize(T.blobs.size());
    for (u32 i = 0; i < order.size(); ++i)
        order[i] = i;
    std::sort(order.begin(), order.end(), [&T](u32 a, u32 b) { return T.blobs[a].area > T.blobs[b].area; });
    float br = 0.f;
    for (u32 i : order)
    {
        const Blob& b = T.blobs[i];
        br += b.r;
        put(elems, b.c, u8f(b.rank) << 24, oct12(crown_at(b.c)) | (u8f(b.fall) << 24), h2(b.r, b.area),
            u8f(b.bloom_share) | (u8f(b.light) << 8) | ((hash32(i * 13u + salt) >> 16) << 16), f16(std::max(b.c.y, 0.f)) | (f16(b.pull) << 16));
    }
    out.count[kKindBlob] = u32(T.blobs.size());
    out.blob_r = T.blobs.empty() ? 0.3f : br / float(T.blobs.size());
    const V3 c = (T.bmin + T.bmax) * 0.5f;
    out.centre.set(c.x, c.y, c.z);
    out.radius = 0.5f * length(T.bmax - T.bmin);
    out.lo.set(T.bmin.x, T.bmin.y, T.bmin.z);
    out.hi.set(T.bmax.x, T.bmax.y, T.bmax.z);
    out.height = T.height;
    out.width = T.width;
    out.leaf_area = T.leaf_area;
}

// ---- The disk cache ($app_data_root$\cache\trees\<kind>_<species>_<datahash>_<genver>.bin) ----
struct CacheHeader
{
    u32 magic{0x43545444u}; // "DTTC"
    u32 version{kGenVer};
    u64 hash{};
    u32 counts[kKinds]{}, firsts[kKinds]{};
    u32 wood_level[4]{};
    float centre[3]{}, radius{}, lo[3]{}, hi[3]{};
    float leaf_len{}, cluster_r{}, blob_r{}, height{}, width{}, leaf_area{};
    u32 leaves{};
    u32 n_axes{}, n_elems{}, n_aux{};
    WoodCut cut{};
};

void cache_path(string_path& out, u64 kind, pcstr species, u64 hash)
{
    string256 name;
    xr_sprintf(name, "cache" DELIMITER "trees" DELIMITER "%016llx_%s_%016llx_%u.bin", (unsigned long long)kind, species,
        (unsigned long long)hash, kGenVer);
    FS.update_path(out, "$app_data_root$", name);
}

bool cache_read(pcstr path, u64 hash, Template& T, xr_vector<u32>& elems, xr_vector<u32>& axes, xr_vector<u32>& aux, u32& leaves)
{
    FILE* f = nullptr;
    if (fopen_s(&f, path, "rb") || !f)
        return false;
    CacheHeader h;
    bool ok = fread(&h, sizeof(h), 1, f) == 1 && h.magic == CacheHeader{}.magic && h.version == kGenVer && h.hash == hash &&
        h.n_axes < (1u << 26) && h.n_elems < (1u << 28) && h.n_aux < (1u << 26);
    if (ok)
    {
        axes.resize(size_t(h.n_axes));
        elems.resize(size_t(h.n_elems));
        aux.resize(size_t(h.n_aux));
        ok = (axes.empty() || fread(axes.data(), 4, axes.size(), f) == axes.size()) &&
            (elems.empty() || fread(elems.data(), 4, elems.size(), f) == elems.size()) &&
            (aux.empty() || fread(aux.data(), 4, aux.size(), f) == aux.size());
    }
    // (Nothing past the arrays, whole records, every range inside them, every measure finite: a torn or foreign file
    // is generated again.)
    ok = ok && fgetc(f) == EOF;
    fclose(f);
    const u32 n_rec = h.n_elems / 8;
    ok = ok && h.n_elems % 8 == 0 && h.n_axes % 8 == 0 && h.n_aux % 8 == 0;
    for (u32 k = 0; ok && k < kKinds; ++k)
        ok = u64(h.firsts[k]) + h.counts[k] <= n_rec;
    for (u32 l = 0; ok && l < 4; ++l)
        ok = h.wood_level[l] <= h.counts[kKindWood];
    const float measures[] = {h.centre[0], h.centre[1], h.centre[2], h.radius, h.lo[0], h.lo[1], h.lo[2], h.hi[0], h.hi[1], h.hi[2],
        h.leaf_len, h.cluster_r, h.blob_r, h.height, h.width, h.leaf_area};
    for (const float m : measures)
        ok = ok && std::isfinite(m);
    for (u32 q = 0; ok && q < kRq; ++q)
        for (u32 g = 0; g < 3; ++g)
            ok = ok && std::isfinite(h.cut.wood[g][q]);
    for (const float r : h.cut.wood_r)
        ok = ok && std::isfinite(r);
    if (!ok)
        return false;
    for (u32 k = 0; k < kKinds; ++k)
    {
        T.count[k] = h.counts[k];
        T.first[k] = h.firsts[k];
    }
    std::copy(std::begin(h.wood_level), std::end(h.wood_level), std::begin(T.wood_level));
    T.centre.set(h.centre[0], h.centre[1], h.centre[2]);
    T.radius = h.radius;
    T.lo.set(h.lo[0], h.lo[1], h.lo[2]);
    T.hi.set(h.hi[0], h.hi[1], h.hi[2]);
    T.leaf_len = h.leaf_len;
    T.cluster_r = h.cluster_r;
    T.blob_r = h.blob_r;
    T.height = h.height;
    T.width = h.width;
    T.leaf_area = h.leaf_area;
    T.cut = h.cut;
    leaves = h.leaves;
    return true;
}

void cache_write(pcstr path, u64 hash, const Template& T, const xr_vector<u32>& elems, const xr_vector<u32>& axes, const xr_vector<u32>& aux,
    u32 leaves)
{
    CacheHeader h;
    h.hash = hash;
    for (u32 k = 0; k < kKinds; ++k)
    {
        h.counts[k] = T.count[k];
        h.firsts[k] = T.first[k];
    }
    std::copy(std::begin(T.wood_level), std::end(T.wood_level), std::begin(h.wood_level));
    h.centre[0] = T.centre.x;
    h.centre[1] = T.centre.y;
    h.centre[2] = T.centre.z;
    h.radius = T.radius;
    h.lo[0] = T.lo.x;
    h.lo[1] = T.lo.y;
    h.lo[2] = T.lo.z;
    h.hi[0] = T.hi.x;
    h.hi[1] = T.hi.y;
    h.hi[2] = T.hi.z;
    h.leaf_len = T.leaf_len;
    h.cluster_r = T.cluster_r;
    h.blob_r = T.blob_r;
    h.height = T.height;
    h.width = T.width;
    h.leaf_area = T.leaf_area;
    h.cut = T.cut;
    h.leaves = leaves;
    h.n_axes = u32(axes.size());
    h.n_elems = u32(elems.size());
    h.n_aux = u32(aux.size());
    // (Written beside and renamed over: a crash mid-write leaves no torn file under the real name.)
    string_path tmp;
    xr_sprintf(tmp, "%s.tmp", path);
    FILE* f = nullptr;
    if (fopen_s(&f, tmp, "wb") || !f)
        return;
    bool ok = fwrite(&h, sizeof(h), 1, f) == 1 && (axes.empty() || fwrite(axes.data(), 4, axes.size(), f) == axes.size()) &&
        (elems.empty() || fwrite(elems.data(), 4, elems.size(), f) == elems.size()) &&
        (aux.empty() || fwrite(aux.data(), 4, aux.size(), f) == aux.size());
    ok = fclose(f) == 0 && ok;
    if (!ok || !MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING))
        DeleteFileA(tmp);
}

// ======================================================================================================
// The population
// ======================================================================================================
class TreePopulation final : public Population
{
public:
    TreePopulation() : Population(kPopTrees) {}

    u32 preset{2};
    PresetColumns cols{};
    float R{};      // the billboards from here this frame (m)
    float lod{1.f}; // r__trees_lod_scale (QA)
    float detail{1.f}; // the preset's crown detail times r__trees_detail (QA): the crowns' leaf and wood floors divided by it
    s32 tier{-1};   // r__trees_force_tier (QA): 0 hulls .. 4 blobs, 5 the billboard, -1 by distance
    bool prepared{};
    u64 kind_pin{}; // QA: only this kind is upgraded
    // QA: the species every tree grows, by name (resolved at the level load). Plain characters: the population is a
    // static that outlives the string pool.
    string64 species_pin{};
    xr_vector<Placement> placements;
    xr_vector<Hull> hulls; // a template's collision
    xr_map<shared_str, Grown> grown;
    std::unordered_set<const dxRender_Visual*> replaced;
    xr_unordered_map<const dxRender_Visual*, u32> stand; // a stand-in -> its instance
    float elem_area[kTreeSpecies]{};
    xr_vector<u32> draws_view, draws_shadow;
    u64 t0{};
    // The billboards: the atlas pair, each template's cells, the facets' shader, the stock fill's shader and its cell
    // list, this frame's billboards.
    ref_rt bb_d, bb_nm;
    u32 bb_w{}, bb_h{}, bb_cell{};
    xr_vector<BbCell> bb;
    // The template of each cell set past the templates' own (their dead looks, in set order).
    xr_vector<u32> bb_dead;
    ref_shader s_bb, s_bb_copy;
    GpuBuffer bb_list_b;
    bool bb_ready{}, bb_cleared{};
    struct BbItem
    {
        float d;
        u32 inst;
        float alpha;
    };
    xr_vector<BbItem> bb_frame;
    xr_vector<BbItem> bb_sink[kFrameSinks];
    u32 bb_drawn{};

    // ---- SpeedTree models (docs/dead-air/TREES.md, "SpeedTree models") ----
    // A species' model whose name ends in .st9 is a SpeedTree model (meshes\da\trees\<name>), read at its first use; its
    // measures stay, its triangles go once its mesh is on the GPU.
    struct StModel
    {
        bool tried{}, ok{};
        da_st9::Model M;
        float height{}, crown_base{}, crown_r{};
        u32 bytes{};
        float read_ms{};
    };
    xr_map<shared_str, StModel> st_models;
    // A species' models this level (models_of): its grown ones and its SpeedTree ones, resolved at its first use.
    xr_vector<shared_str> wear[kTreeSpecies];
    bool wear_done[kTreeSpecies]{};
    // Every SpeedTree model of a species that reads takes the place of the grown models its st_replaces names; one
    // missing or refused keeps them all beside the ones that read.
    const xr_vector<shared_str>& models_of(u32 i)
    {
        if (wear_done[i])
            return wear[i];
        wear_done[i] = true;
        wear[i] = g_data.models[i];
        if (g_data.st_models[i].empty())
            return wear[i];
        bool all = true;
        for (const shared_str& name : g_data.st_models[i])
            if (st_name(name) && st_model(name))
                wear[i].push_back(name);
            else
            {
                all = false;
                if (!st_name(name))
                    Msg("! [trees] species %s: st_models names %s, not a .st9 file", g_data.species[i].name.c_str(), name.c_str());
            }
        if (!all)
        {
            Msg("! [trees] species %s: a SpeedTree model is missing or refused, the species keeps its grown models",
                g_data.species[i].name.c_str());
            return wear[i];
        }
        const xr_vector<shared_str>& out = g_data.st_replaces[i];
        wear[i].erase(std::remove_if(wear[i].begin(), wear[i].end(),
                          [&out](const shared_str& m) { return std::find(out.begin(), out.end(), m) != out.end(); }),
            wear[i].end());
        return wear[i];
    }
    // One GPU mesh a model and species, every template of them wearing it (a template's fit scales it in the instance's
    // record: its scale times fit). A level's wood and foliage each a run of the vertex buffer (vbase, vcount) and of the
    // index buffer (ifirst, icount: the wood's 32-bit indices from its run's first vertex). The foliage is one run of
    // vertices for every level, its leaves by rank, as the file has them and then each as one triangle: part p of a
    // level draws the first of them (leaf_first[p], leaf_i[p]: their indices, the file's or the triangles') - the leaves
    // its nearest tree wears (leaf_levels, by the preset's share; `leaves` and `scale` the level's nearest tree's); a
    // tree farther in the part drops the rest of its own in the vertex shader. The model's bounding sphere (model
    // space) for the view's cut.
    struct MeshLevel
    {
        u32 vbase[2]{}, vcount[2]{}, ifirst{}, icount{};
        u32 leaf_first[kStParts]{}, leaf_i[kStParts]{};
        u32 leaves{};
        float scale{1.f};
    };
    struct IndexRun
    {
        u32 first, count;
    };
    struct Mesh
    {
        shared_str name;
        u32 species{};
        u32 levels{};
        MeshLevel lv[kStLevels];
        // The leaves: the first one's record, their count, the file's leaves' indices - their first, the count of the
        // first k of them (leaf_n + 1 entries) - and the triangles' first (three a leaf), a leaf's mean length (model
        // space).
        u32 leaf0{}, leaf_n{}, quad_first{}, tri_first{};
        xr_vector<u32> leaf_idx;
        float leaf_len{};
        // The thinning at the preset (leaf_levels; r3\da_tree_mesh_leaf_vs.h): the leaves a tree wears at most, a tree's
        // scale s = max(1, u), u = thin_a * exp(thin_b * z), and the preset's growth of every leaf.
        float thin_n{}, thin_a{}, thin_b{}, thin_w{1.f};
        // z's range (the logarithm of the heights it spans) and a level's z where the level begins.
        static float z_range() { return -std::log(kStStep) * float(kStLevels + kStZTop); }
        static float level_z(u32 e) { return e ? float(e - 1 + kStZTop) / float(kStLevels + kStZTop) : 0.f; }
        // A level's part's z where it begins, and the part of a tree at z on the level.
        static float part_z(u32 e, u32 p) { return level_z(e) + (level_z(e + 1) - level_z(e)) * float(p) / float(kStParts); }
        static u32 part_of(u32 e, float z)
        {
            const float at = (z - level_z(e)) / (level_z(e + 1) - level_z(e)) * float(kStParts);
            return u32(std::clamp(at, 0.f, float(kStParts - 1)));
        }
        // The foliage of a pass that is not the view's on a level: as the next level begins (a shadow needs no leaf of
        // its own size), unmorphed.
        u32 pass_level(u32 level) const { return std::min(level + 1, levels - 1); }
        // The foliage's indices of a list's draw: the view's level's part, another pass's level.
        IndexRun leaf_run(u32 level, u32 part, bool view) const
        {
            const MeshLevel& L = lv[view ? level : pass_level(level)];
            return {L.leaf_first[view ? part : 0], L.leaf_i[view ? part : 0]};
        }
        // The thinning and the levels' leaves at the preset's share of them and its finest level's threshold (px): a
        // part draws what a tree at its beginning wears.
        void leaf_levels(float share, float top_px)
        {
            thin_n = share * float(leaf_n);
            thin_w = 1.f / std::sqrt(share);
            // (A leaf's length on the render of a tree at z 0 - px0 - over kStLeafPx.)
            const float px0 = leaf_len / std::max(height, 0.1f) * top_px * std::pow(kStStep, -float(kStZTop));
            thin_a = std::pow(std::max(px0 / kStLeafPx, 1e-3f), -kStLeafThin);
            thin_b = kStLeafThin * z_range();
            for (u32 e = 0; e < levels; ++e)
            {
                MeshLevel& L = lv[e];
                for (u32 p = 0; p < kStParts; ++p)
                {
                    // (The leaves worn whole and the shrinking ones past them, as the vertex shader counts them.)
                    const float u = thin_a * std::exp(thin_b * part_z(e, p));
                    const float worn = std::min(thin_n, thin_n * (1.f + kStThinEdge) / (u * u * (1.f + kStThinEdge / 3.f)));
                    const u32 n = leaf_n ? std::clamp(u32(std::ceil(worn)), 1u, leaf_n) : 0u;
                    const bool tri = px0 * std::exp(-z_range() * part_z(e, p)) < kStTriPx;
                    L.leaf_first[p] = tri ? tri_first : quad_first;
                    L.leaf_i[p] = leaf_idx.empty() ? 0u : tri ? n * 3 : leaf_idx[n];
                    if (!p)
                    {
                        L.leaves = n;
                        L.scale = std::max(1.f, u) * thin_w;
                    }
                }
            }
        }
        Fvector crown{}; // the crown's middle (model space)
        float height{};
        Fvector bound_c{};
        float bound_r{};
        // The level its billboard is baked from: the coarsest that still has every limb (the last but one of three and
        // more; the last's limbs are thinned for the far shadow cascade and the rain map).
        u32 bb_level() const { return levels > 2 ? levels - 2 : levels - 1; }
        // A draw's constants (r3\da_tree_mesh_vs.h): da_tree_mesh - the run's first vertex, the draw's first item, the
        // level, the first leaf's record; da_tree_mesh_b - the crown's middle and the height; a foliage draw's
        // da_tree_mesh_lod - the thinning (thin_n, thin_a, thin_b, thin_w).
        void constants(CBackend& cmd, u32 level, u32 kind, u32 item0) const
        {
            const MeshLevel& L = lv[level];
            cmd.set_c("da_tree_mesh", float(L.vbase[kind]), float(item0), float(level), float(leaf0));
            cmd.set_c("da_tree_mesh_b", crown.x, crown.y, crown.z, height);
            if (kind)
                cmd.set_c("da_tree_mesh_lod", thin_n, thin_a, thin_b, thin_w);
        }
    };
    xr_vector<Mesh> meshes;
    // What the meshes' thinning was made for (leaf_levels): the preset's share of the leaves and its finest level's
    // threshold.
    float mesh_thin[2]{};
    void mesh_thinning()
    {
        const float want[2] = {cols.st_leaves, kStPx[preset] / std::max(lod, 0.05f)};
        if (std::equal(want, want + 2, mesh_thin))
            return;
        std::copy(want, want + 2, mesh_thin);
        for (Mesh& M : meshes)
            M.leaf_levels(want[0], want[1]);
    }
    xr_vector<u32> tmpl_mesh; // a template's mesh (~0u: a grown tree)
    xr_vector<float> tmpl_fit; // a mesh template's fit (the model's metres to the template's)
    MeshShaders s_mesh;
    bool mesh_shaders_tried{}, mesh_shaders_ok{};
    GpuBuffer mesh_v_b, mesh_leaf_b, mesh_item_b, mesh_light_b;
    VertexStagingBuffer mesh_vb;
    IndexStagingBuffer mesh_ib;
    ref_geom mesh_geom;
    // The frame's draws of the meshes: an item a tree in a list (a pass or a shadowed light, its mesh, level and flags,
    // list_of), its record and its word (item_word: its morph toward the next level, its fade into the billboard); the
    // lists' runs of the item buffer once sorted.
    struct MeshItem
    {
        u32 list, rec, word;
    };
    struct MeshRange
    {
        u32 list, first, count;
    };
    xr_vector<MeshItem> mesh_frame, mesh_sink[kFrameSinks], light_items;
    xr_vector<MeshRange> mesh_ranges, light_ranges;
    xr_vector<u32> light_words;
    xr_vector<const void*> mesh_lights;
    u32 mesh_lights_frame{~0u}, light_from{}, light_sorted{};
    u32 mesh_pass_n[kPasses]{};
    // r__trees_stats: the view's mesh trees and triangles a level, the sun cascades' triangles, the shadowed lights'
    // triangles, the mesh trees standing as their billboards and the ones in the band this frame.
    u32 mesh_seen[kStLevels]{}, mesh_tris[kStLevels]{}, mesh_cascade_tris[kCascades]{}, mesh_light_tris{}, mesh_bb{}, mesh_band{};

    void merge_sink(u32 k) override
    {
        bb_frame.insert(bb_frame.end(), bb_sink[k].begin(), bb_sink[k].end());
        bb_sink[k].clear();
        for (const MeshItem& it : mesh_sink[k])
            if (const u32 rec = frame_slot[it.rec]; rec != ~0u)
            {
                mesh_frame.push_back({it.list, rec, it.word});
                ++mesh_pass_n[list_slot(it.list)];
            }
        mesh_sink[k].clear();
    }

    pcstr name() const override { return "trees"; }
    float reach() const override { return std::max(R, latch().far_plane); }
    // (Past R a tree with a billboard is its billboard alone: no record.)
    bool needs_record(u32 i, float d) const override { return tier >= 0 ? tier < 5 || !has_bb(i) : d < R || !has_bb(i); }
    // (A template's billboard once its cells hold its views: the first frame's trees keep their blobs. A tree standing
    // dead among living ones takes its template's dead look: none, or no room for it, and it keeps its blobs.)
    bool has_bb(u32 i) const
    {
        const Instance& I = instances[i];
        const u32 t = I.tmpl;
        if (!bb_ready || t >= bb.size() || !bb[t].placement)
            return false;
        const BbCell& B = bb[t];
        return I.dead && !B.dead_look ? B.dead_set != ~0u && B.dead_filled : B.filled;
    }
    // The atlas pair's levels with the bake: a cell's chain down to its texel.
    u32 bb_mips() const
    {
        u32 n = 1;
        while ((bb_cell >> (n - 1)) > 1)
            ++n;
        return n;
    }
    u32 frame_cascades() const override { return cols.cascades; }
    bool wanted() const override { return ps_r__trees != 0; }
    bool pending() const override { return prepared; }
    const xr_vector<u32>& view_draws() const override { return draws_view; }
    const xr_vector<u32>& shadow_draws() const override { return draws_shadow; }
    void apply_preset(u32 p) override { preset = std::min(p, 4u); }

    void frame_begin() override
    {
        cols = kPresets[preset];
        lod = ps_r__trees_lod_scale;
        mesh_thinning();
        detail = cols.crown * ps_r__trees_detail;
        cols.leaf_kpx = std::max(cols.kpx, cols.leaf_kpx / detail);
        // (QA r__trees_far_detail: the thinned leaves' and the clusters' tiers ending at a smaller leaf.)
        cols.leaf_px /= ps_r__trees_far_detail;
        cols.clu_px /= ps_r__trees_far_detail;
        tier = ps_r__trees_force_tier;
        // The billboard's distance: where the reference tree stands the preset's pixels tall on the render (the
        // upscaler's input) - a blob tier on to 360 m drew a hundred trees' trunks and blobs for a few pixels.
        R = kBbTreeHeight * latch().px_per_m / cols.bb_px * lod;
        bb_frame.clear();
        mesh_frame.clear();
        std::fill(std::begin(mesh_pass_n), std::end(mesh_pass_n), 0u);
    }

    bool skip_draw(u32 d, u32 pass) const override
    {
        // QA (r__dbg_trees): 1 the wood of sixteen sides and more (the trunks and main limbs near), 4 the rest of the
        // wood, 8 the leaves, 32 the blooms, 64 the clusters, 128 the blobs, 512 every shadow map and the rain map (256 the
        // billboards: render_extra; 1024 .. 8192 the trees by their tier: view).
        static constexpr u32 kDbgBit[drCount] = {4, 8, 8, 8, 32, 64, 128, 8, 8, 8, 4, 8, 1, 1, 4};
        return (ps_r__dbg_trees & kDbgBit[d]) || (pass && (ps_r__dbg_trees & 512));
    }

    // The near cascade's and the local lights' clusters (a far crown's past the leaves' 22 m) at two thirds, the middle
    // cascade's at two fifths, the far one's blobs at a half: a crown's clusters stack ten deep along the sun, the middle
    // map's texels each shaded as often - their cover made up, the light through them the same (QA: r__dbg_trees 16384
    // all).
    static float shadow_thin(u32 pass)
    {
        return (ps_r__dbg_trees & 16384) ? 1.f : (pass == 1 ? 0.67f : (pass == 2 ? 0.4f : (pass == 3 ? 0.5f : 1.f)));
    }

    // The view's clusters and blobs by their size on the screen: all from 12 px (a cluster) or 18 px (a blob), three
    // fifths at 4 and 6 px and under - a far crown's parts stood three and four deep, every pixel shaded as often; the
    // outer ones kept (they go by importance), their cover made up (QA: r__dbg_trees 16384 all).
    static float view_thin(float size_px, float full_px)
    {
        return (ps_r__dbg_trees & 16384) ? 1.f : std::clamp(0.6f + 0.4f * (size_px - full_px / 3.f) / (full_px * 2.f / 3.f), 0.6f, 1.f);
    }

    void fill_tables(float day, Fvector4* tables) override
    {
        for (u32 s = 0; s < kTreeSpecies; ++s)
        {
            if (!g_data.species[s].used)
                continue;
            fill_profile(g_data.species[s], elem_area[s], &tables[(kShrubSpecies + s) * kProfF4]);
            fill_season(g_data.species[s], day, &tables[kTabSeas + (kShrubSpecies + s) * kSeasF4], g_data.young_lead);
        }
    }

    void replaced_visuals(xr_vector<dxRender_Visual*>& out) const override
    {
        if (!detached)
            return;
        out.reserve(out.size() + replaced.size());
        for (const dxRender_Visual* v : replaced)
            out.push_back(const_cast<dxRender_Visual*>(v));
    }

    bool stand_in(const dxRender_Visual* visual, u32& species, u32& tmpl, bool& dead) const override
    {
        const auto it = stand.find(visual);
        if (it == stand.end())
            return false;
        const Instance& I = instances[it->second];
        species = I.species;
        tmpl = I.tmpl;
        // (A Red Forest pine's red stock cards are its red needles all year.)
        dead = I.dead || I.red;
        return true;
    }

    // ---- Level load ----
    const Grown* grown_model(const shared_str& name)
    {
        Grown& e = grown[name];
        if (e.tried)
            return e.ok ? &e : nullptr;
        e.tried = true;
        string_path file;
        xr_sprintf(file, "da" DELIMITER "trees" DELIMITER "%s.dtgr", name.c_str());
        IReader* r = FS.r_open("$game_meshes$", file);
        if (!r)
        {
            Msg("! [trees] grown tree %s not found", file);
            return nullptr;
        }
        pcstr why = nullptr;
        e.ok = da_shrub::read_grown(r->pointer(), size_t(r->length()), e.G, &why);
        if (e.ok)
            e.crown = da_shrub::grown_crown(e.G);
        e.hash = fnv(r->pointer(), size_t(r->length()));
        FS.r_close(r);
        if (!e.ok)
            Msg("! [trees] grown tree %s: %s", file, why ? why : "unreadable");
        return e.ok ? &e : nullptr;
    }

    static bool st_name(const shared_str& name)
    {
        const size_t n = name.size();
        return n > 4 && !xr_stricmp(name.c_str() + n - 4, ".st9");
    }

    StModel* st_model(const shared_str& name)
    {
        StModel& e = st_models[name];
        if (e.tried)
            return e.ok ? &e : nullptr;
        e.tried = true;
        if (!mesh_shaders_tried)
        {
            mesh_shaders_tried = true;
            mesh_shaders_ok = create_mesh_shaders(s_mesh);
        }
        if (!mesh_shaders_ok)
        {
            Msg("! [trees] st9 %s refused: the shaders of the SpeedTree models are missing", name.c_str());
            return nullptr;
        }
        string_path file;
        xr_sprintf(file, "da" DELIMITER "trees" DELIMITER "%s", name.c_str());
        const u64 t_read = CPU::QPC();
        IReader* r = FS.r_open("$game_meshes$", file);
        if (!r)
        {
            Msg("! [trees] st9 %s refused: %s not found", name.c_str(), file);
            return nullptr;
        }
        std::string why;
        e.ok = da_st9::read(r->pointer(), size_t(r->length()), e.M, &why);
        FS.r_close(r);
        e.read_ms = float(CPU::QPC() - t_read) * 1000.f / float(CPU::qpc_freq);
        if (e.ok && e.M.hi.y <= 0.5f)
        {
            e.ok = false;
            why = "the model is under half a metre tall";
        }
        if (e.ok && e.M.lods.size() > kStLevels)
            e.M.lods.resize(kStLevels);
        if (!e.ok)
        {
            Msg("! [trees] st9 %s refused: %s", name.c_str(), why.empty() ? "unreadable" : why.c_str());
            e.M = {};
            return nullptr;
        }
        e.height = e.M.hi.y;
        e.crown_base = e.M.crown_base;
        e.crown_r = 0.5f * e.M.crown_width;
        return &e;
    }

    // A species' model's height, the height its crown starts at and its crown's radius (model space): a grown tree's or a
    // SpeedTree model's (false: it cannot be read).
    bool measures(const shared_str& name, float& H, float& base, float& radius)
    {
        if (st_name(name))
        {
            const StModel* S = st_model(name);
            if (!S)
                return false;
            H = S->height;
            base = S->crown_base;
            radius = S->crown_r;
            return true;
        }
        const Grown* G = grown_model(name);
        if (!G || G->G.bmax.y <= 0.5f)
            return false;
        H = G->G.bmax.y;
        base = G->crown.base;
        radius = G->crown.radius;
        return true;
    }

    // The grown tree that stands for a kind in a species: of the species' models the one nearest the kind in height (h,
    // model space) and in its crown's form - the share of its height the crown starts at, its span over its height - (of
    // two as near, two seeds of one size, the template's own pick by its salt), its height the kind's within kFitScale of
    // the model's.
    bool pick_model(const Kind& K, u64 salt, u32 species, float h, u32& variant, float& height)
    {
        float best = 1e9f;
        xr_vector<std::pair<float, u32>> fit;
        for (u32 v = 0; v < models_of(species).size(); ++v)
            if (float H, base, radius; measures(models_of(species)[v], H, base, radius))
            {
                float d = std::abs(std::log(h / H));
                if (K.crown_base > 0.f && K.h > 0.5f)
                    d += 0.6f * std::abs(K.crown_base / K.h - base / H);
                if (K.span > 0.f && K.h > 0.5f && radius > 0.05f)
                    d += 0.3f * std::abs(std::log(0.5f * K.span / K.h / (radius / H)));
                fit.emplace_back(d, v);
                best = std::min(best, d);
            }
        if (fit.empty())
            return false;
        xr_vector<u32> alike;
        for (const auto& [d, v] : fit)
            if (d <= best + 0.08f)
                alike.push_back(v);
        variant = alike[u32(salt ^ (salt >> 29)) * 2654435761u % alike.size()];
        float H, base, radius;
        measures(models_of(species)[variant], H, base, radius);
        height = std::clamp(h, H * kFitScale[0], H * kFitScale[1]);
        return true;
    }

    // Every stock tree of the level the shrubs did not take: the census's FLODs whose content the data names a TREE or
    // a YOUNG tree; each one placement on its exact transform (rotation, the uneven scale, the tilt, the translation), its
    // wind root (a part with foliage), its baked light.
    void collect_placements()
    {
        Census& C = census();
        u32 known = 0, stock = 0, lying = 0, tiny = 0;
        const float sbc = ps_r__Tree_SBC * 1.3333f;
        for (u32 ci = 0; ci < C.candidates.size(); ++ci)
        {
            const Candidate& c = C.candidates[ci];
            if (c.taken != ~0u)
                continue;
            const u64 key = kind_of(C, c, g_data.kinds, g_data.families);
            if (!key)
                continue;
            ++known;
            const Kind& k = g_data.kinds.find(key)->second;
            if (k.cls != tcTree && k.cls != tcYoung)
            {
                ++stock;
                continue;
            }
            if (kind_pin && key != kind_pin)
                continue;
            // A tree lying on the ground stays the stock dead wood: a grown one would stand on its transform and sway.
            if (C.parts[c.parts[0]].visual->lying())
            {
                ++lying;
                continue;
            }
            // (Every part of a stock tree shares its wind root: the first stands for them.)
            const FTreeVisual* first = C.parts[c.parts[0]].visual;
            const Fmatrix& xf = first->world();
            const float det = det3(xf);
            if (std::cbrt(std::abs(det)) < g_data.min_scale)
            {
                ++tiny;
                continue;
            }
            Placement P;
            P.candidate = ci;
            P.parent = c.parent;
            P.flod = c.flod;
            P.kind = key;
            P.k = &k;
            P.xf = xf;
            P.wind = first;
            P.top = std::max(first->wind_height(), 1.f);
            // The static lighting the stock tree shader gives a vertex at mid height (hemi x H_MODELS), as the shrubs'.
            const FTreeVisualColors col = P.wind->colors();
            P.hemi = std::clamp(sbc * (col.scale.w * 0.7f + col.bias.w) * 1.4f, 0.f, 1.f);
            P.sun = std::clamp(sbc * (col.sun_scale * 0.7f + col.sun_bias), 0.f, 1.f);
            // The world's vertical in the model: past max_tilt_graft a template's limbs turn to its bucket's (eight headings
            // by fifteen degrees of tilt), so a leaning tree's crown still stands up toward the light.
            Fvector up = model_dir(xf, Fvector{0.f, 1.f, 0.f});
            up.normalize_safe();
            if (const float tilt = rad2deg(std::acos(std::clamp(up.y, -1.f, 1.f))); tilt > g_data.max_tilt_graft)
            {
                const u32 t = std::min(u32(std::lround(tilt / 15.f)), 6u);
                const u32 a = u32(std::lround(std::atan2(up.z, up.x) / (PI / 4.f)) + 8) & 7u;
                P.bucket = 1 + t * 8 + a;
                const float T = deg2rad(15.f * float(t)), A = float(a) * (PI / 4.f);
                P.up = da_shrub::v3(std::sin(T) * std::cos(A), std::cos(T), std::sin(T) * std::sin(A));
            }
            // A dead tree stands bare and grey; the Red Forest's dead pines keep their rust-red needles all year. A sapling
            // (a YOUNG model, a sapling kind) is wholly young; a tree by its height between the policy's young heights.
            P.red = k.dead && k.red;
            P.dead = k.dead && !k.red;
            P.youth = (k.sapling || k.cls == tcYoung) ? 1.f
                                                       : std::clamp((g_data.young_h[1] - P.top) / (g_data.young_h[1] - g_data.young_h[0]), 0.f, 1.f);
            placements.push_back(P);
        }
        Msg("* [trees] %u FLODs of tree parts, %u stock trees of the data: %u placements, %u kept stock by class, %u lying, "
            "%u too small",
            u32(C.candidates.size()), known, u32(placements.size()), stock, lying, tiny);
    }

    // A species' heights in the world (m): its shortest grown tree's within kFitScale to its tallest's and a sixth more (a
    // stock tree keeps its height in it: a box elder or an apple does not grow to thirty metres).
    std::pair<float, float> species_heights(u32 species)
    {
        float lo = 1e9f, hi = 0.f;
        for (const shared_str& name : models_of(species))
            if (float H, base, radius; measures(name, H, base, radius))
            {
                lo = std::min(lo, H * kFitScale[0]);
                hi = std::max(hi, H * 1.15f);
            }
        return {lo, hi};
    }
    // Whether a species' grown trees reach a stock tree's height in the world (m), a tenth under allowed.
    bool reaches(u32 species, float h)
    {
        const auto [lo, hi] = species_heights(species);
        return hi > 0.f && h >= lo * 0.9f && h <= hi;
    }
    // The community the level's habitat trees take ([tree_levels]; -1 none).
    s32 level_community()
    {
        if (!g_pGameLevel)
            return -1;
        for (const auto& [name, comm] : g_data.level_comm)
            if (!xr_stricmp(name.c_str(), g_pGameLevel->name().c_str()))
                return comm;
        return -1;
    }

    // The placements' species: a habitat's tree one of its kind's species on the level - up to kinds_per_level_species
    // of the level's own community (a thick-trunked kind that community's thick-trunked trees) drawn by their shares
    // without repeats by the kind's hash, of those whose grown trees reach its trees' middle height, else of any (a cap
    // by draw keeps the community's lesser species standing somewhere on the level, where one by count left every kind
    // its three commonest) -, by share, whatever its stock look (the stock model gives it its place, size and crown's form
    // alone), of those whose grown trees reach the stock tree's height, else any; another the kind's own species, else
    // its community's (the Red Forest's for the red stock, else the grass community under the root, else the class's) by
    // share: of those of the kind's look (a conifer or not) whose grown trees reach the stock tree's height, else of its
    // look, else any; a share of them standing dead; at most
    // kinds_per_level_species species a kind on the level (the rest take the kind's most frequent of the same look
    // whose grown trees reach their height, else of the same look).
    void pick_species()
    {
        const s32 pinned = species_pin[0] ? species_by_name(species_pin) : -1;
        if (species_pin[0] && pinned < 0)
            Msg("! [trees] species pin: no species '%s'", species_pin);
        const s32 lc = level_community();
        s32 lc_thick = -1;
        if (lc >= 0)
        {
            string128 name;
            xr_sprintf(name, "%s_thick", g_data.communities[lc].name.c_str());
            lc_thick = community_by_name(name);
        }
        struct Local
        {
            const Kind* k;
            xr_vector<float> tops;
            xr_vector<s32> set;
        };
        std::map<u64, Local> locals;
        if (lc >= 0)
            for (const Placement& P : placements)
                if (P.k->habitat)
                {
                    Local& L = locals[P.kind];
                    L.k = P.k;
                    L.tops.push_back(P.top);
                }
        for (auto& [kind, L] : locals)
        {
            std::nth_element(L.tops.begin(), L.tops.begin() + L.tops.size() / 2, L.tops.end());
            const float mid = L.tops[L.tops.size() / 2];
            const Community& C = g_data.communities[L.k->thick && lc_thick >= 0 ? lc_thick : lc];
            u32 h = u32(kind ^ (kind >> 32)) * 2654435761u;
            for (u32 pass = 0; pass < 2; ++pass)
                while (L.set.size() < g_data.kinds_per_level_species)
                {
                    float w[16]{}, total = 0.f;
                    u32 last = 0;
                    for (u32 i = 0; i < C.count; ++i)
                        if (std::find(L.set.begin(), L.set.end(), s32(C.species[i])) == L.set.end() &&
                            (pass || reaches(C.species[i], mid)))
                        {
                            w[i] = C.share[i];
                            total += w[i];
                            last = i;
                        }
                    if (total <= 0.f)
                        break;
                    h = h * 1664525u + 1013904223u;
                    float x = hash01(h) * total;
                    u32 pick = last;
                    for (u32 i = 0; i < C.count; ++i)
                        if (w[i] > 0.f && (x -= w[i]) <= 0.f)
                        {
                            pick = i;
                            break;
                        }
                    L.set.push_back(s32(C.species[pick]));
                }
        }
        for (Placement& P : placements)
        {
            const Kind& k = *P.k;
            const bool local = k.habitat && lc >= 0;
            P.species = pinned >= 0 ? pinned : local ? -1 : k.species;
            if (P.species >= 0)
                continue;
            const u32 h = pos_hash(P.xf.c);
            s32 comm = !local ? k.community : k.thick && lc_thick >= 0 ? lc_thick : lc;
            if (comm < 0 && k.red)
                comm = g_data.red_comm;
            if (comm < 0)
            {
                const s32 gc = da_grass_community_at(P.xf.c.x, P.xf.c.z);
                comm = gc >= 0 && gc < 16 ? g_data.grass_comm[gc] : -1;
            }
            if (comm < 0)
                comm = g_data.class_comm[k.cls];
            if (comm < 0 || !g_data.communities[comm].used)
                continue;
            const Community& C = g_data.communities[comm];
            const float height = P.top;
            const xr_vector<s32>* set = local ? &locals[P.kind].set : nullptr;
            for (u32 pass = 0; pass < 3 && P.species < 0; ++pass)
            {
                float total = 0.f, w[16]{};
                for (u32 i = 0; i < C.count; ++i)
                {
                    const Species& S = g_data.species[C.species[i]];
                    if (set ? std::find(set->begin(), set->end(), s32(C.species[i])) == set->end()
                            : pass < 2 && conifer_species(S) != k.conifer)
                        continue;
                    if (pass == 0 && !reaches(C.species[i], height))
                        continue;
                    w[i] = C.share[i];
                    total += w[i];
                }
                float x = hash01(h) * total;
                for (u32 i = 0; i < C.count && total > 0.f; ++i)
                {
                    x -= w[i];
                    if (w[i] > 0.f && x <= 0.f)
                    {
                        P.species = s32(C.species[i]);
                        break;
                    }
                }
            }
        }
        // At most kinds_per_level_species species templates a kind on the level.
        std::map<u64, std::map<s32, u32>> per_kind;
        for (const Placement& P : placements)
            if (P.species >= 0)
                ++per_kind[P.kind][P.species];
        for (auto& [kind, counts] : per_kind)
        {
            if (counts.size() <= g_data.kinds_per_level_species)
                continue;
            xr_vector<std::pair<u32, s32>> ranked;
            for (const auto& [s, n] : counts)
                ranked.emplace_back(n, s);
            std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            ranked.resize(g_data.kinds_per_level_species);
            for (Placement& P : placements)
            {
                if (P.kind != kind || P.species < 0)
                    continue;
                if (std::any_of(ranked.begin(), ranked.end(), [&P](const auto& r) { return r.second == P.species; }))
                    continue;
                const bool conifer = conifer_species(g_data.species[P.species]);
                const float height = P.top;
                s32 to = -1, look = -1;
                for (const auto& r : ranked)
                {
                    if (conifer_species(g_data.species[r.second]) != conifer)
                        continue;
                    if (look < 0)
                        look = r.second;
                    if (reaches(u32(r.second), height))
                    {
                        to = r.second;
                        break;
                    }
                }
                P.species = to >= 0 ? to : look >= 0 ? look : ranked.front().second;
            }
        }
        for (Placement& P : placements)
            if (P.species >= 0 && !P.red)
                P.dead = P.dead || hash01(pos_hash(P.xf.c) ^ 0x5bd1e995u) < g_data.species[P.species].dead;
    }

    // The templates the placements need (a kind, a species and a tilt bucket: the species' grown tree fitted to the kind),
    // made on the task pool or read back from the disk cache, packed; the instances on the placements' exact transforms. A
    // kind whose species has no grown tree stays stock.
    bool build()
    {
        meshes.clear();
        using TKey = std::tuple<u64, s32, u32>;
        std::map<TKey, u32> tmpl_of;
        struct Job
        {
            u64 kind;
            u32 species;
            const Kind* k;
            const Grown* model;
            // (A SpeedTree model's template: its model and the fit of its height to the kind's.)
            const StModel* st;
            float fit;
            u32 variant, bucket;
            da_shrub::V3 up;
            float height;
            u32 seed, leaf_cap;
            u64 hash;
            string_path path;
            Template meta;
            xr_vector<u32> elems, axes, aux;
            u32 leaves{};
            bool ok{}, cached{};
            Hull hull;
        };
        xr_vector<Job> jobs;
        // A template's tallest placement: one height serves all of them, each keeping its own scale, so the species'
        // tallest bounds the tallest of them, whatever order the level lists them in.
        std::map<TKey, float> tallest;
        for (const Placement& P : placements)
            if (P.species >= 0)
            {
                float& top = tallest[TKey{P.kind, P.species, P.bucket}];
                top = std::max(top, P.top);
            }
        for (Placement& P : placements)
        {
            if (P.species < 0)
                continue;
            const TKey key{P.kind, P.species, P.bucket};
            auto it = tmpl_of.find(key);
            if (it == tmpl_of.end())
            {
                Job j{};
                j.kind = P.kind;
                j.species = u32(P.species);
                j.k = P.k;
                j.bucket = P.bucket;
                j.up = P.up;
                // (The stock model's height, within the species' in the world: the placement's scale stays its own.)
                const float top = tallest[key];
                const float h = P.k->h > 0.5f ? P.k->h : top;
                const float hi = species_heights(j.species).second;
                const float want = hi > 0.f && top > hi ? h * hi / top : h;
                if (!pick_model(*P.k, P.kind ^ (u64(P.bucket) << 40), j.species, want, j.variant, j.height))
                {
                    tmpl_of.emplace(key, ~0u);
                    continue;
                }
                if (const shared_str& name = models_of(j.species)[j.variant]; st_name(name))
                {
                    j.st = st_model(name);
                    j.fit = j.height / j.st->height;
                }
                else
                    j.model = grown_model(name);
                j.seed = u32(P.kind ^ (P.kind >> 32)) * 2654435761u + u32(P.species) * 7919u + P.bucket * 104729u;
                it = tmpl_of.emplace(key, u32(jobs.size())).first;
                jobs.push_back(std::move(j));
            }
            P.tmpl = it->second;
        }
        if (jobs.empty())
            return true;
        // The level's leaf budget shared among its templates by what each asks (its crown's leaf area over its species'
        // element): the small ones take theirs, the large ones share the rest alike - one cap for all left a forty-metre
        // spruce a twentieth of its needles while a sapling's share went unused; a dead tree's species, its leaves never
        // drawn, its far parts' frame at 16k. Each cap in steps (a quarter of its power of two: a template keeps its disk
        // cache while the others move a little); the lower presets a share of the budget, their GPUs' memory and vertices
        // (from the next level load).
        constexpr double kBudgetShare[] = {0.35, 0.5, 0.7, 0.85, 1.0};
        const double budget = kLeafBudget * kBudgetShare[std::min(preset, 4u)];
        xr_vector<u32> need(jobs.size());
        g_pGamePersistent->LoadInBackground([&jobs, &need] {
            xr_parallel_for(TaskRange<size_t>(0, jobs.size(), 1), [&jobs, &need](const TaskRange<size_t>& range) {
                for (size_t i = range.begin(); i != range.end(); ++i)
                {
                    if (!jobs[i].model)
                        continue;
                    const Species& S = g_data.species[jobs[i].species];
                    const bool leafless = S.name.size() > 5 && (strstr(S.name.c_str(), "_dead") || strstr(S.name.c_str(), "_char"));
                    // (A grown tree asks for its own leaves, with the generator's margin.)
                    const u32 n = u32(double(jobs[i].model->G.leaves.size()) * 1.1);
                    need[i] = leafless ? std::min(n, 16000u) : n;
                }
            });
        });
        {
            xr_vector<u32> order(jobs.size());
            std::iota(order.begin(), order.end(), 0u);
            std::sort(order.begin(), order.end(), [&need](u32 a, u32 b) { return need[a] < need[b]; });
            double rest = budget;
            for (u32 k = 0; k < order.size(); ++k)
            {
                // (A SpeedTree model's leaves are its file's: no share of the budget.)
                if (!jobs[order[k]].model)
                    continue;
                const double fair = rest / double(order.size() - k);
                double c = std::clamp(std::min(double(need[order[k]]), fair), 4000.0, 640000.0);
                // (Down to a quarter step of its power of two; a grown tree that fits keeps every leaf of its file.)
                if (double(need[order[k]]) > c)
                {
                    const double step = std::exp2(std::floor(std::log2(c))) / 4.0;
                    c = std::max(std::floor(c / step) * step, 4000.0);
                }
                jobs[order[k]].leaf_cap = u32(c);
                rest = std::max(rest - c, 0.0);
            }
            // (A need carries the generator's 1.1 margin: a template holds its whole leaf area from need / 1.1. A dead or
            // charred species draws no leaves.)
            u32 capped = 0;
            double least = 1.0;
            for (u32 i = 0; i < jobs.size(); ++i)
            {
                const auto& name = g_data.species[jobs[i].species].name;
                if (!jobs[i].model || (name.size() > 5 && (strstr(name.c_str(), "_dead") || strstr(name.c_str(), "_char"))))
                    continue;
                const double share = double(jobs[i].leaf_cap) * 1.1 / double(need[i]);
                if (share < 1.0)
                {
                    ++capped;
                    least = std::min(least, share);
                }
            }
            if (capped)
                Msg("* [trees] the leaf budget holds %u of %u templates under their species' leaf area (the least at %.0f %% of it)",
                    capped, u32(jobs.size()), least * 100.0);
        }
        string_path dir;
        FS.update_path(dir, "$app_data_root$", "cache" DELIMITER "trees" DELIMITER);
        VerifyPath(dir);
        // (The cache of the generator's other versions: no template asks for it again.)
        {
            string_path mask;
            xr_strcpy(mask, dir);
            xr_strcat(mask, "*.bin");
            char keep[16];
            xr_sprintf(keep, "_%u.bin", kGenVer);
            WIN32_FIND_DATAA fd;
            if (const HANDLE h = FindFirstFileA(mask, &fd); h != INVALID_HANDLE_VALUE)
            {
                do
                {
                    const size_t ln = xr_strlen(fd.cFileName), lk = xr_strlen(keep);
                    if (ln < lk || xr_strcmp(fd.cFileName + ln - lk, keep))
                    {
                        string_path p;
                        xr_strcpy(p, dir);
                        xr_strcat(p, fd.cFileName);
                        DeleteFileA(p);
                    }
                } while (FindNextFileA(h, &fd));
                FindClose(h);
            }
        }
        for (Job& j : jobs)
        {
            if (!j.model)
                continue;
            const u64 parts[] = {g_data.species_hash[j.species], j.model->hash, j.kind, u64(j.variant), u64(std::bit_cast<u32>(j.height)),
                u64(std::bit_cast<u32>(j.k->crown_base)) | u64(std::bit_cast<u32>(j.k->span)) << 32, u64(j.bucket),
                fnv(j.k->trunk.data(), j.k->trunk.size() * sizeof(da_shrub::V3)), u64(j.leaf_cap), u64(kGenVer), u64(sizeof(CacheHeader))};
            j.hash = fnv(parts, sizeof(parts));
            cache_path(j.path, j.kind, g_data.species[j.species].name.c_str(), j.hash);
        }
        // The fit of a template's grown tree: the kind's crown and trunk line at the template's height, its bucket's vertical.
        const auto fit_of = [](const Job& j, xr_vector<da_shrub::V3>& line) {
            const float r = j.k->h > 0.5f ? j.height / j.k->h : 1.f;
            line.resize(j.k->trunk.size());
            for (size_t i = 0; i < line.size(); ++i)
                line[i] = j.k->trunk[i] * r;
            da_shrub::GrownFit f;
            f.height = j.height;
            f.crown_base = j.k->crown_base * r;
            f.span = j.k->span * r;
            f.up = j.up;
            f.trunk = line.data();
            f.n = u32(line.size());
            f.crown = j.model->crown;
            return f;
        };
        // (Files and arithmetic only: the loading screen keeps being drawn meanwhile.)
        g_pGamePersistent->LoadInBackground([&jobs, &fit_of] {
            xr_parallel_for(TaskRange<size_t>(0, jobs.size(), 1), [&jobs, &fit_of](const TaskRange<size_t>& range) {
                for (size_t i = range.begin(); i != range.end(); ++i)
                {
                    Job& j = jobs[i];
                    // A SpeedTree model's template: its box and measures at its fit, its collision; its mesh is its model's.
                    if (j.st)
                    {
                        const da_st9::Model& M = j.st->M;
                        make_hull(M, j.fit, j.hull);
                        Template& T = j.meta;
                        T.height = j.st->height * j.fit;
                        T.width = 2.f * j.st->crown_r * j.fit;
                        T.lo = Fvector{M.lo.x, M.lo.y, M.lo.z}.mul(j.fit);
                        T.hi = Fvector{M.hi.x, M.hi.y, M.hi.z}.mul(j.fit);
                        T.centre.add(T.lo, T.hi).mul(0.5f);
                        T.radius = T.lo.distance_to(T.hi) * 0.5f;
                        j.ok = true;
                        continue;
                    }
                    xr_vector<da_shrub::V3> line;
                    const da_shrub::GrownFit fit = fit_of(j, line);
                    {
                        da_shrub::GrownWood wood;
                        wood.axes = j.model->G.axes;
                        wood.points = j.model->G.points;
                        da_shrub::fit_grown(wood, fit);
                        make_hull(wood, j.hull);
                    }
                    if ((j.cached = cache_read(j.path, j.hash, j.meta, j.elems, j.axes, j.aux, j.leaves)))
                    {
                        j.ok = true;
                        continue;
                    }
                    // (A torn or stale file may have filled part of them.)
                    j.elems.clear();
                    j.axes.clear();
                    j.aux.clear();
                    da_shrub::Template T;
                    da_shrub::GrownWood W = j.model->G;
                    da_shrub::fit_grown(W, fit);
                    da_shrub::generate_grown(g_data.species[j.species].arch, W, j.seed, j.leaf_cap, T);
                    pack_tree(T, j.meta, j.elems, j.axes, j.aux, j.seed);
                    j.leaves = u32(T.leaves.size());
                    j.ok = true;
                    cache_write(j.path, j.hash, j.meta, j.elems, j.axes, j.aux, j.leaves);
                }
            });
        });
        // One element, axis and aux buffer for the level's trees.
        xr_vector<u32> elems, axes, aux;
        templates.assign(jobs.size(), Template{});
        hulls.resize(jobs.size());
        for (u32 i = 0; i < jobs.size(); ++i)
            hulls[i] = std::move(jobs[i].hull);
        u32 cached = 0;
        double e_area[kTreeSpecies]{}, e_count[kTreeSpecies]{};
        for (u32 i = 0; i < jobs.size(); ++i)
        {
            const Job& j = jobs[i];
            Template& T = templates[i];
            T = j.meta;
            // (The trunk's radius at its root and the top of the wood on the collision: the hull's.)
            for (const Fvector4& r : hulls[i].rings)
                T.climb_top = std::max(T.climb_top, r.y);
            T.trunk_r = hulls[i].rings.empty() ? 0.f : hulls[i].rings[0].w;
            T.species = kShrubSpecies + j.species;
            T.kind = j.kind;
            T.model = j.variant;
            T.axis_first = u32(axes.size() / 8);
            T.axis_count = u32(j.axes.size() / 8);
            T.aux_first = u32(aux.size() / 8);
            const u32 base = u32(elems.size() / 8);
            for (u32 k = 0; k < kKinds; ++k)
                T.first[k] += base;
            elems.insert(elems.end(), j.elems.begin(), j.elems.end());
            axes.insert(axes.end(), j.axes.begin(), j.axes.end());
            aux.insert(aux.end(), j.aux.begin(), j.aux.end());
            cached += j.cached ? 1u : 0u;
            e_area[j.species] += T.leaf_area;
            e_count[j.species] += double(j.leaves);
        }
        for (u32 s = 0; s < kTreeSpecies; ++s)
            elem_area[s] = e_count[s] > 0.0 ? float(e_area[s] / e_count[s]) : 0.f;
        build_on_tables(*this, elems);
        // (Every junction record lies inside its template's aux range, finite and within reach of its box, and the
        // junction table names records that are there: a stale record would throw a branch's foot across the sky. A
        // template that fails leaves its trees stock.)
        {
            u32 checked = 0, bad = 0;
            xr_vector<u8> rejected(jobs.size(), 0);
            const auto finite_in = [](const u32* w, u32 n, float lim) {
                for (u32 k = 0; k < n; ++k)
                    if (const float v = std::bit_cast<float>(w[k]); !std::isfinite(v) || std::abs(v) > lim)
                        return false;
                return true;
            };
            for (u32 i = 0; i < jobs.size(); ++i)
            {
                // (A SpeedTree model's template has no junctions.)
                if (jobs[i].st)
                    continue;
                const Template& T = templates[i];
                const u32 slots = u32(jobs[i].aux.size() / 8);
                const float lim = 20.f + 4.f * std::max({std::abs(T.lo.x), std::abs(T.lo.y), std::abs(T.lo.z), std::abs(T.hi.x),
                    std::abs(T.hi.y), std::abs(T.hi.z)});
                const auto report = [&](const char* what, u32 e, u32 slot) {
                    rejected[i] = 1;
                    if (bad++ >= 8)
                        return;
                    Msg("! [trees] check: template %u (kind %016llx, %s): %s %u at aux slot %u of %u", i, T.kind,
                        g_data.species[jobs[i].species].name.c_str(), what, e, slot, slots);
                };
                // (The header's parts inside the template's slots, the junction table's records among the records.)
                const u32* H = slots ? &aux[size_t(T.aux_first) * 8] : nullptr;
                const auto within = [slots](u32 first, u64 n) { return first <= slots && u64(first) + n <= slots; };
                if (!H || !within(H[0], (u64(H[1]) + 15) / 16) || !within(H[2], u64(H[3]) * 2))
                {
                    report("header", 0, 0);
                    continue;
                }
                for (u32 k = 0; k < (H[1] + 1) / 2; ++k)
                    if (const u32 w = aux[size_t(T.aux_first + H[0]) * 8 + k]; (w & 0xFFFFu) > H[3] || (w >> 16) > H[3])
                    {
                        report("junction table word", k, H[0]);
                        break;
                    }
                for (u32 r = 0; r < H[3]; ++r, ++checked)
                {
                    const u32 slot = H[2] + 2 * r;
                    const u32* w = &aux[size_t(T.aux_first + slot) * 8];
                    if (!finite_in(w, 3, lim) || !finite_in(w + 6, 1, lim) || !finite_in(w + 9, 2, lim))
                        report("junction record", r, slot);
                }
            }
            u32 left_stock = 0;
            for (Placement& P : placements)
                if (P.tmpl != ~0u && P.tmpl < rejected.size() && rejected[P.tmpl])
                {
                    P.tmpl = ~0u;
                    ++left_stock;
                }
            Msg("%c [trees] check: %u junction records, %u bad; %u templates rejected, %u trees left stock", bad ? '!' : '*', checked, bad,
                u32(std::count(rejected.begin(), rejected.end(), u8(1))), left_stock);
        }
        tables_dirty();
        // (A record carries its template's first aux slot in 24 bits.)
        if (aux.size() / 8 >= (1u << 24))
            return false;
        if (!make_buffer(elems_b, u32(elems.size() * 4), elems.data(), false, true, 0, "trees elements") ||
            !make_buffer(axes_b, u32(axes.size() * 4), axes.data(), false, true, 0, "trees axes") ||
            !make_buffer(aux_b, u32(std::max<size_t>(aux.size(), 8) * 4), aux.empty() ? nullptr : aux.data(), false, true, 0, "trees junctions"))
            return false;
        Msg("* [trees] %u templates (%u from the disk cache), %u KB of elements, %u KB of axes, %u KB of junctions",
            u32(templates.size()), cached, u32(elems.size() * 4) >> 10, u32(axes.size() * 4) >> 10, u32(aux.size() * 4) >> 10);
        tmpl_mesh.assign(jobs.size(), ~0u);
        xr_vector<float> fits(jobs.size(), 1.f);
        for (u32 i = 0; i < jobs.size(); ++i)
            if (jobs[i].st)
            {
                const shared_str& name = models_of(jobs[i].species)[jobs[i].variant];
                u32 m = 0;
                while (m < meshes.size() && !(meshes[m].name == name && meshes[m].species == jobs[i].species))
                    ++m;
                if (m == meshes.size())
                {
                    meshes.emplace_back();
                    meshes.back().name = name;
                    meshes.back().species = jobs[i].species;
                }
                tmpl_mesh[i] = m;
                fits[i] = jobs[i].fit;
            }
        // (Meshes that cannot be made leave their trees stock.)
        if (!meshes.empty() && !build_meshes())
        {
            for (Placement& P : placements)
                if (P.tmpl != ~0u && tmpl_mesh[P.tmpl] != ~0u)
                    P.tmpl = ~0u;
            meshes.clear();
            tmpl_mesh.assign(jobs.size(), ~0u);
        }
        tmpl_fit = fits;
        g_pGamePersistent->LoadPump();
        // The instances: the stock placement's transform as it is.
        instances.clear();
        max_height = 0.f;
        for (u32 pi = 0; pi < placements.size(); ++pi)
        {
            const Placement& P = placements[pi];
            if (P.tmpl == ~0u)
                continue;
            const Template& T = templates[P.tmpl];
            Instance I;
            I.tmpl = P.tmpl;
            I.species = kShrubSpecies + u32(P.species);
            I.placement = pi;
            const Fmatrix& m = P.xf;
            const float rows[3][4] = {{m.i.x, m.j.x, m.k.x, m.c.x}, {m.i.y, m.j.y, m.k.y, m.c.y}, {m.i.z, m.j.z, m.k.z, m.c.z}};
            CopyMemory(I.row, rows, sizeof(rows));
            const float sc = std::cbrt(std::abs(det3(m)));
            // (A SpeedTree model's vertices are its model's: the shaders take its fit to the template from the scale.)
            I.scale = sc * fits[P.tmpl];
            I.scale_h = I.scale_w = I.scale;
            I.hemi = P.hemi;
            I.sun = P.sun;
            const u32 hp = pos_hash(m.c);
            I.seed = u16(hp >> 16);
            I.pheno = s8(std::lround((hash01(hp ^ 0x9e3779b9u) * 2.f - 1.f) * 127.f));
            I.dead = P.dead;
            I.red = P.red;
            // A young tree's spring lead: its youth's share of the policy's days, each tree its own share of it.
            I.youth = P.youth;
            I.lead = u8(std::lround(255.f * P.youth * (0.6f + 0.4f * hash01(hp ^ 0x68e31da4u))));
            I.wind = P.wind;
            I.tree_h = P.top;
            I.climb_top = T.climb_top > 0.f ? T.climb_top * m.j.y : 0.f;
            // The ground round the trunk: the median of the level's static ground at four points a hand past its widest
            // ring, within three metres of its root, past the trees' own collision (a low limb's over the ground).
            {
                const float rr = T.trunk_r * sc + 0.3f;
                float hit[4];
                u32 hits = 0;
                for (u32 k = 0; k < 4; ++k)
                {
                    const float a = 1.5707963f * float(k) + 0.785398f;
                    if (const float y = ground_at(m.c.x + rr * std::cos(a), m.c.z + rr * std::sin(a), m.c.y + 3.f, 6.f, flt_max, true); y < flt_max)
                        hit[hits++] = y;
                }
                std::sort(hit, hit + hits);
                const float mid = hits ? 0.5f * (hit[(hits - 1) / 2] + hit[hits / 2]) : m.c.y;
                I.ground = std::clamp(mid - m.c.y, -2.f, 3.f);
            }
            // The world box of the template's box.
            I.box.invalidate();
            for (u32 c = 0; c < 8; ++c)
            {
                const Fvector q{(c & 1) ? T.hi.x : T.lo.x, (c & 2) ? T.hi.y : T.lo.y, (c & 4) ? T.hi.z : T.lo.z};
                Fvector w;
                m.transform_tiny(w, q);
                I.box.modify(w);
            }
            Fvector centre;
            I.box.getcenter(centre);
            I.bound.set(centre, I.box.vMin.distance_to(I.box.vMax) * 0.5f);
            max_height = std::max(max_height, I.box.vMax.y - m.c.y);
            instances.push_back(I);
        }
        return true;
    }

    // A mesh's vertex (36 bytes, r3\da_tree_mesh_vs.h tree_mesh_load): the position (model space), the wood's offset to
    // the next level's place (half floats, x y then z; the foliage's levels are the engine's: none), the occlusion and
    // the flags (1 the file's binormal mirrored; the wood's: 2 bits the bone's order off the trunk, 5 bits its radius,
    // 0.5 cm x 2^(k/3); the foliage's: 2 a triangle's first vertex), the normal, the texture's side (octahedral: the
    // wood's along its v, the foliage's along its +u), the texture's coordinates (the wood's in metres of the model) and
    // the limb (the wood's: weight, phase, sway axis's heading, length in decimetres, a byte each) or the leaf (the
    // foliage's: its record).
    static void pack_vertex(xr_vector<u32>& out, const da_st9::Vertex& v, bool leaf, float k_uv, u32 leaf_index)
    {
        const auto v3 = [](const da_st9::V3& p) { return da_shrub::v3(p.x, p.y, p.z); };
        const da_shrub::V3 n = v3(v.normal), t = v3(v.tangent);
        // (The wood's texture side is its binormal: cross(tangent, normal), the file's other way where mirrored.)
        const da_shrub::V3 b = v.mirrored ? da_shrub::cross(n, t) : da_shrub::cross(t, n);
        const float r_cm = std::max(v.radius * 100.f, 0.5f);
        const u32 r_code = std::min(u32(std::lround(3.f * std::log2(r_cm / 0.5f))), 31u);
        // (A foliage vertex's bit 1 is build_meshes': the first vertex of a triangle.)
        const u32 flags = (v.mirrored ? 1u : 0u) | (leaf ? 0u : (std::min(v.level, 3u) << 1) | (r_code << 3));
        out.insert(out.end(), {std::bit_cast<u32>(v.pos.x), std::bit_cast<u32>(v.pos.y), std::bit_cast<u32>(v.pos.z),
                                  leaf ? 0u : h2(v.next.x - v.pos.x, v.next.y - v.pos.y),
                                  (leaf ? 0u : f16(v.next.z - v.pos.z)) | (u8f(v.ao) << 16) | (flags << 24),
                                  oct(n), oct(leaf ? da_shrub::normalize(t) : da_shrub::normalize(b)),
                                  leaf ? h2(v.u, v.v) : h2(v.u * k_uv, v.v * k_uv), leaf ? leaf_index : limb_word(v)});
    }
    static u32 limb_word(const da_st9::Vertex& v)
    {
        const float heading = std::atan2(v.limb_axis.z, v.limb_axis.x);
        const u32 a = u32(std::lround((heading / (2.f * PI) + 1.f) * 256.f)) & 255u;
        return u8f(v.limb_w) | ((v.limb_phase & 255u) << 8) | (a << 16) | (std::min(u32(std::lround(v.limb_len * 10.f)), 255u) << 24);
    }
    // The wood's texture in metres: the model's metres a unit of its texture coordinates, the median over its finest
    // level's triangles by their area (a SpeedTree model's bark coordinates run at any scale the artist set).
    static float wood_uv_scale(const da_st9::Lod& L)
    {
        xr_vector<std::pair<float, float>> r;
        double total = 0.0;
        for (size_t t = 0; t + 2 < L.wood_i.size(); t += 3)
        {
            const da_st9::Vertex &a = L.wood_v[L.wood_i[t]], &b = L.wood_v[L.wood_i[t + 1]], &c = L.wood_v[L.wood_i[t + 2]];
            const da_shrub::V3 e1 = da_shrub::v3(b.pos.x - a.pos.x, b.pos.y - a.pos.y, b.pos.z - a.pos.z);
            const da_shrub::V3 e2 = da_shrub::v3(c.pos.x - a.pos.x, c.pos.y - a.pos.y, c.pos.z - a.pos.z);
            const float area = da_shrub::length(da_shrub::cross(e1, e2));
            const float uv = std::abs((b.u - a.u) * (c.v - a.v) - (c.u - a.u) * (b.v - a.v));
            if (area > 1e-8f && uv > 1e-10f)
            {
                r.emplace_back(0.5f * std::log(area / uv), area);
                total += area;
            }
        }
        if (r.empty())
            return 1.f;
        std::sort(r.begin(), r.end());
        double run = 0.0;
        for (const auto& [lg, area] : r)
            if ((run += area) >= 0.5 * total)
                return std::exp(lg);
        return std::exp(r.back().first);
    }

    // The meshes of the level's SpeedTree models (every template's mesh named in meshes): packed on the task pool, one
    // vertex, leaf and index buffer for them all; each model's triangles then let go.
    bool build_meshes()
    {
        struct Packed
        {
            xr_vector<u32> verts, leaves, indices, leaf_idx;
            MeshLevel lv[kStLevels];
            u32 levels{}, tris[kStLevels]{}, leaf_n{}, max_v{}, quad_first{}, tri_first{};
            float ms{}, leaf_len{};
        };
        xr_vector<Packed> packed(meshes.size());
        g_pGamePersistent->LoadInBackground([this, &packed] {
            xr_parallel_for(TaskRange<size_t>(0, meshes.size(), 1), [this, &packed](const TaskRange<size_t>& range) {
                for (size_t m = range.begin(); m != range.end(); ++m)
                {
                    const u64 t_build = CPU::QPC();
                    const StModel& S = st_models.find(meshes[m].name)->second;
                    const da_st9::Model& M = S.M;
                    const da_shrub::Arch& A = g_data.species[meshes[m].species].arch;
                    Packed& out = packed[m];
                    const float k_uv = M.lods.empty() ? 1.f : wood_uv_scale(M.lods[0]);
                    const float hw = std::clamp(A.autumn_order[0], 0.f, 0.9f), sw = std::clamp(A.autumn_order[1], -0.9f, 0.9f);
                    const float own = std::max(1.f - hw - std::abs(sw), 0.1f);
                    const float crown_h = std::max(M.hi.y - M.crown_base, 0.5f);
                    out.levels = u32(M.lods.size());
                    if (!out.levels)
                        continue;
                    // The wood: the file's levels, each running to the next one's places.
                    for (u32 l = 0; l < out.levels; ++l)
                    {
                        const da_st9::Lod& L = M.lods[l];
                        MeshLevel& lv = out.lv[l];
                        lv.vbase[0] = u32(out.verts.size() / 9);
                        lv.vcount[0] = u32(L.wood_v.size());
                        lv.ifirst = u32(out.indices.size());
                        lv.icount = u32(L.wood_i.size());
                        out.tris[l] = u32(L.wood_i.size() / 3);
                        out.max_v = std::max(out.max_v, u32(L.wood_v.size()));
                        out.indices.insert(out.indices.end(), L.wood_i.begin(), L.wood_i.end());
                        for (const da_st9::Vertex& v : L.wood_v)
                            pack_vertex(out.verts, v, false, k_uv, 0);
                    }
                    // The foliage: the finest level's leaves, one run for every level, ordered by their rank - FNV-1a of
                    // the anchor's bytes as a share of 2^32 times 1.5 less the leaf's exposure (its occlusion's mean), the
                    // hash breaking ties - so a level's leaves are a prefix of it (leaf_idx: the indices of the first k).
                    const da_st9::Lod& F = M.lods[0];
                    const u32 n = u32(F.leaves.size());
                    struct Rank
                    {
                        double rank;
                        u32 h, leaf;
                    };
                    xr_vector<Rank> order(n);
                    for (u32 f = 0; f < n; ++f)
                    {
                        const da_st9::Leaf& lf = F.leaves[f];
                        order[f] = {double(lf.fnv) / 4294967296.0 * (1.5 - double(lf.ao)), lf.fnv, f};
                    }
                    std::sort(order.begin(), order.end(), [](const Rank& a, const Rank& b) { return a.rank != b.rank ? a.rank < b.rank : a.h < b.h; });
                    // Each leaf's triangles (a triangle is its first vertex's leaf's).
                    xr_vector<u32> owner(F.leaf_v.size(), 0), tri_at(n + 1, 0), tris;
                    for (u32 f = 0; f < n; ++f)
                        for (u32 k = F.leaves[f].first; k < F.leaves[f].first + F.leaves[f].count; ++k)
                            owner[k] = f;
                    for (size_t t = 0; t + 2 < F.leaf_i.size(); t += 3)
                        ++tri_at[owner[F.leaf_i[t]] + 1];
                    for (u32 f = 0; f < n; ++f)
                        tri_at[f + 1] += tri_at[f];
                    tris.resize(tri_at[n]);
                    {
                        xr_vector<u32> fill(tri_at.begin(), tri_at.end() - 1);
                        for (size_t t = 0; t + 2 < F.leaf_i.size(); t += 3)
                            tris[fill[owner[F.leaf_i[t]]]++] = u32(t);
                    }
                    MeshLevel foliage;
                    foliage.vbase[1] = u32(out.verts.size() / 9);
                    foliage.vcount[1] = u32(F.leaf_v.size()) + n * 3;
                    out.quad_first = u32(out.indices.size());
                    out.max_v = std::max(out.max_v, foliage.vcount[1]);
                    xr_vector<u32> remap(F.leaf_v.size(), 0);
                    out.leaf_idx.assign(1, 0u);
                    u32 written = 0;
                    double leaf_len = 0.;
                    xr_vector<da_st9::Vertex> tri_v;
                    tri_v.reserve(size_t(n) * 3);
                    const auto sub = [](const da_st9::V3& a, const da_st9::V3& b) { return da_shrub::v3(a.x - b.x, a.y - b.y, a.z - b.z); };
                    for (u32 j = 0; j < n; ++j)
                    {
                        const u32 f = order[j].leaf;
                        const da_st9::Leaf& lf = F.leaves[f];
                        float len = 0.f, v_lo = 1e9f, v_hi = -1e9f;
                        for (u32 k = lf.first; k < lf.first + lf.count; ++k)
                        {
                            remap[k] = written++;
                            pack_vertex(out.verts, F.leaf_v[k], true, 1.f, j);
                            len = std::max(len, da_shrub::length(sub(F.leaf_v[k].pos, lf.anchor)));
                            v_lo = std::min(v_lo, F.leaf_v[k].v);
                            v_hi = std::max(v_hi, F.leaf_v[k].v);
                        }
                        leaf_len += len;
                        // The leaf's triangles each from one vertex of it where they share one: a triangle's look is
                        // its first vertex's (the pixel shader's flat inputs), so the vertex shader makes the look for
                        // that vertex alone (the vertex's flag 2).
                        u32 lead = ~0u, lead_n = 0;
                        for (u32 k = lf.first; k < lf.first + lf.count; ++k)
                        {
                            u32 uses = 0;
                            for (u32 t = tri_at[f]; t < tri_at[f + 1]; ++t)
                                for (u32 c = 0; c < 3; ++c)
                                    uses += F.leaf_i[tris[t] + c] == k;
                            if (uses > lead_n)
                            {
                                lead = k;
                                lead_n = uses;
                            }
                        }
                        for (u32 t = tri_at[f]; t < tri_at[f + 1]; ++t)
                        {
                            u32 c0 = 0;
                            for (u32 c = 0; c < 3; ++c)
                                if (F.leaf_i[tris[t] + c] == lead)
                                    c0 = c;
                            const u32 first = remap[F.leaf_i[tris[t] + c0]];
                            out.verts[(size_t(foliage.vbase[1]) + first) * 9 + 4] |= 2u << 24;
                            for (u32 c = 0; c < 3; ++c)
                                out.indices.push_back(remap[F.leaf_i[tris[t] + (c0 + c) % 3]]);
                        }
                        out.leaf_idx.push_back(u32(out.indices.size()) - out.quad_first);
                        // The leaf as one triangle over its texture's square (the base's side from u -0.5 to 1.5, the
                        // apex a leaf's length past the tip): its plane the least squares fit of its vertices by their
                        // texture coordinates; a leaf whose vertices fit no plane, its first three as they are.
                        {
                            double m[3][3]{}, rhs[3][3]{};
                            for (u32 k = lf.first; k < lf.first + lf.count; ++k)
                            {
                                const da_st9::Vertex& v = F.leaf_v[k];
                                const double a[3] = {1., double(v.u), double(v.v)}, p[3] = {double(v.pos.x), double(v.pos.y), double(v.pos.z)};
                                for (u32 r = 0; r < 3; ++r)
                                    for (u32 c = 0; c < 3; ++c)
                                    {
                                        m[r][c] += a[r] * a[c];
                                        rhs[r][c] += a[r] * p[c];
                                    }
                            }
                            const double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                                               m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
                            const bool flat = lf.count >= 3 && std::abs(det) > 1e-9 * double(lf.count);
                            double inv[3][3]{};
                            if (flat)
                                for (u32 r = 0; r < 3; ++r)
                                    for (u32 c = 0; c < 3; ++c)
                                        inv[c][r] = (m[(r + 1) % 3][(c + 1) % 3] * m[(r + 2) % 3][(c + 2) % 3] -
                                                        m[(r + 1) % 3][(c + 2) % 3] * m[(r + 2) % 3][(c + 1) % 3]) / det;
                            static constexpr float kCorner[3][2] = {{-0.5f, 1.f}, {1.5f, 1.f}, {0.5f, -1.f}};
                            for (u32 c = 0; c < 3; ++c)
                            {
                                da_st9::Vertex v = F.leaf_v[lf.first + (flat ? 0 : std::min(c, lf.count - 1))];
                                if (flat)
                                {
                                    const double a[3] = {1., double(kCorner[c][0]), double(kCorner[c][1])};
                                    double p[3]{};
                                    for (u32 x = 0; x < 3; ++x)
                                        for (u32 r = 0; r < 3; ++r)
                                            for (u32 q = 0; q < 3; ++q)
                                                p[x] += a[r] * inv[r][q] * rhs[q][x];
                                    v.pos = {float(p[0]), float(p[1]), float(p[2])};
                                    v.u = kCorner[c][0];
                                    v.v = kCorner[c][1];
                                }
                                tri_v.push_back(v);
                            }
                        }
                        // Its middle: halfway from its base (the texture's v = 1 side) to its tip (v = 0); its length
                        // and its width across the texture's +u.
                        const float v_tol = 0.01f * std::max(v_hi - v_lo, 1e-6f);
                        da_shrub::V3 base = da_shrub::v3(0.f, 0.f, 0.f), tip = base;
                        u32 nb = 0, nt = 0;
                        const da_st9::V3& t0 = F.leaf_v[lf.first].tangent;
                        const da_shrub::V3 side = da_shrub::normalize(da_shrub::v3(t0.x, t0.y, t0.z));
                        float w_lo = 1e9f, w_hi = -1e9f;
                        for (u32 k = lf.first; k < lf.first + lf.count; ++k)
                        {
                            const da_st9::Vertex& v = F.leaf_v[k];
                            const da_shrub::V3 q = sub(v.pos, lf.anchor);
                            if (v.v >= v_hi - v_tol)
                            {
                                base = base + q;
                                ++nb;
                            }
                            if (v.v <= v_lo + v_tol)
                            {
                                tip = tip + q;
                                ++nt;
                            }
                            w_lo = std::min(w_lo, da_shrub::dot(q, side));
                            w_hi = std::max(w_hi, da_shrub::dot(q, side));
                        }
                        base = base * (1.f / float(std::max(nb, 1u)));
                        tip = tip * (1.f / float(std::max(nt, 1u)));
                        const da_shrub::V3 mid = (base + tip) * 0.5f;
                        const float aspect = std::clamp((w_hi - w_lo) / std::max(da_shrub::length(tip - base), 1e-4f), 0.01f, 100.f);
                        // A leaf's record (32 bytes, r3\da_tree_mesh_leaf_vs.h): its anchor, its limb, its season orders as
                        // a grown tree's leaf has them (da_shrub_gen.cpp tree_order: the height's weight, the shade's - its
                        // occlusion -, the rest its own), its light, its length - its farthest vertex from the anchor - and
                        // its width over its length, its middle off the anchor and its identity: a hash of its anchor apart
                        // from its rank, so a leaf's season, layer, mirror and flutter are its own on every level.
                        const float upper = std::clamp((lf.anchor.y - M.crown_base) / crown_h, 0.f, 1.f);
                        const float lit = std::clamp(lf.ao, 0.f, 1.f);
                        const float shade = sw >= 0.f ? sw * lit : -sw * (1.f - lit);
                        const u32 id = hash32(lf.fnv ^ 0x9e3779b9u ^ u32(meshes[m].species) * 7919u);
                        const float rank = std::clamp(0.9f * hash01(id) + 0.1f * upper, 0.f, 1.f);
                        const float fall = std::clamp(own * hash01(id ^ 0x68e31da4u) + hw * (1.f - upper) + shade, 0.f, 1.f);
                        out.leaves.insert(out.leaves.end(), {std::bit_cast<u32>(lf.anchor.x), std::bit_cast<u32>(lf.anchor.y),
                                                                std::bit_cast<u32>(lf.anchor.z), lf.count ? limb_word(F.leaf_v[lf.first]) : 0u,
                                                                u8f(rank) | (u8f(fall) << 8) | (u8f(lit) << 16), h2(len, aspect),
                                                                h2(mid.x, mid.y), f16(mid.z) | (id & 0xFFFF0000u)});
                    }
                    // (The triangles' vertices after the file's, each triangle's look its first vertex's.)
                    out.tri_first = u32(out.indices.size());
                    for (u32 k = 0; k < n * 3; ++k)
                    {
                        pack_vertex(out.verts, tri_v[k], true, 1.f, k / 3);
                        if (k % 3 == 0)
                            out.verts[out.verts.size() - 9 + 4] |= 2u << 24;
                        out.indices.push_back(written + k);
                    }
                    out.leaf_n = n;
                    out.leaf_len = n ? float(leaf_len / double(n)) : 0.f;
                    for (u32 l = 0; l < out.levels; ++l)
                    {
                        out.lv[l].vbase[1] = foliage.vbase[1];
                        out.lv[l].vcount[1] = foliage.vcount[1];
                    }
                    out.ms = float(CPU::QPC() - t_build) * 1000.f / float(CPU::qpc_freq);
                }
            });
        });
        xr_vector<u32> verts, leaves, indices;
        u32 max_v = 1;
        for (u32 m = 0; m < meshes.size(); ++m)
        {
            Packed& p = packed[m];
            Mesh& M = meshes[m];
            StModel& S = st_models.find(M.name)->second;
            const Species& sp = g_data.species[M.species];
            const u32 v0 = u32(verts.size() / 9), l0 = u32(leaves.size() / 8), i0 = u32(indices.size());
            M.levels = p.levels;
            // (The leaves' records after the meshes before.)
            if (p.levels)
                for (u32 v = p.lv[0].vbase[1]; v < p.lv[0].vbase[1] + p.lv[0].vcount[1]; ++v)
                    p.verts[size_t(v) * 9 + 8] += l0;
            for (u32 l = 0; l < p.levels; ++l)
            {
                M.lv[l] = p.lv[l];
                M.lv[l].vbase[0] = p.lv[l].vbase[0] + v0;
                M.lv[l].vbase[1] = p.lv[l].vbase[1] + v0;
                M.lv[l].ifirst = p.lv[l].ifirst + i0;
            }
            M.leaf0 = l0;
            M.leaf_n = p.leaf_n;
            M.leaf_len = p.leaf_len;
            M.leaf_idx = std::move(p.leaf_idx);
            M.quad_first = p.quad_first + i0;
            M.tri_first = p.tri_first + i0;
            const da_st9::Model& D = S.M;
            M.height = D.hi.y;
            M.leaf_levels(kPresets[preset].st_leaves, kStPx[preset] / std::max(ps_r__trees_lod_scale, 0.05f));
            M.crown = Fvector{0.5f * (D.lo.x + D.hi.x), D.crown_base + 0.5f * (D.hi.y - D.crown_base), 0.5f * (D.lo.z + D.hi.z)};
            M.bound_c = Fvector{0.5f * (D.lo.x + D.hi.x), 0.5f * (D.lo.y + D.hi.y), 0.5f * (D.lo.z + D.hi.z)};
            M.bound_r = 0.5f * Fvector{D.hi.x - D.lo.x, D.hi.y - D.lo.y, D.hi.z - D.lo.z}.magnitude();
            const u32 bytes = u32((p.verts.size() + p.leaves.size() + p.indices.size()) * 4);
            string512 per;
            per[0] = 0;
            for (u32 l = 0; l < p.levels; ++l)
            {
                string64 one;
                xr_sprintf(one, "%s%u / %u x%.2f", l ? ", " : "", p.tris[l], M.lv[l].leaves, M.lv[l].scale);
                xr_strcat(per, one);
            }
            Msg("* [trees] st9 %s (%s): %u levels (wood triangles / the leaves a tree wears where the level begins, their scale: %s), "
                "%u vertices, %u leaves of %.2f m, %u bones, %u KB; read in %.1f ms, its mesh built in %.1f ms",
                M.name.c_str(), g_data.species[M.species].name.c_str(), p.levels, per, u32(p.verts.size() / 9), p.leaf_n, M.leaf_len,
                u32(D.bones.size()), bytes >> 10, S.read_ms, p.ms);
            verts.insert(verts.end(), p.verts.begin(), p.verts.end());
            leaves.insert(leaves.end(), p.leaves.begin(), p.leaves.end());
            indices.insert(indices.end(), p.indices.begin(), p.indices.end());
            max_v = std::max(max_v, p.max_v);
            S.bytes = bytes;
        }
        // (The triangles are on the GPU now: the models keep their measures and their collision.)
        for (auto& [name, S] : st_models)
            for (da_st9::Lod& L : S.M.lods)
                L = da_st9::Lod{};
        if (verts.empty() || indices.empty())
            return false;
        if (!make_buffer(mesh_v_b, u32(verts.size() * 4), verts.data(), false, true, 0, "trees st9 vertices") ||
            !make_buffer(mesh_leaf_b, u32(std::max<size_t>(leaves.size(), 4) * 4), leaves.empty() ? nullptr : leaves.data(), false, true, 0,
                "trees st9 leaves"))
            return false;
        // The indexed draws' streams: the indices (32-bit, from a run's first vertex) and a placeholder vertex stream as
        // long as the longest run (the vertex shaders read the vertex buffer by the vertex's index).
        static const VertexElement decl[] = {{0, 0, gvk::DECLTYPE_FLOAT1, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 0}, gvk::DECL_END()};
        const xr_vector<float> zero(max_v, 0.f);
        mesh_vb.Create(max_v * sizeof(float));
        CopyMemory(mesh_vb.Map(), zero.data(), max_v * sizeof(float));
        mesh_vb.Unmap(true);
        mesh_ib.Create(indices.size() * sizeof(u32));
        CopyMemory(mesh_ib.Map(), indices.data(), indices.size() * sizeof(u32));
        mesh_ib.Unmap(true);
        mesh_geom.create(decl, mesh_vb, mesh_ib);
        Msg("* [trees] st9: %u meshes, %u KB of vertices, %u KB of leaf records, %u KB of indices", u32(meshes.size()),
            u32(verts.size() * 4) >> 10, u32(leaves.size() * 4) >> 10, u32(indices.size() * 4) >> 10);
        return bool(mesh_geom);
    }

    // The billboards: each template's eight cells in the module's atlas (a row of eight a template), its facets' stock
    // cells and their quads in the template's model space (from its first placement's FLOD), the atlas pair made.
    bool build_billboards()
    {
        bb.assign(templates.size(), BbCell{});
        bb_dead.clear();
        if (templates.empty())
            return true;
        // The look the bake gives each template (da_trees_bake.cpp): its living trees' mean youth, the Red Forest's
        // needles, and the mean of their records' hemisphere light over their facets' vertex light (lod.vs scales the
        // atlas's by the latter); its dead trees' the same - the template's own look when every one stands dead, else
        // its second cell set's.
        xr_vector<u32> n_tree(templates.size(), 0), n_dead(templates.size(), 0);
        for (const Placement& P : placements)
        {
            if (P.tmpl == ~0u)
                continue;
            BbCell& B = bb[P.tmpl];
            float vh = 0.f;
            for (const FLOD::_face& F : static_cast<const FLOD*>(P.flod)->facets)
                for (const FLOD::_vertex& v : F.v)
                    vh += float(color_get_A(v.c_rgb_hemi)) / (255.f * 32.f);
            const float h = P.hemi / std::max(vh, 0.05f);
            ++n_tree[P.tmpl];
            if (P.dead)
            {
                B.dead_hemi += h;
                B.dead_youth += P.youth;
                ++n_dead[P.tmpl];
            }
            else
            {
                B.hemi += h;
                B.youth += P.youth;
                B.red = B.red || P.red;
            }
        }
        for (u32 t = 0; t < bb.size(); ++t)
        {
            BbCell& B = bb[t];
            const u32 live = n_tree[t] - n_dead[t];
            B.dead_hemi /= float(std::max(n_dead[t], 1u));
            B.dead_youth /= float(std::max(n_dead[t], 1u));
            B.dead_look = n_tree[t] && !live;
            B.hemi = B.dead_look ? B.dead_hemi : B.hemi / float(std::max(live, 1u));
            B.youth = B.dead_look ? B.dead_youth : B.youth / float(std::max(live, 1u));
        }
        // The cell sets, a row of eight cells each: the templates' own, then the dead looks (the halved cell for every row
        // when they do not fit 4096 lines; the dead looks the first to go past the room).
        u32 sets = u32(templates.size());
        for (u32 t = 0; t < bb.size(); ++t)
            sets += n_dead[t] && !bb[t].dead_look ? 1u : 0u;
        bb_cell = kBbCell;
        u32 per_row = kBbWidth / (8 * bb_cell);
        u32 rows = (sets + per_row - 1) / per_row;
        if (rows * bb_cell > 4096)
        {
            bb_cell = kBbCell / 2;
            per_row = kBbWidth / (8 * bb_cell);
            rows = std::min((sets + per_row - 1) / per_row, 4096u / bb_cell);
        }
        const u32 room = per_row * (4096 / bb_cell);
        for (u32 t = 0; t < bb.size(); ++t)
            if (n_dead[t] && !bb[t].dead_look && u32(templates.size() + bb_dead.size()) < room)
            {
                bb[t].dead_set = u32(templates.size() + bb_dead.size());
                bb_dead.push_back(t);
            }
        bb_w = kBbWidth;
        bb_h = std::max(rows * bb_cell, bb_cell);
        // (The gutter round a facet's rect: the bake draws the trees beyond the facet's edges into it, so the filtering and
        // the mips never reach the next cell.)
        const float gutter = float(bb_cell / 16);
        for (u32 pi = 0; pi < placements.size(); ++pi)
        {
            const Placement& P = placements[pi];
            // (A SpeedTree model's template takes its cells as a grown one: the bake draws them from its mesh.)
            if (P.tmpl == ~0u || bb[P.tmpl].placement || P.tmpl >= room)
                continue;
            BbCell& B = bb[P.tmpl];
            B.placement = pi + 1;
            const FLOD* flod = static_cast<const FLOD*>(P.flod);
            const u32 row = P.tmpl / per_row, col = (P.tmpl % per_row) * 8;
            for (u32 f = 0; f < 8; ++f)
            {
                BbView& V = B.view[f];
                // (The facet's uv maps edge to edge onto its rect; the copy fills every texel of it.)
                const float x0 = float((col + f) * bb_cell) + gutter, y0 = float(row * bb_cell) + gutter, s = float(bb_cell) - 2.f * gutter;
                V.rect.set(x0 / float(bb_w), y0 / float(bb_h), (x0 + s) / float(bb_w), (y0 + s) / float(bb_h));
                const FLOD::_face& F = flod->facets[f];
                V.stock.set(1e9f, 1e9f, -1e9f, -1e9f);
                for (u32 k = 0; k < 4; ++k)
                {
                    V.stock.set(std::min(V.stock.x, F.v[k].t.x), std::min(V.stock.y, F.v[k].t.y), std::max(V.stock.z, F.v[k].t.x),
                        std::max(V.stock.w, F.v[k].t.y));
                    V.corner[k] = model_point(P.xf, F.v[k].v);
                }
                // (Each corner's uv as render_extra maps it.)
                for (u32 k = 0; k < 4; ++k)
                    V.uv[k].set(V.rect.x + (F.v[k].t.x - V.stock.x) / std::max(V.stock.z - V.stock.x, 1e-6f) * (V.rect.z - V.rect.x),
                        V.rect.y + (F.v[k].t.y - V.stock.y) / std::max(V.stock.w - V.stock.y, 1e-6f) * (V.rect.w - V.rect.y));
                V.normal = model_dir(P.xf, F.N);
                V.normal.normalize_safe();
            }
            // (The dead look's cells: the same facets, in their own row.)
            if (B.dead_set != ~0u)
            {
                const float du = (float((B.dead_set % per_row) * 8) - float(col)) * float(bb_cell) / float(bb_w);
                const float dv = (float(B.dead_set / per_row) - float(row)) * float(bb_cell) / float(bb_h);
                for (u32 f = 0; f < 8; ++f)
                {
                    BbView& D = B.dead_view[f];
                    D = B.view[f];
                    D.rect.set(D.rect.x + du, D.rect.y + dv, D.rect.z + du, D.rect.w + dv);
                    for (Fvector2& t : D.uv)
                        t.set(t.x + du, t.y + dv);
                }
            }
            // The stock atlas pair the facets drew with (the level folder's level_lods and its _nm).
            if (flod->shader && flod->shader->E[SE_R1_LMODELS])
                for (const ref_pass& pass : flod->shader->E[SE_R1_LMODELS]->passes)
                {
                    if (!pass || !pass->T)
                        continue;
                    for (const auto& [stage, tex] : *pass->T)
                    {
                        if (!tex)
                            continue;
                        pcstr n = tex->cName.c_str();
                        const size_t len = n ? xr_strlen(n) : 0;
                        if (len > 3 && !xr_stricmp(n + len - 3, "_nm"))
                            B.stock_nm = tex;
                        else if (len)
                            B.stock_d = tex;
                    }
                    break;
                }
        }
        // (With the bake the pair has a cell's chain of levels, down to its texel: the bake writes them.)
        Flags32 mips{};
        if (da_trees_bake_available())
            mips.assign(CRT::CreateMips | (bb_mips() << CRT::MipsShift));
        bb_d.create(kBbAlbedo, bb_w, bb_h, gvk::FMT_A8R8G8B8, 1, 1, mips);
        bb_nm.create(kBbNormal, bb_w, bb_h, gvk::FMT_A8R8G8B8, 1, 1, mips);
        if (!bb_d || !bb_d->valid() || !bb_nm || !bb_nm->valid())
            return false;
        // The facets draw with the stock billboard shaders (lod.vs; da_tree_lod.ps: lod.ps writing the foliage material of
        // the near tiers from the bake's foliage atlas) and states (r3\details_lod.s l_special) on the module's atlas pair;
        // the stock cells are copied into it by da_tree_bb_copy.
        static class CBlender_da_tree_bb : public IBlender
        {
        public:
            LPCSTR getComment() override { return "INTERNAL: trees, billboards"; }
            BOOL canBeDetailed() override { return FALSE; }
            BOOL canBeLMAPped() override { return FALSE; }
            void Compile(CBlender_Compile& C) override
            {
                IBlender::Compile(C);
                if (C.iElement > 0)
                    return;
                C.r_Pass("lod", "da_tree_lod", FALSE, TRUE, TRUE);
                C.r_Stencil(TRUE, gvk::CMP_ALWAYS, 0xff, 0x7f, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
                C.r_StencilRef(0x01);
                C.r_dx11Texture("s_base", kBbAlbedo);
                C.r_dx11Texture("s_hemi", kBbNormal);
                C.r_dx11Texture("s_tree_mtl", kBbMaterial);
                C.r_dx11Sampler("smp_base");
                C.r_dx11Sampler("smp_linear");
                C.r_End();
            }
        } b_bb;
        static class CBlender_da_tree_bb_copy : public IBlender
        {
        public:
            LPCSTR getComment() override { return "INTERNAL: trees, billboard atlas"; }
            BOOL canBeDetailed() override { return FALSE; }
            BOOL canBeLMAPped() override { return FALSE; }
            void Compile(CBlender_Compile& C) override
            {
                IBlender::Compile(C);
                if (C.iElement > 0)
                    return;
                C.r_Pass("da_tree_bb_copy", "da_tree_bb_copy", FALSE, FALSE, FALSE);
                C.r_dx11Sampler("smp_rtlinear");
                C.r_CullMode(gvk::LEGACY_CULL_NONE);
                C.r_End();
            }
        } b_copy;
        s_bb.create(&b_bb, "r2" DELIMITER "da_tree_bb");
        s_bb_copy.create(&b_copy, "r2" DELIMITER "da_tree_bb_copy");
        bb_ready = s_bb && s_bb->E[0] && s_bb_copy && s_bb_copy->E[0];
        return bb_ready;
    }

    // The stock atlas a facet drew with, as the stock billboards would bind it (loaded, its DirectStorage upload done):
    // read by this frame's copy alone, so the texture stream takes its whole chain back once it idles.
    static gvk::ShaderResourceView* stock_srv(const ref_texture& t)
    {
        if (!t)
            return nullptr;
        t->Ready();
        return t->get_SRView();
    }

    // The stock cells copied into the templates' cells (at the level's first frame, again after a device reset lost the
    // atlas) until WP5's bake fills them from the trees themselves: on the immediate context before the G-buffer, the
    // scene's targets and viewport set back after.
    void pre_render(CBackend& cmd) override
    {
        mesh_upload(cmd);
        // (The bake draws the cells from the trees themselves, after the bends: da_trees_bake.cpp.)
        if (!bb_ready || !bb_d || !bb_d->valid() || da_trees_bake_owns_atlas())
            return;
        // (A device reset asks for a history reset on its first frame drawn - the atlas's surfaces were made again -,
        // and so does a change of the season's texture folders: the stock cells again, every template to bake again.)
        if (da_history_reset())
            bb_cleared = false;
        // (The dead looks' cells stay empty without the bake: those trees keep their blobs. A SpeedTree model's cells
        // too: the stock picture is another tree, and its trees keep their meshes until the bake has drawn theirs.)
        if (!bb_cleared)
            for (BbCell& B : bb)
            {
                B.filled = B.dead_filled = false;
                B.dirty = B.dead_dirty = true;
            }
        xr_vector<u32> todo;
        for (u32 t = 0; t < bb.size(); ++t)
        {
            const BbCell& B = bb[t];
            if (!B.filled && B.placement && tmpl_mesh[t] == ~0u && stock_srv(B.stock_d) && stock_srv(B.stock_nm))
                todo.push_back(t);
        }
        if (todo.empty())
            return;
        RImplementation.Target->u_setrt(cmd, bb_d, bb_nm, (gvk::DepthStencilView*)nullptr);
        cmd.SetViewport({0.f, 0.f, float(bb_w), float(bb_h), 0.f, 1.f});
        if (!bb_cleared)
        {
            cmd.ClearRT(bb_d, Fcolor{0.f, 0.f, 0.f, 0.f});
            cmd.ClearRT(bb_nm, Fcolor{0.5f, 0.5f, 1.f, 0.f});
            bb_cleared = true;
        }
        // One draw per stock atlas pair (a level has one): each cell a quad, its destination in clip space and its source.
        while (!todo.empty())
        {
            const ref_texture d = bb[todo.front()].stock_d, nm = bb[todo.front()].stock_nm;
            xr_vector<float> list;
            xr_vector<u32> rest;
            for (const u32 t : todo)
            {
                BbCell& B = bb[t];
                if (B.stock_d != d || B.stock_nm != nm)
                {
                    rest.push_back(t);
                    continue;
                }
                for (const BbView& V : B.view)
                    list.insert(list.end(), {V.rect.x * 2.f - 1.f, 1.f - V.rect.y * 2.f, V.rect.z * 2.f - 1.f, 1.f - V.rect.w * 2.f,
                                                V.stock.x, V.stock.y, V.stock.z, V.stock.w});
                B.filled = true;
            }
            const u32 n = u32(list.size() / 8);
            if (n && make_buffer(bb_list_b, u32(list.size() * 4), list.data()))
            {
                cmd.set_Element(s_bb_copy->E[0]);
                cmd.set_c("da_tree_bb0", float(n), 0.f, 0.f, 0.f);
                cmd.SRVSManager.SetVSResource(0, bb_list_b.srv);
                cmd.SRVSManager.SetPSResource(0, stock_srv(d));
                cmd.SRVSManager.SetPSResource(1, stock_srv(nm));
                draw_quads(cmd, n);
                cmd.SRVSManager.SetVSResource(0, nullptr);
                cmd.SRVSManager.SetPSResource(0, nullptr);
                cmd.SRVSManager.SetPSResource(1, nullptr);
                cmd.SRVSManager.Apply(cmd.context_id);
            }
            todo.swap(rest);
        }
        RImplementation.Target->u_setrt_scene_base(cmd);
        RImplementation.rmNormal(cmd);
    }

    // The far billboards in the G-buffer: each tree's two stock facets nearest the view, blended as the stock billboards
    // are (r__dsgraph_render_lods.cpp) - shifted half a radius toward the eye, the billboard's alpha its band's and the
    // far plane's dissolve, its uv on its template's cells -, near to far.
    void render_extra(CBackend& cmd) override
    {
        bb_drawn = 0;
        if (bb_frame.empty() || !bb_ready || (ps_r__dbg_trees & 256))
            return;
        CGpuTimerScope gpu(CGpuTimers::TreesBb);
        std::sort(bb_frame.begin(), bb_frame.end(), [](const BbItem& a, const BbItem& b) { return a.d < b.d; });
        const Latch& L = latch();
        const FLOD* first = static_cast<const FLOD*>(placements[instances[bb_frame.front().inst].placement].flod);
        const u32 stride = first->geom->vb_stride;
        const u32 fit = RImplementation.Vertex.GetSize() / (stride * 4);
        cmd.set_xform_world(Fidentity);
        for (size_t at = 0; at < bb_frame.size();)
        {
            const u32 n = u32(std::min<size_t>(bb_frame.size() - at, fit));
            u32 offset = 0;
            auto* V = static_cast<FLOD::_hw*>(RImplementation.Vertex.Lock(n * 4, stride, offset));
            for (u32 j = 0; j < n; ++j, ++at)
            {
                const BbItem& item = bb_frame[at];
                const Instance& I = instances[item.inst];
                const FLOD* lod = static_cast<const FLOD*>(placements[I.placement].flod);
                const BbCell& B = bb[I.tmpl];
                // (A tree standing dead among living ones on its template's dead look.)
                const BbView* views = I.dead && !B.dead_look ? B.dead_view : B.view;
                Fvector dir, shift;
                dir.sub(lod->vis.sphere.P, L.cam);
                const float dist = dir.magnitude();
                dir.div(std::max(dist, EPS_S));
                shift.mul(dir, -0.5f * lod->vis.sphere.R);
                float alpha = item.alpha;
                if (L.far_plane > 1.f)
                    alpha *= std::clamp((L.far_plane * 0.97f - dist) / (L.far_plane * 0.12f), 0.f, 1.f);
                const u32 uA = u32(std::clamp(iFloor(alpha * 255.f), 0, 255));
                u32 best = 0, next = 1;
                float d_best = -2.f, d_next = -2.f, d_third = -2.f;
                for (u32 f = 0; f < 8; ++f)
                {
                    const float dd = dir.dotproduct(lod->facets[f].N);
                    if (dd > d_best)
                    {
                        d_third = d_next;
                        next = best;
                        d_next = d_best;
                        best = f;
                        d_best = dd;
                    }
                    else if (dd > d_next)
                    {
                        d_third = d_next;
                        next = f;
                        d_next = dd;
                    }
                    else if (dd > d_third)
                        d_third = dd;
                }
                const float factor = 0.5f + 0.5f * (1.f - (d_next - d_third) / std::max(d_best - d_third, 1e-5f));
                const u32 uF = u32(std::clamp(iFloor(factor * 255.5f), 0, 255));
                const FLOD::_face& FA = lod->facets[best];
                const FLOD::_face& FB = lod->facets[next];
                // (A facet's uv from its own stock cell onto its template's: another compile of the kind may have its
                // cells elsewhere in the level's atlas.)
                const auto remap = [views](u32 f, const FLOD::_face& F, const Fvector2& t) {
                    float u0 = F.v[0].t.x, u1 = u0, v0 = F.v[0].t.y, v1 = v0;
                    for (const FLOD::_vertex& c : F.v)
                    {
                        u0 = std::min(u0, c.t.x);
                        u1 = std::max(u1, c.t.x);
                        v0 = std::min(v0, c.t.y);
                        v1 = std::max(v1, c.t.y);
                    }
                    const BbView& Vw = views[f];
                    return Fvector2{Vw.rect.x + (t.x - u0) / std::max(u1 - u0, 1e-6f) * (Vw.rect.z - Vw.rect.x),
                        Vw.rect.y + (t.y - v0) / std::max(v1 - v0, 1e-6f) * (Vw.rect.w - Vw.rect.y)};
                };
                for (const int id : {3, 0, 2, 1})
                {
                    V->p0.add(FB.v[id].v, shift);
                    V->p1.add(FA.v[id].v, shift);
                    V->n0 = FB.N;
                    V->n1 = FA.N;
                    V->sun_af = color_rgba(FB.v[id].c_sun, FA.v[id].c_sun, uA, uF);
                    V->t0 = remap(next, FB, FB.v[id].t);
                    V->t1 = remap(best, FA, FA.v[id].t);
                    V->rgbh0 = FB.v[id].c_rgb_hemi;
                    V->rgbh1 = FA.v[id].c_rgb_hemi;
                    ++V;
                }
            }
            RImplementation.Vertex.Unlock(n * 4, stride);
            cmd.set_Element(s_bb->E[0]);
            // (The foliage codes' dither turns with the frame as the near tiers' does: da_tree_lod.ps.)
            cmd.set_c("da_tree_lod", float(da_dither_frame()), 0.f, 0.f, 0.f);
            // (The billboards' sway takes the trees' frame-wide wave and wind: no stock tree may have set them.)
            FTreeVisual::SetupInstancedGlobals(cmd);
            cmd.set_Geometry(&*first->geom);
            cmd.Render(gvk::PT_TRIANGLELIST, offset, 0, n * 4, 0, n * 2);
            bb_drawn += n;
        }
    }

    // ---- Lifecycle ----
    bool prepare(bool shaders, bool own) override
    {
        prepared = false;
        data_reload();
        if (!g_data.file)
        {
            Msg("* [trees] dead_air_x64_trees.ltx not found: the stock trees stand");
            return false;
        }
        if (!shaders || !own)
        {
            Msg("! [trees] the upgraded trees are off on this level (the shaders or the textures are missing): the stock trees "
                "stand");
            failed = true;
            return false;
        }
        CGpuTimers::RegisterField("trees_cpu", [] {
            Population* P = population(kPopTrees);
            const u64 ticks = P ? P->cpu_ticks.exchange(0, std::memory_order_relaxed) : 0;
            const u32 frames = P ? P->cpu_frames.exchange(0, std::memory_order_relaxed) : 0;
            return frames ? float(double(ticks) * 1000.0 / double(CPU::qpc_freq) / frames) : 0.f;
        });
        t0 = CPU::QPC();
        std::fill(std::begin(wear_done), std::end(wear_done), false);
        collect_placements();
        pick_species();
        if (std::none_of(placements.begin(), placements.end(), [](const Placement& P) { return P.species >= 0; }))
        {
            Msg("* [trees] no stock tree of this level grows a tree of the data (%u placements)", u32(placements.size()));
            placements.clear();
            return false;
        }
        for (const Placement& P : placements)
            if (P.species >= 0)
                census().candidates[P.candidate].taken = kPopTrees;
        prepared = true;
        return true;
    }

    bool rebuild()
    {
        loaded = active = false;
        if (!build())
            return false;
        if (!build_billboards())
            Msg("! [trees] the billboard atlas could not be made: the far trees end at their blobs");
        build_grid(*this);
        tables_dirty();
        loaded = active = !instances.empty();
        return true;
    }

    void finish_load() override
    {
        prepared = false;
        if (!rebuild())
        {
            Msg("! [trees] the upgraded trees are off on this level (the template buffers could not be made): the stock trees "
                "stand");
            release();
            failed = true;
            return;
        }
        collide();
        if (wanted())
            set_detached(true, false);
        u32 elems = 0;
        for (const Template& T : templates)
            for (u32 k = 0; k < kKinds; ++k)
                elems += T.count[k];
        Msg("* [trees] %u trees of %u placements, %u templates, %u elements (%u KB), billboard atlas %ux%u (%u px cells), %.0f ms",
            u32(instances.size()), u32(placements.size()), u32(templates.size()), elems,
            (elems_b.bytes + axes_b.bytes + aux_b.bytes) >> 10, bb_w, bb_h, bb_cell, float(CPU::QPC() - t0) * 1000.f / float(CPU::qpc_freq));
    }

    // The level's collision of the trees that stand in for stock ones (CObjectSpace::Edit), made once a level load: every
    // triangle of a tree material goes to the stock tree it belongs to - among the trees whose boxes hold it, the one on
    // whose trunk it lies, else the nearest (a replaced tree by its trunk line, the others by their boxes, a tie theirs) -,
    // the replaced trees' leave, and each replaced tree's grown wood comes in as prisms along its hull's chains, of the
    // material and in the sector its stock trunk had. The stock models shown again (r__trees 0) keep the new collision.
    void collide()
    {
        if (!g_pGameLevel || instances.empty())
            return;
        CObjectSpace& space = g_pGameLevel->ObjectSpace;
        const CDB::MODEL* model = space.GetStaticModel();
        const CDB::TRI* tris = space.GetStaticTris();
        const Fvector* verts = space.GetStaticVerts();
        if (!model || !tris || !verts)
            return;
        const u64 start = CPU::QPC();
        const u32 n_tris = u32(model->get_tris_count());
        // The tree materials by their names (ground_at's rule); the wood a tree without a stock trunk is given: a
        // trunk's, else any solid tree material.
        xr_vector<u8> tree_mtl;
        u16 wood = u16(-1);
        for (auto I = GMLib.FirstMaterial(); I != GMLib.LastMaterial(); ++I)
        {
            const pcstr name = (*I)->m_Name.c_str();
            const bool tree = name && strstr(name, "tree");
            const bool solid = tree && !(*I)->Flags.test(SGameMtl::flPassable);
            if (solid && (wood == u16(-1) || (strstr(name, "trunk") && !strstr(GMLib.GetMaterialByIdx(wood)->m_Name.c_str(), "trunk"))))
                wood = u16(tree_mtl.size());
            tree_mtl.push_back(tree ? 1 : 0);
        }
        const auto solid_mtl = [](u32 m) {
            const SGameMtl* M = GMLib.GetMaterialByIdx(u16(m));
            return M && !M->Flags.test(SGameMtl::flPassable);
        };
        // The owners: every stock model of tree parts, a replaced one with its instance and its trunk line.
        Census& C = census();
        struct Owner
        {
            Fmatrix inv;
            Fbox box;
            float scale{1.f};
            s32 inst{-1};
            const Kind* k{};
        };
        xr_vector<Owner> owners(C.candidates.size());
        xr_vector<s32> inst_of(placements.size(), -1);
        for (u32 i = 0; i < instances.size(); ++i)
            inst_of[instances[i].placement] = s32(i);
        for (u32 pi = 0; pi < placements.size(); ++pi)
            if (inst_of[pi] >= 0)
            {
                owners[placements[pi].candidate].inst = inst_of[pi];
                owners[placements[pi].candidate].k = placements[pi].k;
            }
        constexpr float kCell = 8.f, kMargin = 0.5f;
        const auto cell_key = [](int x, int z) { return (u64(u32(x)) << 32) | u64(u32(z)); };
        xr_unordered_map<u64, xr_vector<u32>> grid;
        for (u32 ci = 0; ci < C.candidates.size(); ++ci)
        {
            const Candidate& c = C.candidates[ci];
            if (c.parts.empty())
                continue;
            const Fmatrix& xf = C.parts[c.parts[0]].visual->world();
            Owner& o = owners[ci];
            o.inv.invert(xf);
            o.scale = std::max(std::cbrt(std::abs(det3(xf))), 1e-3f);
            o.box.invalidate();
            for (const u32 p : c.parts)
                o.box.merge(C.parts[p].box);
            o.box.grow(kMargin / o.scale);
            Fbox wb;
            wb.xform(o.box, xf);
            for (int x = iFloor(wb.vMin.x / kCell); x <= iFloor(wb.vMax.x / kCell); ++x)
                for (int z = iFloor(wb.vMin.z / kCell); z <= iFloor(wb.vMax.z / kCell); ++z)
                    grid[cell_key(x, z)].push_back(ci);
        }
        // A model point's distance (m) past a replaced tree's stock trunk surface (its line and radii).
        const auto past_trunk = [](const Owner& o, const Fvector& m) {
            const Kind& K = *o.k;
            float best = flt_max;
            for (u32 i = 0; i + 1 < K.trunk.size(); ++i)
            {
                const Fvector a{K.trunk[i].x, K.trunk[i].y, K.trunk[i].z}, b{K.trunk[i + 1].x, K.trunk[i + 1].y, K.trunk[i + 1].z};
                Fvector ab, am;
                ab.sub(b, a);
                am.sub(m, a);
                const float t = std::clamp(am.dotproduct(ab) / std::max(ab.square_magnitude(), 1e-8f), 0.f, 1.f);
                Fvector q;
                q.mad(a, ab, t);
                const float r = K.trunk_r[i] + (K.trunk_r[i + 1] - K.trunk_r[i]) * t;
                best = std::min(best, std::max(q.distance_to(m) - r, 0.f));
            }
            return best * o.scale;
        };
        // Each tree triangle's owner: the replaced instance it goes with, or -1 (it stays).
        xr_vector<u32> candidates;
        for (u32 t = 0; t < n_tris; ++t)
            if (tris[t].material < tree_mtl.size() && tree_mtl[tris[t].material])
                candidates.push_back(t);
        xr_vector<s32> goes(candidates.size(), -1);
        xr_parallel_for(TaskRange<size_t>(0, candidates.size(), 4096), [&](const TaskRange<size_t>& range) {
            for (size_t i = range.begin(); i != range.end(); ++i)
            {
                const CDB::TRI& T = tris[candidates[i]];
                Fvector cw;
                cw.add(verts[T.verts[0]], verts[T.verts[1]]).add(verts[T.verts[2]]).div(3.f);
                const auto it = grid.find(cell_key(iFloor(cw.x / kCell), iFloor(cw.z / kCell)));
                if (it == grid.end())
                    continue;
                float best = flt_max;
                s32 owner = -1;
                bool on_trunk = false;
                for (const u32 ci : it->second)
                {
                    const Owner& o = owners[ci];
                    Fvector m;
                    o.inv.transform_tiny(m, cw);
                    if (!o.box.contains(m))
                        continue;
                    if (o.inst >= 0 && o.k && o.k->trunk.size() >= 2)
                    {
                        const float d = past_trunk(o, m);
                        // (On a replaced tree's trunk it is that tree's, whatever else stands there.)
                        if (d < 0.1f && (!on_trunk || d < best))
                        {
                            on_trunk = true;
                            best = d;
                            owner = o.inst;
                        }
                        else if (!on_trunk && d < best)
                        {
                            best = d;
                            owner = o.inst;
                        }
                        continue;
                    }
                    if (on_trunk)
                        continue;
                    // (A model that is not replaced by its box: inside it, it keeps the triangle.)
                    Fvector q;
                    q.set(std::clamp(m.x, o.box.vMin.x, o.box.vMax.x), std::clamp(m.y, o.box.vMin.y, o.box.vMax.y),
                        std::clamp(m.z, o.box.vMin.z, o.box.vMax.z));
                    const float d = q.distance_to(m) * o.scale;
                    if (d <= best)
                    {
                        best = d;
                        owner = o.inst;
                    }
                }
                goes[i] = owner;
            }
        });
        // What leaves, and each replaced tree's material and sector: its first solid stock triangle's.
        struct Look
        {
            u16 material{u16(-1)};
            u16 sector{};
            bool known{};
        };
        xr_vector<Look> look(instances.size());
        xr_vector<u32> removed;
        xr_unordered_map<u16, u32> by_mtl;
        for (size_t i = 0; i < candidates.size(); ++i)
        {
            if (goes[i] < 0)
                continue;
            const CDB::TRI& T = tris[candidates[i]];
            removed.push_back(candidates[i]);
            ++by_mtl[u16(T.material)];
            Look& L = look[goes[i]];
            if (!L.known && solid_mtl(T.material))
                L = {u16(T.material), u16(T.sector), true};
        }
        // The grown wood: rings around each chain (8 sides a chain from 15 cm, else 6), every face turned outward, the
        // chain's thin end closed.
        xr_vector<Fvector> add_verts;
        xr_vector<CDB::TRI> add_tris;
        u32 grown = 0;
        CDB::COLLIDER ray;
        for (u32 i = 0; i < instances.size(); ++i)
        {
            const Placement& P = placements[instances[i].placement];
            if (P.tmpl >= hulls.size() || hulls[P.tmpl].rings.empty())
                continue;
            const Hull& H = hulls[P.tmpl];
            Look L = look[i];
            const float scale = std::cbrt(std::abs(det3(P.xf)));
            if (!L.known)
            {
                // (A stock tree that stood without collision takes it only for a trunk a player cannot walk through:
                // a sapling grove stays open.)
                if (wood == u16(-1) || H.rings[0].w * scale < 0.08f)
                    continue;
                // (The sector of the ground under the trunk.)
                Fvector base;
                P.xf.transform_tiny(base, Fvector{H.rings[0].x, H.rings[0].y + 1.5f, H.rings[0].z});
                ray.ray_query(CDB::OPT_ONLYNEAREST, model, base, Fvector{0.f, -1.f, 0.f}, 20.f);
                L = {wood, ray.r_count() ? u16(tris[ray.r_begin()->id].sector) : u16(0), true};
            }
            const SGameMtl* M = GMLib.GetMaterialByIdx(L.material);
            CDB::TRI proto{};
            proto.material = L.material;
            proto.sector = L.sector;
            proto.suppress_shadows = M && M->Flags.is(SGameMtl::flSuppressShadows);
            proto.suppress_wm = M && M->Flags.is(SGameMtl::flSuppressWallmarks);
            const auto face = [&](u32 a, u32 b, u32 c, const Fvector& out) {
                Fvector e1, e2, n;
                e1.sub(add_verts[b], add_verts[a]);
                e2.sub(add_verts[c], add_verts[a]);
                n.crossproduct(e1, e2);
                CDB::TRI t = proto;
                t.verts[0] = a;
                t.verts[1] = n.dotproduct(out) >= 0.f ? b : c;
                t.verts[2] = n.dotproduct(out) >= 0.f ? c : b;
                add_tris.push_back(t);
            };
            for (u32 ch = 0; ch + 1 < H.chains.size(); ++ch)
            {
                const u32 r0 = H.chains[ch], r1 = H.chains[ch + 1];
                if (r1 - r0 < 2)
                    continue;
                xr_vector<Fvector> c(r1 - r0);
                xr_vector<float> rad(r1 - r0);
                for (u32 j = r0; j < r1; ++j)
                {
                    P.xf.transform_tiny(c[j - r0], Fvector{H.rings[j].x, H.rings[j].y, H.rings[j].z});
                    rad[j - r0] = H.rings[j].w * scale;
                }
                const u32 n = u32(c.size()), sides = rad[0] >= 0.15f ? 8 : 6;
                Fvector u{};
                const u32 first = u32(add_verts.size());
                for (u32 j = 0; j < n; ++j)
                {
                    Fvector t;
                    t.sub(c[std::min(j + 1, n - 1)], c[j > 0 ? j - 1 : 0]).normalize_safe();
                    if (!j)
                        u.crossproduct(t, std::abs(t.y) < 0.95f ? Fvector{0.f, 1.f, 0.f} : Fvector{1.f, 0.f, 0.f});
                    else
                        u.mad(u, t, -t.dotproduct(u));
                    u.normalize_safe();
                    Fvector v;
                    v.crossproduct(t, u);
                    for (u32 k = 0; k < sides; ++k)
                    {
                        const float a = PI_MUL_2 * float(k) / float(sides);
                        Fvector q;
                        q.mad(c[j], u, std::cos(a) * rad[j]).mad(v, std::sin(a) * rad[j]);
                        add_verts.push_back(q);
                    }
                }
                for (u32 j = 0; j + 1 < n; ++j)
                    for (u32 k = 0; k < sides; ++k)
                    {
                        const u32 a = first + j * sides + k, b = first + j * sides + (k + 1) % sides;
                        const u32 d = a + sides, e = b + sides;
                        Fvector out;
                        out.sub(add_verts[a], c[j]).add(Fvector().sub(add_verts[b], c[j]));
                        face(a, b, e, out);
                        face(a, e, d, out);
                    }
                Fvector tip;
                tip.sub(c[n - 1], c[n - 2]).normalize_safe();
                const u32 centre = u32(add_verts.size());
                add_verts.push_back(c[n - 1]);
                for (u32 k = 0; k < sides; ++k)
                    face(centre, first + (n - 1) * sides + k, first + (n - 1) * sides + (k + 1) % sides, tip);
            }
            ++grown;
        }
        if (removed.empty() && add_tris.empty())
            return;
        u32 hash = crc32(removed.data(), u32(removed.size() * sizeof(u32)), 0x7472u);
        hash = crc32(add_verts.data(), u32(add_verts.size() * sizeof(Fvector)), hash);
        hash = crc32(add_tris.data(), u32(add_tris.size() * sizeof(CDB::TRI)), hash);
        space.Edit(removed, add_verts, add_tris, hash);
        string256 mtls{};
        for (const auto& [m, count] : by_mtl)
            if (const SGameMtl* M = GMLib.GetMaterialByIdx(m); M && xr_strlen(mtls) < 200)
            {
                string128 one;
                xr_sprintf(one, "%s%s %u", mtls[0] ? ", " : "", M->m_Name.c_str(), count);
                xr_strcat(mtls, one);
            }
        Msg("* [trees] collision: %u stock triangles of %u tree-material ones left (%s), %u grown trees came in as %u triangles, "
            "%.0f ms",
            u32(removed.size()), u32(candidates.size()), mtls[0] ? mtls : "none", grown, u32(add_tris.size()),
            float(CPU::QPC() - start) * 1000.f / float(CPU::qpc_freq));
    }

    // The stock trees the trees replace leave (or rejoin) their parent hierarchy, whole: every consumer of the sector
    // hierarchies is rid of them; their parts stay alive (the wind roots, the ray tracing stand-ins).
    void set_detached(bool detach, bool announce) override
    {
        if (detached == detach)
            return;
        replaced.clear();
        stand.clear();
        for (u32 i = 0; i < instances.size(); ++i)
        {
            const Placement& P = placements[instances[i].placement];
            if (!P.flod || !P.parent)
                continue;
            auto& children = P.parent->children;
            const auto it = std::find(children.begin(), children.end(), P.flod);
            if (detach)
            {
                if (it != children.end())
                    children.erase(it);
                replaced.insert(P.flod);
                stand.emplace(P.flod, i);
                for (const dxRender_Visual* part : static_cast<FHierrarhyVisual*>(P.flod)->children)
                    stand.emplace(part, i);
            }
            else if (it == children.end())
                children.push_back(P.flod);
        }
        detached = detach;
        if (announce)
            Msg("* [trees] %s", detached ? "the upgraded trees stand in for the stock trees" : "the stock trees are back (QA)");
    }

    void drop_data() override
    {
        g_data.~Data();
        new (&g_data) Data();
    }

    void release() override
    {
        set_detached(false, false);
        elems_b.release();
        axes_b.release();
        aux_b.release();
        bb_list_b.release();
        s_bb.destroy();
        s_bb_copy.destroy();
        bb_d.destroy();
        bb_nm.destroy();
        bb.clear();
        bb_dead.clear();
        bb_frame.clear();
        bb_ready = bb_cleared = false;
        bb_w = bb_h = bb_cell = 0;
        mesh_v_b.release();
        mesh_leaf_b.release();
        mesh_item_b.release();
        mesh_light_b.release();
        mesh_cut_table_b.release();
        mesh_cut_items_b.release();
        mesh_cut_args_b.release();
        cut_rows.clear();
        cut_table.clear();
        mesh_geom.destroy();
        mesh_vb.Release();
        mesh_ib.Release();
        s_mesh = MeshShaders{};
        mesh_shaders_tried = mesh_shaders_ok = false;
        st_models.clear();
        meshes.clear();
        tmpl_mesh.clear();
        tmpl_fit.clear();
        mesh_frame.clear();
        mesh_ranges.clear();
        mesh_lights.clear();
        light_items.clear();
        light_ranges.clear();
        light_words.clear();
        mesh_lights_frame = ~0u;
        light_from = light_sorted = 0;
        templates.clear();
        hulls.clear();
        instances.clear();
        cells.clear();
        cell_items.clear();
        placements.clear();
        grown.clear();
        replaced.clear();
        stand.clear();
        frame_slot.clear();
        for (auto& pass : pass_chunks)
            for (xr_vector<ChunkRec>& list : pass)
                list.clear();
        for (auto& pass : draw_count)
            std::fill(std::begin(pass), std::end(pass), 0u);
        std::fill(std::begin(elem_area), std::end(elem_area), 0.f);
        loaded = active = detached = failed = prepared = false;
        max_height = 0.f;
    }

    // ---- The frame ----
    // The trunk's sway on the stock root's oscillator now and a frame back, the tree's height and its collision's top, the
    // template's first aux slot and the tree's youth (record words 20..23).
    void record_tail(u32 i, u32* w) const override
    {
        const Instance& I = instances[i];
        const Latch& L = latch();
        Fvector2 now{}, prev{};
        if (I.wind)
        {
            const FTreeVisualWind s = I.wind->wind_state();
            const Fvector root{I.row[0][3], I.row[1][3], I.row[2][3]};
            now = trunk_push(s.now, L.tree_wave, L.tree_wind, L.wind_field, root, s.gate);
            prev = trunk_push(s.previous, L.tree_wave_prev, L.tree_wind_prev, L.wind_field_prev, root, s.gate);
        }
        w[0] = h2(now.x, now.y);
        w[1] = h2(prev.x, prev.y);
        w[2] = h2(I.tree_h, I.climb_top);
        w[3] = templates[I.tmpl].aux_first | (u8f(I.youth) << 24);
    }

    // The tier distances of instance i (its species' leaf on the screen): the hulls end at d[0], the quads at d[1], the
    // thinned quads at d[2], the clusters at d[3]; a bare tree keeps its finer tiers a third longer (its twigs).
    void tiers(const Instance& I, const Template& T, bool leaves, float (&d)[4]) const
    {
        const Latch& L = latch();
        const Species& S = g_data.species[I.species - kShrubSpecies];
        // (A spray's tiers by its leaflets.)
        const bool spray = S.arch.leaf_kind == da_shrub::lkSpray;
        const float leaf_m = (spray ? 0.5f * (S.arch.leaf_len[0] + S.arch.leaf_len[1]) : T.leaf_len) * I.scale;
        const float k = leaf_m * L.px_per_m * lod * (leaves ? 1.f : 1.35f);
        d[0] = std::clamp(k / cols.hull_px, 0.5f, std::max(R * 0.05f, 1.f));
        d[1] = std::clamp(k / cols.quad_px, d[0] * 1.2f, std::max(R * 0.15f, d[0] * 1.2f));
        d[2] = std::clamp(k / cols.leaf_px, d[1] * 1.2f, std::max(R * 0.35f, d[1] * 1.2f));
        d[3] = std::clamp(k / cols.clu_px, d[2] * 1.2f, std::max(R * 0.8f, d[2] * 1.2f));
    }

    // The elements [b, e) of a wood set of n (its keys falling, rq its table: WoodCut) by the sides each needs: the part
    // over the radius r[0] into d[0], the next ones over r[1], r[2] into d[1], d[2], the rest into d[3] (template metres; a
    // key is no less than its element's radius, so the elements past a key are thinner for sure). r all 0: all into d[0].
    // (The table's positions are shares of the whole set: read against a prefix's count, the splits fell short and thick
    // limbs took the sides of thin ones.)
    void emit_sides(u32 pass, const Draw (&d)[4], const float (&r)[3], u32 rec, u32 first, u32 n, u32 b, u32 e, const float (&rq)[kRq],
        float lo, float hi, u32 flags = 0, float keep = 1.f, float aux = 0.f)
    {
        u32 at = b;
        for (u32 k = 0; k < 4; ++k)
        {
            const u32 end = k < 3 ? std::clamp(key_prefix(rq, n, r[k]), at, e) : e;
            emit(*this, pass, d[k], rec, first + at, end - at, keep, lo, hi, flags);
            at = end;
        }
    }

    // A pass's floor: half its pixel or texel (m) over the tree's scale, a hair under the shaders' (their radii are half
    // floats).
    static float floor_of(const Instance& I, float px_m) { return 0.495f * px_m / std::max(I.scale, 1e-3f); }

    // A species' leaf on the screen: a spray's leaflet, a tree's mean leaf (m).
    float leaf_size(const Instance& I, const Template& T, const Species& S) const
    {
        const bool spray = S.arch.leaf_kind == da_shrub::lkSpray;
        return (spray ? 0.5f * (S.arch.leaf_len[0] + S.arch.leaf_len[1]) : T.leaf_len) * I.scale;
    }

    // The leaf draws of a species: near (hulls; a spray's leaves, a needle sprig's crossed quads), its quads, its far quad
    // (a spray's card, a needle sprig's quad turned to the eye).
    void leaf_draws(const Species& S, u32& near_d, u32& quad_d, u32& far_d) const
    {
        const auto kind = S.arch.leaf_kind;
        const bool cut = kind != da_shrub::lkSimple || S.lobes > 0.5f;
        near_d = kind == da_shrub::lkNeedles ? drNeedle2 : (kind == da_shrub::lkSpray ? drSpray : drLeaf8);
        quad_d = kind == da_shrub::lkSpray ? drSpray4 : (cut ? drLeafCut : drLeaf4);
        far_d = cut ? drLeafCut : drLeaf4;
    }

    // One tree in the view at distance d: the billboard over the last 15 % before R and on to the far plane; nearer, the
    // wood by group, each by the sides its silhouette needs (the trunk and main limbs, the branches past the clusters and
    // a half; the twigs past the quads, the shoots past the hulls - a bare crown's a tier later), every wood's prefix over the floor at the tree's nearest depth (WoodCut: the shaders' wire rules - a leafy
    // crown's branches at three times it, its twigs at four: under the leaves), the leaves - hulls, then quads, on to the
    // clusters thinned to the leaf floor, their survivors grown (a crown keeps its leaves' look: the spray cards between
    // read as fern fronds) -, the blooms, the clusters, the blobs, each tier crossfading into the next over the last kBand
    // of its distance by the elements' hashes.
    // ---- The SpeedTree models' frame ----
    // A list of the frame's (slot: a pass, or a shadowed light's place among the frame's) or the lights' items: its mesh,
    // level and flags - the tree stands bare (no foliage draw), its transform mirrors (the wood's front faces turn), it
    // fades into its billboard (the view's: its wood under the far bark's dither), the level's part its foliage is
    // drawn in (the view's: kListPart times it).
    static constexpr u32 kListBare = 1, kListMirror = 2, kListFade = 4, kListPart = 8, kListFlags = kListPart * kStParts;
    static u32 list_part(u32 list) { return list / kListPart % kStParts; }
    u32 list_of(u32 slot, u32 mesh, u32 level, u32 flags) const
    {
        return ((slot * u32(meshes.size()) + mesh) * kStLevels + level) * kListFlags + flags;
    }
    u32 list_slot(u32 list) const { return list / (u32(meshes.size()) * kStLevels * kListFlags); }
    u32 list_mesh(u32 list) const { return list / (kStLevels * kListFlags) % u32(meshes.size()); }
    static u32 list_level(u32 list) { return list / kListFlags % kStLevels; }
    // An item's second word (r3\da_tree_mesh_vs.h tree_mesh_inst): its wood's morph toward the next level (8 bits), its
    // foliage's z (12 bits) and its fade (12 bits: 1 whole .. 0 gone into its billboard).
    static u32 item_word(float morph, float z, float fade)
    {
        return u32(std::lround(std::clamp(morph, 0.f, 1.f) * 255.f)) | (u32(std::lround(std::clamp(z, 0.f, 1.f) * 4095.f)) << 8) |
               (u32(std::lround(std::clamp(fade, 0.f, 1.f) * 4095.f)) << 20);
    }

    // A tree's level by its height on the render (render pixels): the finest from the preset's kStPx (over
    // r__trees_lod_scale) on, each next from kStStep of the one before, the last on; over the last quarter of a level's
    // distances its wood morphs into the next one (morph 0 .. 1). z: its foliage's place (kStZTop).
    // r__trees_st_lod (QA) holds every tree on one level, as the level begins.
    u32 mesh_level(const Instance& I, float d, float& morph, float& z) const
    {
        morph = 0.f;
        const u32 last = meshes[tmpl_mesh[I.tmpl]].levels - 1;
        if (ps_r__trees_st_lod >= 0)
        {
            z = Mesh::level_z(std::min(u32(ps_r__trees_st_lod), last));
            return std::min(u32(ps_r__trees_st_lod), last);
        }
        const float h = (I.box.vMax.y - I.box.vMin.y) * latch().px_per_m;
        d = std::max(d, 0.1f);
        float t = kStPx[preset] / std::max(lod, 0.05f);
        z = std::clamp(std::log(std::max(t * std::pow(kStStep, -float(kStZTop)) * d / std::max(h, 1e-3f), 1.f)) / Mesh::z_range(), 0.f, 1.f);
        // (As the item's word carries it: the part a tree is drawn in is its z's there.)
        z = std::round(z * 4095.f) / 4095.f;
        u32 k = 0;
        while (k < last && h < t * d)
        {
            t *= kStStep;
            ++k;
        }
        if (k < last)
        {
            const float d_end = h / t, d_start = k ? h / (t / kStStep) : 0.f;
            morph = smoothstep(d_end - 0.25f * (d_end - d_start), d_end, d);
        }
        return k;
    }
    // The shadowed local lights' level: one coarser than the view's there, unmorphed.
    u32 mesh_shadow_level(const Instance& I, float d) const
    {
        float morph, z;
        return std::min(mesh_level(I, d, morph, z) + 1, meshes[tmpl_mesh[I.tmpl]].levels - 1);
    }
    // The word of a tree's item in a pass that is not the view's, on a level: unmorphed, whole, its foliage as the next
    // level begins (Mesh::leaf_level).
    u32 pass_word(const Instance& I, u32 level) const
    {
        const Mesh& M = meshes[tmpl_mesh[I.tmpl]];
        return item_word(0.f, Mesh::level_z(M.pass_level(level)), 1.f);
    }
    // Sun cascade c's level: c + 1 coarser than the view's there, unmorphed; the farthest cascade's the last, and the last
    // for a tree that stands as its billboard in the view (it keeps casting, as a grown tree's blobs do).
    u32 mesh_cascade_level(u32 i, u32 c, float d) const
    {
        const Instance& I = instances[i];
        const u32 last = meshes[tmpl_mesh[I.tmpl]].levels - 1;
        if (c + 1 >= cols.cascades || (d >= R && has_bb(i)))
            return last;
        float morph, z;
        return std::min(mesh_level(I, d, morph, z) + 1 + c, last);
    }
    u32 mesh_list(u32 slot, const Instance& I, u32 level, u32 flags) const
    {
        const float(&r)[3][4] = I.row;
        const float det = r[0][0] * (r[1][1] * r[2][2] - r[1][2] * r[2][1]) - r[0][1] * (r[1][0] * r[2][2] - r[1][2] * r[2][0]) +
                          r[0][2] * (r[1][0] * r[2][1] - r[1][1] * r[2][0]);
        return list_of(slot, tmpl_mesh[I.tmpl], level,
            flags | (det < 0.f ? kListMirror : 0u) | (I.dead || !(I.red || leafy(I.species)) ? kListBare : 0u));
    }
    // Instance i into a frame pass's list (a worker's walk: its run's, by the instance until the runs merge).
    void mesh_push(u32 pass, u32 i, u32 level, u32 word, u32 flags)
    {
        const u32 list = mesh_list(pass, instances[i], level, flags);
        const u32 rec = frame_record(*this, i);
        if (FrameSink* sink = frame_sink())
        {
            mesh_sink[sink->index].push_back({list, i, word});
            return;
        }
        if (rec == ~0u)
            return;
        mesh_frame.push_back({list, rec, word});
        ++mesh_pass_n[pass];
    }
    bool mesh_casts(u32 pass) const override { return pass < kPasses && mesh_pass_n[pass] > 0; }

    // A buffer of at least `bytes` (grown in powers of two from 64 KB).
    static bool room(GpuBuffer& b, u32 bytes, bool uav, bool srv, u32 misc, pcstr name)
    {
        if (b.bytes >= bytes)
            return true;
        u32 cap = 64 * 1024;
        while (cap < bytes)
            cap *= 2;
        return make_buffer(b, cap, nullptr, uav, srv, misc, name);
    }
    // The item buffer's words (a list's items in a run: the record, the word) on the GPU.
    static bool upload_items(CBackend& cmd, GpuBuffer& b, const xr_vector<u32>& words, pcstr name)
    {
        const u32 bytes = u32(words.size() * 4);
        if (!bytes)
            return true;
        if (!room(b, bytes, false, true, 0, name))
            return false;
        const gvk::Box box{0, 0, 0, bytes, 1, 1};
        HW.get_context(cmd.context_id)->UpdateSubresource(b.buf, 0, &box, words.data(), 0, 0);
        return true;
    }
    // Items [from, end) sorted into their lists' runs (their words appended).
    static void sort_items(xr_vector<MeshItem>& items, u32 from, xr_vector<MeshRange>& ranges, xr_vector<u32>& words)
    {
        std::sort(items.begin() + from, items.end(), [](const MeshItem& a, const MeshItem& b) { return a.list < b.list; });
        for (u32 k = from; k < items.size(); ++k)
        {
            const u32 at = u32(words.size() / 2);
            if (k == from || items[k].list != items[k - 1].list)
                ranges.push_back({items[k].list, at, 0});
            ++ranges.back().count;
            words.push_back(items[k].rec);
            words.push_back(items[k].word);
        }
    }
    // A run's triangles (its foliage's but where it stands bare).
    u32 range_tris(const MeshRange& r) const
    {
        const Mesh& M = meshes[list_mesh(r.list)];
        const u32 level = list_level(r.list);
        const u32 leaf_i = (r.list & kListBare) ? 0u : M.leaf_run(level, list_part(r.list), list_slot(r.list) == 0).count;
        return r.count * ((M.lv[level].icount + leaf_i) / 3);
    }

    // The view's cut (r3\da_tree_mesh_cut.cs): its table - a row a run of the view (cut_rows the runs), the survivors' items and each row's two draws' arguments (wood,
    // foliage). A row: the run's first item and count, its level's wood and foliage index counts and first indices (the
    // foliage's 0 for a bare run), the model's bounding sphere (model space).
    static constexpr u32 kCutRowWords = 12, kCutArgBytes = 40;
    GpuBuffer mesh_cut_table_b, mesh_cut_items_b, mesh_cut_args_b;
    xr_vector<u32> cut_rows, cut_table;
    void cut_upload(CBackend& cmd)
    {
        cut_rows.clear();
        cut_table.clear();
        if (!mesh_cut_ready(s_mesh))
            return;
        for (u32 k = 0; k < mesh_ranges.size(); ++k)
            if (list_slot(mesh_ranges[k].list) == 0)
                cut_rows.push_back(k);
        for (const u32 k : cut_rows)
        {
            const MeshRange& r = mesh_ranges[k];
            const Mesh& M = meshes[list_mesh(r.list)];
            const MeshLevel& lv = M.lv[list_level(r.list)];
            const bool bare = (r.list & kListBare) != 0;
            const IndexRun leaf = M.leaf_run(list_level(r.list), list_part(r.list), true);
            cut_table.insert(cut_table.end(), {r.first, r.count, lv.icount, lv.ifirst, bare ? 0u : leaf.count, leaf.first, 0u, 0u,
                                                  std::bit_cast<u32>(M.bound_c.x), std::bit_cast<u32>(M.bound_c.y),
                                                  std::bit_cast<u32>(M.bound_c.z), std::bit_cast<u32>(M.bound_r)});
        }
        if (cut_rows.empty() || !upload_items(cmd, mesh_cut_table_b, cut_table, "trees st9 cut table") ||
            !room(mesh_cut_items_b, mesh_item_b.bytes, true, true, 0, "trees st9 cut items") ||
            !room(mesh_cut_args_b, u32(cut_rows.size()) * kCutArgBytes, true, false, gvk::RESOURCE_MISC_DRAWINDIRECT_ARGS, "trees st9 cut args"))
            cut_rows.clear();
    }

    xr_vector<u32> mesh_words;
    void mesh_upload(CBackend& cmd)
    {
        mesh_ranges.clear();
        mesh_words.clear();
        cut_rows.clear();
        std::fill(std::begin(mesh_seen), std::end(mesh_seen), 0u);
        std::fill(std::begin(mesh_tris), std::end(mesh_tris), 0u);
        std::fill(std::begin(mesh_cascade_tris), std::end(mesh_cascade_tris), 0u);
        mesh_bb = mesh_band = 0;
        for (const BbItem& b : bb_frame)
            if (tmpl_mesh[instances[b.inst].tmpl] != ~0u)
                ++(b.alpha >= 1.f ? mesh_bb : mesh_band);
        if (mesh_frame.empty())
            return;
        sort_items(mesh_frame, 0, mesh_ranges, mesh_words);
        if (!upload_items(cmd, mesh_item_b, mesh_words, "trees st9 items"))
        {
            mesh_ranges.clear();
            return;
        }
        for (const MeshRange& r : mesh_ranges)
            if (const u32 slot = list_slot(r.list); slot == 0)
            {
                mesh_seen[list_level(r.list)] += r.count;
                mesh_tris[list_level(r.list)] += range_tris(r);
            }
            else if (slot <= kCascades)
                mesh_cascade_tris[slot - 1] += range_tris(r);
        cut_upload(cmd);
    }

    // The draws of a slot's runs: the view's wood (its finest level's under the near bark; the rest, and a tree fading into
    // its billboard, under the far one; its front faces the outside), then its foliage (from r__trees_st_far on without
    // its flutter); a shadow map's wood and foliage; the rain map's foliage alone. `rows`: the view's cut's rows [row0,
    // row0 + rows) alone (cut_rows' runs), drawn by their arguments when `indirect` (the cut's survivors), else every
    // run of the slot.
    void draw_lists(CBackend& cmd, const xr_vector<MeshRange>& ranges, const GpuBuffer& items, u32 slot, u32 pass, const Fvector& sun,
        float texel, u32 row0 = 0, u32 rows = ~0u, bool indirect = false)
    {
        if (ranges.empty())
            return;
        const bool view = pass == 0, rain = pass == kRainPass;
        const u32 far_leaf = u32(std::max(ps_r__trees_st_far, 0));
        const u32 n = rows == ~0u ? u32(ranges.size()) : rows;
        const auto run = [&](const ref_shader& s, bool leaf, auto pick) {
            if (skip_draw(leaf ? drLeaf8 : drWood32, pass) || (!leaf && skip_draw(drWood, pass)))
                return;
            bool bound = false;
            const u32 kind = leaf ? 1u : 0u;
            for (u32 k = 0; k < n; ++k)
            {
                const MeshRange& r = ranges[rows == ~0u ? k : cut_rows[row0 + k]];
                const u32 level = list_level(r.list);
                if (list_slot(r.list) != slot || (leaf && (r.list & kListBare)) || !pick(r.list, level))
                    continue;
                const Mesh& Ms = meshes[list_mesh(r.list)];
                const MeshLevel& lv = Ms.lv[level];
                const IndexRun ir = leaf ? Ms.leaf_run(level, list_part(r.list), view) : IndexRun{lv.ifirst, lv.icount};
                if (!ir.count)
                    continue;
                if (!bound)
                {
                    mesh_begin(cmd, s, pass, sun, texel);
                    cmd.SRVSManager.SetVSResource(7, mesh_v_b.srv);
                    cmd.SRVSManager.SetVSResource(8, mesh_leaf_b.srv);
                    cmd.SRVSManager.SetVSResource(9, items.srv);
                    bound = true;
                }
                cmd.set_CullMode(view && !leaf ? ((r.list & kListMirror) ? CULL_CW : CULL_CCW) : CULL_NONE);
                Ms.constants(cmd, level, kind, r.first);
                cmd.set_Geometry(mesh_geom);
                HW.get_context(cmd.context_id)->IASetIndexBuffer(mesh_ib, gvk::FORMAT_R32_UINT, 0);
                if (indirect)
                    cmd.RenderIndirect(mesh_cut_args_b.buf, (row0 + k) * kCutArgBytes + kind * 20, 1);
                else
                    cmd.RenderInstanced(gvk::PT_TRIANGLELIST, 0, 0, lv.vcount[kind], ir.first, ir.count / 3, r.count);
            }
            if (bound)
                mesh_end(cmd);
        };
        const auto near_leaf = [far_leaf](u32, u32 level) { return level < far_leaf; };
        const auto far_leaves = [far_leaf](u32, u32 level) { return level >= far_leaf; };
        if (view)
        {
            run(s_mesh.wood, false, [](u32 list, u32 level) { return level == 0 && !(list & kListFade); });
            run(s_mesh.wood_far, false, [](u32 list, u32 level) { return level > 0 || (list & kListFade); });
            run(s_mesh.leaf, true, near_leaf);
            run(s_mesh.leaf_far, true, far_leaves);
        }
        else
        {
            if (!rain)
                run(s_mesh.wood_shadow, false, [](u32, u32) { return true; });
            run(s_mesh.leaf_shadow, true, near_leaf);
            run(s_mesh.leaf_far_shadow, true, far_leaves);
        }
        cmd.set_CullMode(CULL_CCW);
    }
    // The view's runs through the cut when it runs: one dispatch over them all against the vegetation stage's depth
    // pyramid, then their draws by its arguments. When the cut cannot run every item is drawn.
    void render_meshes(CBackend& cmd, u32 pass, const Fvector& sun, float texel) override
    {
        if (pass != 0 || cut_rows.empty())
        {
            draw_lists(cmd, mesh_ranges, mesh_item_b, pass, pass, sun, texel);
            return;
        }
        const u32 rows = u32(cut_rows.size());
        if (mesh_cut(cmd, s_mesh, mesh_item_b, mesh_cut_table_b, mesh_cut_items_b, mesh_cut_args_b, 0, rows))
            draw_lists(cmd, mesh_ranges, mesh_cut_items_b, 0, 0, sun, texel, 0, rows, true);
        else
            draw_lists(cmd, mesh_ranges, mesh_item_b, 0, 0, sun, texel, 0, rows);
    }

    // The shadowed local lights': each light's trees at the shadow maps' level, the lists of the frame's lights so far on
    // the GPU after each preparation (a frame may prepare its lights in more than one go).
    void light_begin(const void* key) override
    {
        if (mesh_lights_frame != Device.dwFrame)
        {
            mesh_lights_frame = Device.dwFrame;
            mesh_lights.clear();
            light_items.clear();
            light_ranges.clear();
            light_words.clear();
            light_sorted = 0;
            mesh_light_tris = 0;
        }
        light_from = u32(light_items.size());
        mesh_lights.push_back(key);
    }
    bool light_end() override { return mesh_lights_frame == Device.dwFrame && light_items.size() > light_from; }
    void lights_upload(CBackend& cmd) override
    {
        if (mesh_lights_frame != Device.dwFrame || light_items.size() == light_sorted)
            return;
        const size_t from = light_ranges.size();
        sort_items(light_items, light_sorted, light_ranges, light_words);
        light_sorted = u32(light_items.size());
        for (size_t k = from; k < light_ranges.size(); ++k)
            mesh_light_tris += range_tris(light_ranges[k]);
        if (!upload_items(cmd, mesh_light_b, light_words, "trees st9 light items"))
            light_ranges.clear();
    }
    void render_light_meshes(CBackend& cmd, const void* key, const Fvector& to_light, float texel) override
    {
        if (mesh_lights_frame != Device.dwFrame)
            return;
        for (u32 k = 0; k < mesh_lights.size(); ++k)
            if (mesh_lights[k] == key)
            {
                draw_lists(cmd, light_ranges, mesh_light_b, k, 1, to_light, texel);
                return;
            }
    }

    void view(u32 i, float d) override
    {
        const Latch& L = latch();
        const Instance& I = instances[i];
        // The billboard's alpha rises over the band the tree dissolves in (a template the atlas had no room for keeps its
        // blobs, or its mesh's last level, out to the far plane).
        const bool bbs = has_bb(i);
        float fbb = bbs ? smoothstep(R * (1.f - kBand), R, d) : 0.f;
        if (tier >= 0)
            fbb = tier >= 5 && bbs ? 1.f : 0.f;
        if (fbb > 0.f)
        {
            const FrameSink* sink = frame_sink();
            (sink ? bb_sink[sink->index] : bb_frame).push_back(BbItem{d, i, fbb});
        }
        if (fbb >= 1.f)
            return;
        const float fR = 1.f - fbb;
        // (A SpeedTree model's tree: its level's items, its leaves leaving by their own hashes and its wood dithered away
        // over the band.)
        if (tmpl_mesh[I.tmpl] != ~0u)
        {
            float morph, z;
            const u32 level = mesh_level(I, d, morph, z);
            mesh_push(0, i, level, item_word(morph, z, fR), (fR < 1.f ? kListFade : 0u) | Mesh::part_of(level, z) * kListPart);
            return;
        }
        const Template& T = templates[I.tmpl];
        Foliage fo(*this, I);
        const Species& S = g_data.species[I.species - kShrubSpecies];
        const bool leaves = !I.dead && (I.red || leafy(I.species));
        const bool blooms = !I.dead && !I.red && blooming(I.species);
        // The GPU cut's phase: a near tree is culled against the opaque world and drawn first, its crown hiding the far
        // ones from their cut (da_veg.cpp da_veg_render_gbuffer).
        set_frame_cut_phase(d < kCutNearPhase ? 0 : 1);
        float dt[4];
        tiers(I, T, leaves, dt);
        // (A tree with its billboard keeps its clusters on to it - the billboard is baked from them: from blobs a far
        // crown stood as flat daubs -, its blobs only in the shadows and the rain map.)
        if (bbs)
            dt[3] = std::max(dt[3], R * 1.05f);
        float fh = smoothstep(dt[0] * (1.f - kBand), dt[0], d), fq = smoothstep(dt[1] * (1.f - kBand), dt[1], d);
        float fc = smoothstep(dt[2] * (1.f - kBand), dt[2], d), fl = smoothstep(dt[3] * (1.f - kBand), dt[3], d);
        if (tier >= 0)
        {
            fh = tier >= 1 ? 1.f : 0.f;
            fq = tier >= 2 ? 1.f : 0.f;
            fc = tier >= 3 ? 1.f : 0.f;
            fl = tier >= 4 ? 1.f : 0.f;
        }
        const float px = L.px_per_m / std::max(d, 0.1f);
        const u32 seen_tier = fq < 1.f ? 0 : (fc < 1.f ? 1 : (fl < 1.f ? 2 : 3));
        // QA (r__dbg_trees 1024, 2048, 4096, 8192): the trees in the leaves', the thinned leaves', the clusters' or the
        // blobs' tier left out of the view.
        if (ps_r__dbg_trees & (1024 << seen_tier))
            return;
        const u32 rec = frame_record(*this, i);
        note_seen(seen_tier);
        // The floor at the tree's nearest depth (the shaders' at every segment's own is no finer). The far wood
        // (r3\da_shrub_wood_far.ps: the bark's mean worked out per vertex, five interpolants for seventeen): the whole
        // tree where its bark tile is under four pixels even there, else every element under a pixel and a half's radius
        // there (a near crown's twigs and shoots, its thin limbs).
        Fvector to;
        to.sub(I.bound.P, L.cam);
        const float zmin = std::max(to.dotproduct(L.fwd) - I.bound.R, 0.05f);
        const float half_px = floor_of(I, zmin / std::max(L.px_per_m, 1.f));
        const bool far_tree = 0.06f * std::max(S.bark_scale, 0.25f) * L.px_per_m < 4.f * zmin;
        // The sides by the silhouette's need there (half a pixel of error: 32 sides from a 26 px radius, 16 from 6.6, 8
        // from 2.6, five under it; the depth a metre and a half at the least - inside a crown its nearest point is the
        // eye's own): the trunk and the main limbs up to 32 (under 2.6 px eight still: a few segments), the branches up
        // to 16, the twigs eight at the most, the shoots five; the far wood under a pixel and a half (template metres;
        // all of a far tree's).
        const float px1 = 2.f * half_px * std::max(1.5f / zmin, 1.f), rf = far_tree ? 1e9f : 1.5f * px1;
        const float rw[3][3] = {{far_tree ? 1e9f : 26.f * px1, far_tree ? 1e9f : 6.57f * px1, rf}, {1e9f, far_tree ? 1e9f : 2.62f * px1, rf},
            {1e9f, 1e9f, rf}};
        // The GPU cut (r3\da_tree_cut.cs) takes the wood and the near leaves past the CPU's prefixes: each element out of
        // the view by its own bent place, its sides, its far wood and its tier by its own depth - a near tree's far side
        // drew at its near side's detail, and its crown out of the view ran the vertex shaders (QA's forced tiers: the
        // CPU's cut alone).
        const bool gpu = tier < 0 && cut_on();
        const float bark = std::max(S.bark_scale, 0.25f);
        // The wood by group: a leafy crown's twigs end with its quads and its shoots with its hulls (the leaves
        // cover them past there); a bare crown keeps them a tier longer, its twigs are its silhouette. A leafy crown's
        // branches at twice the floor among its leaves, four times under its clusters (eased over their band), its twigs
        // at two and a half and never under the branches' (a twig kept where the end of its branch was cut stood in the
        // air) - each group's prefix ending softly (wood_runs: the limbs at its end shrink away by their radius instead
        // of blinking).
        const u32 w0 = T.first[kKindWood], n1 = T.wood_level[1], n2 = T.wood_level[2] - n1, n3 = T.wood_level[3] - T.wood_level[2];
        const float f1 = smoothstep(dt[3] * 1.5f * (1.f - kBand), dt[3] * 1.5f, d);
        const float kb = leaves ? std::max(1.f, (2.f + 2.f * fc) / detail) : 1.f, kt = leaves ? std::max(kb, 2.5f / detail) : 1.f,
                    qpx = 0.5f * half_px;
        const u32 g_first[3] = {w0, w0 + n1, w0 + T.wood_level[2]}, g_n[3] = {n1, n2, n3};
        // (QA r__trees_detail 2 and more: a leafy crown's twigs and shoots a tier later too.)
        const bool late = !leaves || detail >= 2.f;
        const float g_cut[3] = {kb * qpx, kt * qpx, kt * qpx}, g_lo[3] = {f1, late ? fc : fq, late ? fq : fh};
        for (u32 g = 0; g < 3; ++g)
        {
            const float(&rq)[kRq] = T.cut.wood[g];
            if (gpu)
            {
                wood_runs(rq, g_n[g], g_cut[g], [&](u32 a, u32 c, float keep) {
                    cut(*this, g == 0 ? ccTrunk : ccWood, kWoodDraws[g], rec, g_first[g] + a, c, keep, g_lo[g], fR, 0u, bark);
                });
            }
            else
                wood_runs(rq, g_n[g], g_cut[g], [&](u32 a, u32 c, float keep) {
                    emit_sides(0, kWoodDraws[g], rw[g], rec, g_first[g], g_n[g], a, a + c, rq, g_lo[g], fR, 0u, keep);
                });
        }
        // The foliage: a leafy crown's, or a bare one's withered leaves hanging on through the winter (a marcescent oak's,
        // hornbeam's: the vertex shader keeps those alone; the twigs stay its silhouette's tiers). The hulls by the pixel
        // floor; the quads past them by the leaf floor - a crown's leaves stand at that share and grow to hold its cover -,
        // a spray's leaflets (its element's own quads) on to its far quad, the whole spray.
        if ((leaves || (!I.dead && S.marcescent > 0.f)) && fc < 1.f)
        {
            u32 near_d, quad_d, far_d;
            leaf_draws(S, near_d, quad_d, far_d);
            const float size = leaf_size(I, T, S);
            const float keep = floor_keep(size, px, cols.kpx), qkeep = floor_keep(size, px, cols.leaf_kpx);
            const u32 all = T.count[kKindLeaf], n = kept(all, keep), nq = kept(all, qkeep);
            // A spray's leaflets as hulls only over 27 px (six hulls a spray drew 48 vertices), as quads on to ten pixels,
            // its whole spray's quad past them (six quads drew 24 vertices for leaflets of six).
            const bool spray = S.arch.leaf_kind == da_shrub::lkSpray;
            const float fhs = spray ? smoothstep(0.6f * dt[0] * (1.f - kBand), 0.6f * dt[0], d) : fh;
            // (Through the GPU cut each leaf's tier by its own distance, the clusters' end the tree's; a crown thinned apart
            // for its hulls and its quads keeps the CPU's tiers.)
            if (gpu && n == nq && keep == qkeep)
            {
                const Draw dl[4] = {Draw(near_d), Draw(quad_d), Draw(far_d), Draw(far_d)};
                // (A thinned crown: the first of its leaves on now.)
                u32 lf = 0, ln = n;
                if (const OnMap* on = keep < 1.f ? fo.of(kKindLeaf) : nullptr)
                {
                    lf = on->at(0);
                    ln = on->at(kept(on->n, keep)) - lf;
                }
                if (ln)
                    cut(*this, ccLeaf, dl, rec, T.first[kKindLeaf] + lf, ln, keep, fc, 1.f, 0u, spray ? 0.6f * dt[0] : dt[0],
                        spray ? 0.6f * dt[1] : dt[1], fc);
            }
            else
            {
                // (Every thinned prefix ends softly: emit_thinned.)
                emit_foliage(*this, fo, 0, near_d, rec, T, kKindLeaf, keep, keep, fhs, 1.f);
                if (quad_d == far_d)
                    emit_foliage(*this, fo, 0, quad_d, rec, T, kKindLeaf, qkeep, qkeep, fc, fhs);
                else
                {
                    const float fs = std::min(spray ? smoothstep(0.6f * dt[1] * (1.f - kBand), 0.6f * dt[1], d) : fq, fhs);
                    emit_foliage(*this, fo, 0, quad_d, rec, T, kKindLeaf, qkeep, qkeep, fs, fhs);
                    emit_foliage(*this, fo, 0, far_d, rec, T, kKindLeaf, qkeep, qkeep, fc, fs);
                }
            }
        }
        // (The flowers and fruit by the pixel floor at twice its pixels: a cherry's fruit were tens of thousands of
        // elements a tree.)
        if (blooms && fc < 1.f)
        {
            const float bkeep = floor_keep(std::max(S.arch.bloom_size, S.arch.fruit_size) * I.scale, px, 2.f * cols.kpx);
            emit_thinned(*this, 0, drBloom, rec, T.first[kKindBloom], T.count[kKindBloom], bkeep, bkeep, fc, 1.f);
        }
        // The clusters and the blobs: through the GPU cut each part out of the view or behind what is drawn by its own
        // place (a forest's far crowns behind its near ones), the thinned set's runs alike.
        const auto mass = [&](Draw md, u32 kind, float share, float keep, float lo, float hi, u32 flags) {
            if (!gpu)
            {
                emit_foliage(*this, fo, 0, md, rec, T, kind, share, keep, lo, hi, flags);
                return;
            }
            const Draw dm[4] = {md, md, md, md};
            thinned_runs(share < 1.f ? fo.of(kind) : nullptr, T.count[kind], share, keep, [&](u32 a, u32 c, float k) {
                cut(*this, ccMass, dm, rec, T.first[kind] + a, c, k, lo, hi, flags, float(kDrawKind[md]));
            });
        };
        if (fc > 0.f && fl < 1.f)
        {
            const float keep = floor_keep(2.f * T.cluster_r * I.scale, px, cols.kpx * 2.f);
            const float thin = view_thin(2.f * T.cluster_r * I.scale * px, 12.f);
            mass(drCluster, kKindCluster, keep * thin, keep, fl, std::min(fc, fR), thin_flags(thin));
        }
        if (fl > 0.f)
        {
            const float keep = floor_keep(2.f * T.blob_r * I.scale, px, cols.kpx * 3.f);
            const float thin = view_thin(2.f * T.blob_r * I.scale * px, 18.f);
            mass(drBlob, kKindBlob, keep * thin, keep, 0.f, std::min(fl, fR), kChunkRigid | thin_flags(thin));
        }
    }

    // One tree in sun cascade c, every wood's prefix over the texel's floor (WoodCut): the near cascade its branches - a
    // bare crown's twigs and shoots too, its shadow's lace - and its leaves thinned to the shadow floor (the view's leaf
    // tiers: its own leaves' shadow; past them the clusters), the middle the main wood and the clusters (their leaves
    // gathered into dappling clumps, r3\da_shrub_cluster_shadow.ps), the far the trunk and the blobs. No caster switches
    // by the camera's distance near the eye: the twigs at the hulls' end and the cards at the quads' stepped the shadows
    // round the player as one walked.
    void cascade(u32 c, u32 i, float texel) override
    {
        const Latch& L = latch();
        const Instance& I = instances[i];
        if (tmpl_mesh[I.tmpl] != ~0u)
        {
            const u32 level = mesh_cascade_level(i, c, std::max(I.bound.P.distance_to(L.cam) - 0.5f * I.bound.R, 0.f));
            mesh_push(1 + c, i, level, pass_word(I, level), 0u);
            return;
        }
        const Template& T = templates[I.tmpl];
        Foliage fo(*this, I);
        const Species& S = g_data.species[I.species - kShrubSpecies];
        const u32 rec = frame_record(*this, i);
        const bool leaves = !I.dead && (I.red || leafy(I.species));
        const float px = 1.f / std::max(texel, 1e-3f), half_tx = floor_of(I, texel);
        const float d = std::max(I.bound.P.distance_to(L.cam) - 0.5f * I.bound.R, 0.f);
        float dt[4];
        tiers(I, T, leaves, dt);
        const u32 w0 = T.first[kKindWood], n1 = T.wood_level[1];
        // (A leafy crown's main limbs at three times the floor: inside the crown the leaves' shadow covers the thin ones.)
        const u32 n0 = key_prefix(T.cut.wood[0], n1, (leaves ? 3.f : 1.f) * half_tx);
        // (The near cascade's trunk and main limbs by the sides their outline needs there - a five-sided caster's flats
        // shadowed the view's rounded surface, a dark band down a trunk -, its thin wood five-sided.)
        if (c == 0)
        {
            constexpr Draw dsh[4] = {drWood16, drWood8, drWood, drWood};
            const float t1 = 2.f * half_tx, rsh[3] = {6.57f * t1, 2.62f * t1, 0.f};
            emit_sides(1, dsh, rsh, rec, w0, n1, 0, n0, T.cut.wood[0], 0.f, 1.f);
            if (!leaves)
            {
                emit(*this, 1, drWood, rec, w0 + n1, key_prefix(T.cut.wood[1], T.wood_level[2] - n1, half_tx), 1.f, 0.f, 1.f);
                emit(*this, 1, drWood, rec, w0 + T.wood_level[2], key_prefix(T.cut.wood[2], T.wood_level[3] - T.wood_level[2], half_tx), 1.f,
                    0.f, 1.f);
            }
            // (The leaves within 22 m, the clusters past them, crossfading over the outer half of it: a tree farther off
            // casts into the twenty-metre map only at a low sun, its shadow there long and soft - over a band of 3 m its
            // shadow on the ground at one's feet turned from blots to leaves at once as one walked toward it.)
            const float l0 = std::min(dt[2], 22.f), fc = smoothstep(l0 * 0.5f, l0, d);
            if ((leaves || (!I.dead && S.marcescent > 0.f)) && fc < 1.f)
            {
                u32 near_d, quad_d, far_d;
                leaf_draws(S, near_d, quad_d, far_d);
                const float keep = floor_keep(leaf_size(I, T, S), px, cols.shadow_kpx);
                emit_foliage(*this, fo, 1, far_d, rec, T, kKindLeaf, keep, keep, fc, 1.f);
            }
            if (leaves && fc > 0.f)
            {
                const float keep = floor_keep(2.f * T.cluster_r * I.scale, px, 2.f);
                emit_foliage(*this, fo, 1, drCluster, rec, T, kKindCluster, keep * shadow_thin(1), keep, 0.f, fc,
                    thin_flags(shadow_thin(1)));
            }
        }
        else if (c == 1)
        {
            // (A leafy crown's shadow there is its clusters' and its trunk's with the thick limbs.)
            emit(*this, 1 + c, drWood8, rec, w0, n0, 1.f, 0.f, 1.f);
            const float keep = floor_keep(2.f * T.cluster_r * I.scale, px, 2.f);
            emit_foliage(*this, fo, 1 + c, drCluster, rec, T, kKindCluster, keep * shadow_thin(1 + c), keep, 0.f, 1.f,
                thin_flags(shadow_thin(1 + c)));
        }
        else
        {
            emit(*this, 1 + c, drWood, rec, w0, n0, 1.f, 0.f, 1.f);
            // (A blob a dozen texels across at the least, the survivors grown: the far map's tens of thousands of blobs cast
            // the same crowns' shadows - a half of them past that, their cover made up.)
            const float keep = floor_keep(2.f * T.blob_r * I.scale, px, 12.f);
            emit_foliage(*this, fo, 1 + c, drBlob, rec, T, kKindBlob, keep * shadow_thin(1 + c), keep, 0.f, 1.f,
                kChunkRigid | thin_flags(shadow_thin(1 + c)));
        }
    }

    // The rain's occlusion map: the crown's blobs from above (a bare or dead tree shelters little).
    void rain(u32 i) override
    {
        const Instance& I = instances[i];
        if (I.dead)
            return;
        // (A SpeedTree model's crown: its last level's foliage.)
        if (tmpl_mesh[I.tmpl] != ~0u)
        {
            if (I.red || leafy(I.species))
                mesh_push(kRainPass, i, meshes[tmpl_mesh[I.tmpl]].levels - 1, pass_word(I, meshes[tmpl_mesh[I.tmpl]].levels - 1), 0u);
            return;
        }
        const Template& T = templates[I.tmpl];
        emit(*this, kRainPass, drBlob, frame_record(*this, i), T.first[kKindBlob], T.count[kKindBlob], 1.f, 0.f, 1.f, kChunkRigid);
    }

    // A shadowed local light: the trunk and the main limbs (a leafy crown's thick ones alone) and a leafy crown's
    // clusters, kept by the light's texel - a lamp's map is a few centimetres a texel at the least.
    void light(u32 i, float texel) override
    {
        const Instance& I = instances[i];
        if (tmpl_mesh[I.tmpl] != ~0u)
        {
            if (mesh_lights.empty() || mesh_lights_frame != Device.dwFrame)
                return;
            const u32 level = mesh_shadow_level(I, std::max(I.bound.P.distance_to(latch().cam) - 0.5f * I.bound.R, 0.f));
            if (const u32 rec = frame_record(*this, i); rec != ~0u)
                light_items.push_back({mesh_list(u32(mesh_lights.size() - 1), I, level, 0u), rec, pass_word(I, level)});
            return;
        }
        const Template& T = templates[I.tmpl];
        Foliage fo(*this, I);
        const u32 rec = frame_record(*this, i);
        const float half_tx = floor_of(I, texel);
        const bool leaves = !I.dead && (I.red || leafy(I.species));
        emit(*this, 0, drWood8, rec, T.first[kKindWood], key_prefix(T.cut.wood[0], T.wood_level[1], (leaves ? 3.f : 0.5f) * half_tx), 1.f, 0.f,
            1.f);
        if (leaves)
        {
            // (Drawn as the near cascade's pass: its thinning.)
            const float keep = floor_keep(2.f * T.cluster_r * I.scale, 1.f / std::max(texel, 1e-3f), 2.f);
            emit_foliage(*this, fo, 0, drCluster, rec, T, kKindCluster, keep * shadow_thin(1), keep, 0.f, 1.f,
                thin_flags(shadow_thin(1)));
        }
        else
            emit(*this, 0, drWood, rec, T.first[kKindWood], key_prefix(T.cut.wood[0], T.wood_level[1], 0.5f * half_tx), 1.f, 0.f, 1.f);
    }
};

TreePopulation* g_trees{};

TreePopulation& trees()
{
    static TreePopulation P;
    if (!g_trees)
    {
        g_trees = &P;
        // The G-buffer's order, near to far for early-Z: the trunks and main limbs, the leaves, the cards, the blooms, the
        // clusters and blobs, then the branches and the thin wood; the shadow maps' draws. Most of a crown's branches and
        // forks stand behind its leaves and fail the depth test there instead of running the bark's shader; the trunks
        // stay first, they hide the crowns behind them.
        P.draws_view = {drWood32, drWood16, drLeaf8, drNeedle2, drSpray, drSprayCut, drSpray4, drLeaf4, drLeafCut, drBloom, drCluster, drBlob,
            drWood8, drWood, drWoodFar};
        P.draws_shadow = {drWood16, drWood8, drWood, drLeaf4, drLeafCut, drCluster, drBlob};
    }
    return P;
}
} // namespace

namespace da_veg
{
Population* trees_population() { return &trees(); }
} // namespace da_veg

// ======================================================================================================
// QA and the billboard bake's entry points
// ======================================================================================================
void da_trees_stats()
{
    TreePopulation& P = trees();
    if (!P.loaded)
    {
        Msg("* [trees] off%s", P.failed ? " (failed on this level)" : "");
        da_trees_bake_stats();
        return;
    }
    const PresetColumns& c = kPresets[P.preset];
    Msg("* [trees] preset %u: leaf tiers %.0f/%.0f/%.1f/%.1f px, billboards from %.0f m (this frame: %.0f px), pixel floor %.2f px, "
        "leaf floor %.1f px over a crown detail of %.1f, shadow leaf floor %.0f texels, %u cascades; %s",
        P.preset, c.hull_px, c.quad_px, c.leaf_px, c.clu_px, P.R, c.bb_px, c.kpx, c.leaf_kpx, c.crown * ps_r__trees_detail, c.shadow_kpx,
        c.cascades, P.detached ? "standing" : "the stock trees stand (r__trees 0)");
    Msg("* [trees] %u trees on %u placements, %u templates; this frame %u leaves, %u thinned, %u clusters, %u blobs, %u billboards; %u "
        "records, %u chunks, %u of them bending (bend slots for %u chunks, %u a frame back; both populations); %u plants bent by "
        "their axes, %u axis records (%u the view's)",
        u32(P.instances.size()), u32(P.placements.size()), u32(P.templates.size()), P.seen[0], P.seen[1], P.seen[2], P.seen[3], P.bb_drawn,
        frame_records(), frame_chunks(), frame_bends(), bend_capacity(), bend_view_capacity(), axis_bend_plants(), axis_bend_records(),
        axis_bend_view_records());
    static constexpr pcstr names[drCount] = {"wood", "leaf 8", "leaf 4", "leaf cut", "bloom", "cluster", "blob", "spray",
        "spray cut", "spray 4", "wood 8", "needle 2", "wood 16", "wood 32", "wood far"};
    for (u32 d = 0; d < drCount; ++d)
        if (P.elements[d])
            Msg("* [trees]   %-9s %8u elements, view %5u chunks, cascades %5u / %5u / %5u, rain %5u", names[d], P.elements[d],
                P.draw_count[0][d], P.draw_count[1][d], P.draw_count[2][d], P.draw_count[3][d], P.draw_count[kRainPass][d]);
    Msg("* [trees]   %u chunks in the shadowed local lights", light_chunks(kPopTrees));
    Msg("* [trees]   the GPU cut %s: %u candidate elements this frame, %u with no room (drawn uncut)", cut_on() ? "on" : "off",
        P.cut_elements, P.cut_fallback);
    cut_readback_request();
    u32 per_species[kTreeSpecies]{}, dead = 0, red = 0, saplings = 0, growing = 0;
    for (const Instance& I : P.instances)
    {
        ++per_species[I.species - kShrubSpecies];
        dead += I.dead ? 1u : 0u;
        red += I.red ? 1u : 0u;
        saplings += I.youth >= 1.f ? 1u : 0u;
        growing += I.youth > 0.f && I.youth < 1.f ? 1u : 0u;
    }
    for (u32 s = 0; s < kTreeSpecies; ++s)
        if (per_species[s])
            Msg("* [trees]   %-10s %5u trees", g_data.species[s].name.c_str(), per_species[s]);
    Msg("* [trees]   %u standing dead, %u Red Forest pines with their red needles, %u saplings, %u growing up (youth 0..1)", dead,
        red, saplings, growing);
    if (!P.meshes.empty())
    {
        u32 mesh_trees = 0;
        for (const Instance& I : P.instances)
            mesh_trees += P.tmpl_mesh[I.tmpl] != ~0u ? 1u : 0u;
        string512 per;
        per[0] = 0;
        for (u32 l = 0; l < kStLevels; ++l)
            if (P.mesh_seen[l])
            {
                string64 one;
                xr_sprintf(one, "%sL%u %u trees %u triangles", per[0] ? ", " : "", l, P.mesh_seen[l], P.mesh_tris[l]);
                xr_strcat(per, one);
            }
        Msg("* [trees]   SpeedTree models: %u meshes, %u trees; this frame's view %s (r__trees_st_lod %d, r__trees_st_far %d); %u as their "
            "billboards, %u in the band; instances: view %u, cascades %u / %u / %u, rain %u, lights %u; triangles: cascades %u / %u / %u, "
            "lights %u; the view's cut %s (%u runs)",
            u32(P.meshes.size()), mesh_trees, per[0] ? per : "none", ps_r__trees_st_lod, ps_r__trees_st_far, P.mesh_bb, P.mesh_band,
            P.mesh_pass_n[0], P.mesh_pass_n[1], P.mesh_pass_n[2], P.mesh_pass_n[3], P.mesh_pass_n[kRainPass], u32(P.light_items.size()),
            P.mesh_cascade_tris[0], P.mesh_cascade_tris[1], P.mesh_cascade_tris[2], P.mesh_light_tris,
            P.cut_rows.empty() ? "off" : "on", u32(P.cut_rows.size()));
    }
    std::map<u64, u32> per_kind;
    for (const Instance& I : P.instances)
        ++per_kind[P.templates[I.tmpl].kind];
    for (const auto& [kind, n] : per_kind)
        Msg("* [trees]   kind %016llx: %u trees", (unsigned long long)kind, n);
    da_trees_bake_stats();
}

void da_trees_probe(pcstr args)
{
    TreePopulation& P = trees();
    if (!P.loaded)
    {
        Msg("* [trees] probe: off");
        return;
    }
    // (`templates`: every template's species, height, leaf area and parts, and how many trees wear it.)
    if (args && strstr(args, "templates"))
    {
        xr_vector<u32> wearers(P.templates.size(), 0), first(P.templates.size(), ~0u);
        for (u32 i = 0; i < P.instances.size(); ++i)
            if (!wearers[P.instances[i].tmpl]++)
                first[P.instances[i].tmpl] = i;
        for (u32 t = 0; t < P.templates.size(); ++t)
        {
            const Template& T = P.templates[t];
            Msg("* [trees] template %2u: kind %016llx %-12s model %u, %.1f m tall, %.1f m wide, leaf area %.0f m2, %u leaves, %u "
                "clusters (r %.2f), %u blobs (r %.2f), %u wood segments, %u trees (one at %.0f %.0f %.0f)",
                t, (unsigned long long)T.kind, g_data.species[T.species - kShrubSpecies].name.c_str(), T.model, T.height, T.width,
                T.leaf_area, T.count[kKindLeaf], T.count[kKindCluster], T.cluster_r, T.count[kKindBlob], T.blob_r,
                T.count[kKindWood], wearers[t], first[t] != ~0u ? P.instances[first[t]].bound.P.x : 0.f,
                first[t] != ~0u ? P.instances[first[t]].box.vMin.y : 0.f, first[t] != ~0u ? P.instances[first[t]].bound.P.z : 0.f);
        }
        return;
    }
    const Fvector cam = Device.vCameraPosition, dir = Device.vCameraDirection;
    // (`ray`: the trees whose bounds the view's ray passes through, nearest first.)
    const bool ray = args && strstr(args, "ray");
    xr_vector<std::pair<float, u32>> closest;
    for (u32 i = 0; i < P.instances.size(); ++i)
    {
        const Fvector c = P.instances[i].bound.P;
        const float d = c.distance_to(cam);
        if (ray)
        {
            Fvector to;
            to.sub(c, cam);
            const float along = to.dotproduct(dir), R = P.instances[i].bound.R;
            if (along <= 0.f || d * d - along * along > R * R)
                continue;
        }
        closest.emplace_back(d, i);
    }
    const size_t n = std::min<size_t>(closest.size(), 10);
    std::partial_sort(closest.begin(), closest.begin() + n, closest.end());
    for (size_t k = 0; k < n; ++k)
    {
        const Instance& I = P.instances[closest[k].second];
        const Template& T = P.templates[I.tmpl];
        const float d = std::max(closest[k].first - 0.5f * I.bound.R, 0.f);
        float dt[4];
        P.tiers(I, T, !I.dead, dt);
        pcstr tier = d < dt[0] ? "hulls" : d < dt[1] ? "quads" : d < dt[2] ? "thinned quads" : d < dt[3] ? "clusters" : d < P.R ? "blobs" : "billboard";
        Msg("* [trees] probe %2u: kind %016llx %-10s at %5.1f m (%6.1f %5.1f %6.1f), %.1f m tall, youth %.2f, template %u (model %u, "
            "%u leaves), %s%s%s",
            u32(k), (unsigned long long)T.kind, g_data.species[I.species - kShrubSpecies].name.c_str(), d, I.bound.P.x, I.box.vMin.y,
            I.bound.P.z, I.tree_h, I.youth, I.tmpl, T.model, T.count[kKindLeaf], tier, I.dead ? ", dead" : "", I.red ? ", red needles" : "");
        // The trunk's sway this frame: the stock root's oscillator and the push per metre the shader takes.
        if (I.wind)
        {
            const FTreeVisualWind s = I.wind->wind_state();
            const Latch& L = latch();
            const Fvector2 push = trunk_push(s.now, L.tree_wave, L.tree_wind, L.wind_field, Fvector{I.row[0][3], I.row[1][3], I.row[2][3]}, s.gate);
            Msg("* [trees] probe %2u: wind root, gate %.0f, q %.2f, freq %.2f, field %.2f, push %.3f per m", u32(k), s.gate, s.now.x,
                s.now.y, L.wind_field.z, std::sqrt(push.x * push.x + push.y * push.y));
        }
        else
            Msg("* [trees] probe %2u: no wind root - the trunk stands still", u32(k));
        // The trunk's collision at breast height: four level rays from 2 m off its bark toward its centre (the hull's
        // trunk ring nearest 1.3 m above its root); each hit's distance (2 m: on the bark) and the level's material.
        if (g_pGameLevel && I.tmpl < P.hulls.size() && P.hulls[I.tmpl].chains.size() >= 2)
        {
            const Hull& H = P.hulls[I.tmpl];
            const auto world = [&I](const Fvector& m) {
                return Fvector{I.row[0][0] * m.x + I.row[0][1] * m.y + I.row[0][2] * m.z + I.row[0][3],
                    I.row[1][0] * m.x + I.row[1][1] * m.y + I.row[1][2] * m.z + I.row[1][3],
                    I.row[2][0] * m.x + I.row[2][1] * m.y + I.row[2][2] * m.z + I.row[2][3]};
            };
            const Fvector4& r0 = H.rings[H.chains[0]];
            const float y0 = world(Fvector{r0.x, r0.y, r0.z}).y;
            u32 best = H.chains[0];
            for (u32 q = H.chains[0]; q < H.chains[1]; ++q)
                if (std::abs(world(Fvector{H.rings[q].x, H.rings[q].y, H.rings[q].z}).y - y0 - 1.3f) <
                    std::abs(world(Fvector{H.rings[best].x, H.rings[best].y, H.rings[best].z}).y - y0 - 1.3f))
                    best = q;
            const Fvector c = world(Fvector{H.rings[best].x, H.rings[best].y, H.rings[best].z});
            const float rad = H.rings[best].w * I.scale;
            string256 hits{};
            for (u32 d = 0; d < 4; ++d)
            {
                const float a = float(d) * PI_DIV_2;
                const Fvector out{std::cos(a), 0.f, std::sin(a)};
                Fvector from, dir;
                from.mad(c, out, rad + 2.f);
                dir.invert(out);
                collide::rq_result R{};
                string64 one;
                if (g_pGameLevel->ObjectSpace.RayPick(from, dir, rad + 4.f, collide::rqtStatic, R, nullptr) && R.element >= 0)
                {
                    const CDB::TRI& t = g_pGameLevel->ObjectSpace.GetStaticTris()[R.element];
                    const SGameMtl* m = GMLib.GetMaterialByIdx(u16(t.material));
                    xr_sprintf(one, " %.2f (%s)", R.range, m ? m->m_Name.c_str() : "?");
                }
                else
                    xr_strcpy(one, " miss");
                xr_strcat(hits, one);
            }
            Msg("* [trees] probe %2u: collision at %.1f m, bark radius %.2f m, rays from 2 m:%s", u32(k), c.y - y0, rad, hits);
        }
        if (ray)
            Msg("* [trees] probe %2u: %u clusters (r %.2f m), %u blobs (r %.2f m), leaf area %.0f m2, scale %.2f, tiers "
                "%.0f %.0f %.0f %.0f m, R %.0f m",
                u32(k), T.count[kKindCluster], T.cluster_r, T.count[kKindBlob], T.blob_r, T.leaf_area,
                I.scale, dt[0], dt[1], dt[2], dt[3], P.R);
    }
}

void da_trees_pin_species(pcstr name)
{
    TreePopulation& P = trees();
    const pcstr arg = name ? skip_space(name) : "";
    const bool on = *arg && xr_stricmp(arg, "off") && xr_stricmp(arg, "0");
    // (A name given before the data is read - user.ltx at the start - is checked at the level load.)
    const bool read = std::any_of(std::begin(g_data.species), std::end(g_data.species), [](const Species& s) { return s.used; });
    if (on && ((read && species_by_name(arg) < 0) || xr_strlen(arg) >= sizeof(P.species_pin)))
    {
        Msg("! [trees] species pin: no species '%s'", arg);
        return;
    }
    xr_strcpy(P.species_pin, on ? arg : "");
    Msg("* [trees] species pin: %s (from the next level load)", on ? arg : "off (the data decides)");
}

void da_trees_pin_kind(pcstr key)
{
    TreePopulation& P = trees();
    const pcstr arg = key ? skip_space(key) : "";
    P.kind_pin = *arg && xr_stricmp(arg, "off") && xr_stricmp(arg, "0") ? u64(strtoull(arg, nullptr, 16)) : 0;
    if (P.kind_pin)
        Msg("* [trees] kind pin: only kind %016llx is upgraded (from the next level load)", (unsigned long long)P.kind_pin);
    else
        Msg("* [trees] kind pin: off (from the next level load)");
}

bool da_trees_bb_atlas(DaTreeBbAtlas& out)
{
    const TreePopulation& P = trees();
    if (!P.bb_ready)
        return false;
    out.albedo = kBbAlbedo;
    out.normal = kBbNormal;
    out.material = kBbMaterial;
    out.width = P.bb_w;
    out.height = P.bb_h;
    out.cell = P.bb_cell;
    out.templates = u32(P.templates.size());
    out.sets = u32(P.templates.size() + P.bb_dead.size());
    out.gutter = P.bb_cell / 16;
    out.mips = P.bb_d && P.bb_d->pSurface ? P.bb_mips() : 1u;
    out.R = P.R;
    out.kpx = P.cols.kpx;
    return true;
}

// A cell set's template, and whether the set is its dead look (false: no such set).
static bool bb_set(const TreePopulation& P, u32 set, u32& tmpl, bool& dead)
{
    const u32 n = u32(P.bb.size());
    dead = set >= n;
    tmpl = dead ? (set - n < P.bb_dead.size() ? P.bb_dead[set - n] : ~0u) : set;
    return tmpl < n;
}

bool da_trees_bb_template(u32 set, DaTreeBbTemplate& out)
{
    const TreePopulation& P = trees();
    u32 tmpl;
    bool dead;
    if (!bb_set(P, set, tmpl, dead) || !P.bb[tmpl].placement)
        return false;
    const BbCell& B = P.bb[tmpl];
    const BbView* views = dead ? B.dead_view : B.view;
    const Template& T = P.templates[tmpl];
    out.tmpl = tmpl;
    out.kind = T.kind;
    out.species = T.species;
    out.placement_xform = P.placements[B.placement - 1].xf;
    for (u32 f = 0; f < 8; ++f)
    {
        out.view[f].rect = views[f].rect;
        for (u32 k = 0; k < 4; ++k)
        {
            out.view[f].corner[k] = views[f].corner[k];
            out.view[f].uv[k] = views[f].uv[k];
        }
        out.view[f].normal = views[f].normal;
    }
    out.dirty = dead ? B.dead_dirty : B.dirty;
    out.filled = dead ? B.dead_filled : B.filled;
    out.youth = dead ? B.dead_youth : B.youth;
    out.hemi = dead ? B.dead_hemi : B.hemi;
    out.dead = dead || B.dead_look;
    out.red = !dead && B.red;
    out.mesh = tmpl < P.tmpl_mesh.size() && P.tmpl_mesh[tmpl] != ~0u;
    out.fit = out.mesh ? P.tmpl_fit[tmpl] : 1.f;
    return true;
}

bool da_trees_bb_mesh_draw(CBackend& cmd, const DaTreeBbTemplate& tb, u32 row, bool leaf)
{
    TreePopulation& P = trees();
    if (!tb.mesh || tb.tmpl >= P.tmpl_mesh.size() || P.tmpl_mesh[tb.tmpl] == ~0u || !P.mesh_geom ||
        (leaf && (tb.dead || !(tb.red || leafy(tb.species)))))
        return false;
    // (The billboard's foliage is every leaf: the bake's items stand at z 0.)
    const TreePopulation::Mesh& M = P.meshes[P.tmpl_mesh[tb.tmpl]];
    const u32 level = leaf ? 0u : M.bb_level(), kind = leaf ? 1u : 0u;
    const TreePopulation::MeshLevel& lv = M.lv[level];
    const TreePopulation::IndexRun ir = leaf ? M.leaf_run(0, 0, true) : TreePopulation::IndexRun{lv.ifirst, lv.icount};
    if (!ir.count)
        return false;
    cmd.SRVSManager.SetVSResource(7, P.mesh_v_b.srv);
    cmd.SRVSManager.SetVSResource(8, P.mesh_leaf_b.srv);
    M.constants(cmd, level, kind, row);
    cmd.set_Geometry(P.mesh_geom);
    HW.get_context(cmd.context_id)->IASetIndexBuffer(P.mesh_ib, gvk::FORMAT_R32_UINT, 0);
    cmd.RenderInstanced(gvk::PT_TRIANGLELIST, 0, 0, lv.vcount[kind], ir.first, ir.count / 3, 1);
    return true;
}

void da_trees_bb_mark(u32 set, bool dirty)
{
    TreePopulation& P = trees();
    u32 tmpl;
    bool dead;
    if (!bb_set(P, set, tmpl, dead))
        return;
    BbCell& B = P.bb[tmpl];
    (dead ? B.dead_dirty : B.dirty) = dirty;
    // (Cleared by the bake: its cells hold its picture now.)
    bool& filled = dead ? B.dead_filled : B.filled;
    filled = filled || !dirty;
}
} // namespace xray::render::RENDER_NAMESPACE

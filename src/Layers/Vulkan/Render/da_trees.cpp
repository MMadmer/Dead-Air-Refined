// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The level's plants (docs/dead-air/TREES.md, SHRUBS.md): its trees and its bushes, the population of the vegetation core
// (da_veg.cpp).
//
// Level load: the species, communities, kinds and policy of dead_air_x64_trees.ltx and the bushes' of
// dead_air_x64_shrubs.ltx (da_shrubs.cpp); every stock tree the core's census keyed (an FLOD of tree parts) whose kind the
// data names a TREE or a YOUNG tree becomes a placement on its exact stock transform, its species the kind's or one of its
// community's (a habitat's tree the level's own community's), every stock bush one or more placements on the ground; one
// template a species and model - the species' SpeedTree model (gamedata/meshes/da/trees, da/shrubs) nearest the stock model
// in height and form, fitted to its height -, every template of a model wearing the model's one GPU mesh; the stock FLOD
// leaves its hierarchy whole, its parts staying alive as wind roots. Per frame a plant in the
// view takes its mesh's level by its height on the render, then its billboard from the module's atlas; each sun cascade a
// coarser level, the rain map its crown, the shadowed local lights near the camera a level of their own; a tree's record
// carries its stock root's oscillator as the trunk's sway, a bush bends by its model's bones (r3\da_tree_mesh_bend.h).

#include "stdafx.h"
#include "xrCommon/xr_hash_map.h"
#include "da_trees.h"
#include "da_trees_bake.h"
#include "da_shrubs.h"
#include "da_veg.h"
#include "da_veg_internal.h"
#include "da_st9.h"
#include "da_grass_data.h"
#include "da_temporal.h"
#include "FarCards.h"
#include "FTreeVisual.h"
#include "FHierrarhyVisual.h"
#include "FLOD.h"
#include "xrRender_console.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/Environment.h"
#include "xrCDB/xr_area.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrCore/Memory/Scratch.h"
#include "xrCore/Threading/ParallelFor.hpp"
#include "xrCore/Tuning.h"
#include "xrAssets/Cooked.h"
#include "xrAssets/Lane.h"
#include "xrCommon/xr_hash_map.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"
#include "Layers/Vulkan/Backend/StateManager/SamplerStateCache.h"
#include "Layers/Vulkan/Core/gvk_memory.h"
#include "da_tree_stamps.h"

// The wind field's maths, shared with the shaders (one file, two compilers).
#include "../../../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/da_wind_core.h"

#include <bit>
#include <map>
#include <span>
#include <numeric>
#include <optional>
#include <unordered_map>

namespace xray::render
{
namespace
{
using namespace da_veg;

constexpr u32 kCommunities = 64;
// A SpeedTree model's levels of detail by the tree's height on the render (px): its finest from `finest_px` of the preset
// on, each next one from `next_level` of the one before; the last on to the trees' far distance. At most kStLevels a model.
constexpr u32 kStLevels = 8;
// A SpeedTree model's foliage is the file's finest level on every level of its wood, thinned tree by tree by the size
// of a leaf on the render: while a leaf is `leaf_px` long and longer the tree wears every leaf as the file has it; past
// that the first leaves by their rank stay, each grown about its middle by s = (`leaf_px` over the leaf's length in
// px) ^ `leaf_grows`, and 1 / s^2 of them, so the foliage's area stays and no leaf on the screen is ever much larger
// than a leaf near the eye. A tree's place in that is z (item_word): its height on the render under kStZTop levels
// over the finest one's threshold, in the logarithm, 1 at the last level's end.
// The last leaves a tree wears shrink into their middles over kStThinEdge of the leaves it wears whole
// (r3\da_tree_mesh_leaf_vs.h TREE_MESH_THIN_EDGE).
constexpr float kStThinEdge = 0.2f;
constexpr u32 kStZTop = 2;
// A level's trees are drawn in kStParts parts by their z, each part the leaves its nearest tree wears: the vertex
// shader drops the rest of a farther tree's, and a level in one part ran it for twice the leaves it kept.
constexpr u32 kStParts = 4;
// A part whose nearest tree's leaf is under `triangle_px` long on the render draws each leaf as one triangle over its
// texture's square (three vertices a leaf for four: the foliage's cost is its vertices), the pixel shader cutting what
// reaches past the square. A mesh's flowers and fruits, and its catkins (r3\da_tree_mesh_bloom.vs), thin as the leaves do
// past the distance a flower or a fruit group is under `flower_px` long on the render.
// The billboards' atlas: its width and its cell (px), the cell halved when the level's templates do not fit 4096 lines.
constexpr u32 kBbWidth = 4096, kBbCell = 128;
// The cards an instance of the billboards' draw holds (r3\da_tree_lod.vs).
constexpr u32 kBbDrawCards = 64;
// The atlas pair's names (the facet shader's s_base and s_hemi) and the bake's foliage atlas's (its s_tree_mtl).
constexpr pcstr kBbAlbedo = "$user$da_tree_bb", kBbNormal = "$user$da_tree_bb_nm", kBbMaterial = "$user$da_tree_bb_mtl";

// configs\engine\trees.ltx
struct TreeChoice
{
    float min_scale, young_h[2], young_lead;
    float keeps_species, group, grouped, conifer_other;
    Fvector2 reach;
    float tallest;
    // A SpeedTree model fitted to a stock model of another height: scaled by their heights' ratio within `fit`.
    Fvector2 fit, own_height, own_width, young_spring;

    void Read(const Tuning::Section& in)
    {
        in(min_scale, "min_scale");
        in(young_h[0], "young_h0");
        in(young_h[1], "young_h1");
        young_h[1] = std::max(young_h[1], young_h[0] + 0.5f);
        in(young_lead, "young_lead");
        in(keeps_species, "keeps_species");
        in(group, "group", 1.f);
        in(grouped, "grouped");
        in(conifer_other, "conifer_other");
        in(reach, "reach");
        in(tallest, "tallest");
        in(fit, "fit", 0.01f, 100.f);
        in(own_height, "own_height", 0.01f, 100.f);
        in(own_width, "own_width", 0.01f, 100.f);
        in(young_spring, "young_spring");
    }
};
const Tuning::Table<TreeChoice> g_tree_choice{"engine_trees"};

struct TreeModel
{
    float crown_base, breadth, other_growth, alike;

    void Read(const Tuning::Section& in)
    {
        in(crown_base, "crown_base");
        in(breadth, "breadth");
        in(other_growth, "other_growth");
        in(alike, "alike", 0.f);
    }
};
const Tuning::Table<TreeModel> g_tree_model{"engine_trees_model"};

// One with fewer neighbours has its light and grew in the open.
struct TreeStand
{
    float height, reach;
    Fvector2 reach_between;
    float one_root;
    int sides;

    void Read(const Tuning::Section& in)
    {
        in(height, "height");
        in(reach, "reach");
        in(reach_between, "reach_between");
        in(one_root, "one_root");
        in(sides, "sides", 0, 7);
    }
};
const Tuning::Table<TreeStand> g_tree_stand{"engine_trees_stand"};

struct TreeGround
{
    float deepest, bush_deepest;
    std::array<float, 2> under, search; // a tree's, a bush's
    float around, around_search;
    Fvector2 around_between;

    void Read(const Tuning::Section& in)
    {
        in(deepest, "deepest");
        in(bush_deepest, "bush_deepest", 0.01f);
        in(under, "under");
        in(search, "search");
        in(around, "around");
        in(around_search, "around_search");
        in(around_between, "around_between", -1000.f, 1000.f);
    }
};
const Tuning::Table<TreeGround> g_tree_ground{"engine_trees_ground"};

// The columns of a preset: the billboard's height on the screen (render pixels: a tree of `billboard_tree` metres becomes
// its billboard at that height - the atlas's cells are 128 px), the sun cascades, the share of a SpeedTree model's leaves
// that is drawn and held on the card (`st_leaves`), each leaf grown by its inverse square root: the foliage's area stays.
struct PresetColumns
{
    float bb_px;
    u32 cascades;
    float st_leaves;
};
constexpr u32 kPlantPresets = 5;
struct TreeDetail
{
    std::array<float, kPlantPresets> billboard_px, finest_px, leaves;
    std::array<u32, kPlantPresets> sun_maps;
    float billboard_tree, next_level, morphs_over;
    float leaf_px, leaf_grows, flower_px, triangle_px;
    // Of next_level: the height kStZTop levels over the finest one's threshold, over that threshold, and the logarithm of
    // the heights a tree's z spans.
    float over_finest, z_range;

    void Read(const Tuning::Section& in)
    {
        in(billboard_px, "billboard_px", 1.f, 100000.f);
        in(finest_px, "finest_px", 1.f, 100000.f);
        in(leaves, "leaves", 0.01f, 1.f);
        in(sun_maps, "sun_maps", 0, kCascades);
        in(billboard_tree, "billboard_tree", 0.1f);
        in(next_level, "next_level", 0.05f, 0.95f);
        in(morphs_over, "morphs_over", 0.001f, 1.f);
        in(leaf_px, "leaf_px", 0.1f);
        in(leaf_grows, "leaf_grows");
        in(flower_px, "flower_px", 0.1f);
        in(triangle_px, "triangle_px");
        over_finest = std::pow(next_level, -float(kStZTop));
        z_range = -std::log(next_level) * float(kStLevels + kStZTop);
    }

    PresetColumns columns(u32 preset) const { return {billboard_px[preset], sun_maps[preset], leaves[preset]}; }
};
const Tuning::Table<TreeDetail> g_tree_detail{"engine_trees_detail"};

struct TreeShadows
{
    float leaf_texels;
    Fvector2 leaf_hold;
    u32 lamp_hold;
    float lamp_leaf_texels, card_texels, card_zenith, card_turn, card_day;
    u32 cards;

    void Read(const Tuning::Section& in)
    {
        in(leaf_texels, "leaf_texels");
        in(leaf_hold, "leaf_hold");
        in(lamp_hold, "lamp_hold");
        in(lamp_leaf_texels, "lamp_leaf_texels", 0.01f);
        in(card_texels, "card_texels");
        in(card_zenith, "card_zenith", 0.f, 0.999f);
        in(card_turn, "card_turn");
        in(card_day, "card_day");
        in(cards, "cards", 0, 256); // (the atlas's lines: stamps_create)
    }
};
const Tuning::Table<TreeShadows> g_tree_shadows{"engine_trees_shadows"};

struct TreeWood
{
    // The floors of the wood that collides, and the limbs of a tree that do, the largest by their wood's volume.
    float trunk_radius, limb_radius;
    u32 limbs;
    float solid, round_from;
    std::array<u32, 2> sides;
    float stock_margin, stock_trunk, ground_from, ground_reach;
    shared_str material, trunk_material;
    float foot;
    // The share of a part's skin that is slimmer than where its bark has its true size: the bole, not the tapering top.
    float bark_girth;

    void Read(const Tuning::Section& in)
    {
        in(trunk_radius, "trunk_radius");
        in(limb_radius, "limb_radius");
        in(limbs, "limbs");
        in(solid, "solid");
        in(round_from, "round_from");
        in(sides, "sides", 3, 64);
        in(stock_margin, "stock_margin");
        in(stock_trunk, "stock_trunk");
        in(ground_from, "ground_from");
        in(ground_reach, "ground_reach");
        in(material, "material");
        in(trunk_material, "trunk_material");
        in(foot, "foot");
        in(bark_girth, "bark_girth", 0.f, 1.f);
    }
};
const Tuning::Table<TreeWood> g_tree_wood{"engine_trees_wood"};

struct TreeFoliage
{
    float open_last;
    std::array<float, 2> spring;
    u32 flowers;
    std::array<float, 2> flowers_at_tips;
    float flowers_most;
    std::array<float, 2> flower_size;

    void Read(const Tuning::Section& in)
    {
        in(open_last, "open_last");
        in(spring, "spring");
        in(flowers, "flowers", 0, 100000);
        in(flowers_at_tips, "flowers_at_tips");
        in(flowers_most, "flowers_most");
        in(flower_size, "flower_size");
    }
};
const Tuning::Table<TreeFoliage> g_tree_foliage{"engine_trees_foliage"};

// configs\engine\bushes.ltx. A bush bends the finer the taller it stands on the render.
struct BushDetail
{
    float billboard, mesh_least, gone_px, fades_from, bend_px;

    void Read(const Tuning::Section& in)
    {
        in(billboard, "billboard", 0.01f);
        in(mesh_least, "mesh_least");
        in(gone_px, "gone_px", 0.1f);
        in(fades_from, "fades_from", 0.f, 0.999f);
        in(bend_px, "bend_px", 1.f);
    }
};
const Tuning::Table<BushDetail> g_bush_detail{"engine_bushes_detail"};

struct BushBend
{
    std::array<float, 4> pace;
    float pace_length;
    Fvector2 pace_between;
    float thinnest, flex, flex_length, flex_radius, flex_power;
    Fvector2 flex_between;

    void Read(const Tuning::Section& in)
    {
        in(pace, "pace");
        in(pace_length, "pace_length", 0.001f);
        in(pace_between, "pace_between");
        in(thinnest, "thinnest", 0.0001f);
        in(flex, "flex");
        in(flex_length, "flex_length", 0.001f);
        in(flex_radius, "flex_radius");
        in(flex_power, "flex_power");
        in(flex_between, "flex_between");
    }
};
const Tuning::Table<BushBend> g_bush_bend{"engine_bushes_bend"};

// What a plant's mesh and measures are made by, in the recipe of its piece of the store.
void add_rules(Assets::Recipe& recipe)
{
    const TreeWood& wood = *g_tree_wood;
    for (const float value : {wood.trunk_radius, wood.limb_radius, wood.foot, wood.bark_girth})
        recipe.add(value);
    recipe.add(wood.limbs);
    const TreeFoliage& foliage = *g_tree_foliage;
    recipe.add(foliage.open_last);
    recipe.add(foliage.flowers);
    recipe.add(foliage.flowers_most);
    for (const std::array<float, 2>& pair : {foliage.spring, foliage.flowers_at_tips, foliage.flower_size})
        recipe.add_bytes(pair.data(), sizeof(pair));
    const BushBend& bend = *g_bush_bend;
    recipe.add_bytes(bend.pace.data(), sizeof(bend.pace));
    for (const float value : {bend.pace_length, bend.pace_between.x, bend.pace_between.y, bend.thinnest, bend.flex, bend.flex_length,
             bend.flex_radius, bend.flex_power, bend.flex_between.x, bend.flex_between.y})
        recipe.add(value);
}

// The stock classes of [tree_kinds].
enum TreeClass : u8
{
    tcNone,
    tcTree,  // a standing tree: a SpeedTree model of its species
    tcYoung, // an oversize bush model standing as a young tree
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
        if (!xr_strnicmp(s, kClassNames[c], n) && !isalnum(u8(s[n])) && s[n] != '_')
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
// community (a habitat's: the level's own community stands in for it where the data names one), its height, the height
// its crown starts at and the crown's span (m, model space) and its trunk's centre line from the root up with the
// trunk's radius at each point: the SpeedTree model that stands for it is its species' model nearest it in height and
// crown; the stock trunk's collision is found along that line.
struct Kind
{
    TreeClass cls{tcNone};
    bool dead{}, red{}, conifer{}, sapling{}, habitat{};
    s32 species{-1}, community{-1};
    float h{}, crown_base{}, span{};
    xr_vector<vec::V3> trunk;
    xr_vector<float> trunk_r;
};

struct Data
{
    bool file{};
    // The species by the tables' rows: the bushes' first (da_shrubs.cpp reads them), the trees' from kShrubSpecies on.
    Species species[kSpecies];
    // Their SpeedTree models (`st_models`, under meshes\da), of several heights.
    xr_vector<shared_str> st_models[kSpecies];
    // Which of them are trees of a closed stand (`st_stand`, the rest of st_models grew in the open), a bit a model.
    u32 st_stand[kSpecies]{};
    Community communities[kCommunities];
    xr_node_hash_map<u64, Kind> kinds;
    std::unordered_multimap<u64, FamilyRow> families;
    // [tree_policy]: the smallest scale; a tree's youth by its height (young_h0: a sapling up to it, young_h1: grown from
    // it), the days a sapling's spring leads the old trees' by; the grass communities of wet ground, the species that seek
    // it and how many times their share they take there.
    float min_scale{}, young_lead{};
    float young_h[2]{};
    u32 wet_ground{};
    bool wet_species[kSpecies]{};
    float wet_pull{1.f};
    // A species' dead look (the variant <name>_dead; -1 none).
    s16 dead_of[kSpecies]{};
    s8 red_comm{-1};
    // [tree_levels]: the community each level's habitat trees take.
    xr_vector<std::pair<shared_str, s8>> level_comm;
};
Data g_data;

// A tree species' row.
s32 species_by_name(pcstr name) { return row_by_name(g_data.species, kShrubSpecies, kSpecies, name); }
s32 community_by_name(pcstr name) { return row_by_name(g_data.communities, 0, kCommunities, name); }

bool conifer_species(const Species& S) { return S.evergreen > 0.5f || S.leaf_kind == lkNeedles; }

void data_reload()
{
    g_data.~Data();
    new (&g_data) Data();
    std::fill(std::begin(g_data.dead_of), std::end(g_data.dead_of), s16(-1));
    g_data.min_scale = g_tree_choice->min_scale;
    g_data.young_lead = g_tree_choice->young_lead;
    std::copy(std::begin(g_tree_choice->young_h), std::end(g_tree_choice->young_h), g_data.young_h);
    shrubs_read(g_data.species, g_data.st_models);
    if (!FS.exist("$game_config$", "dead_air_x64_trees.ltx"))
        return;
    string_path fn;
    FS.update_path(fn, "$game_config$", "dead_air_x64_trees.ltx");
    CInifile ini(fn, TRUE);
    g_data.file = true;
    for (u32 i = kShrubSpecies; i < kSpecies; ++i)
    {
        string64 name;
        xr_sprintf(name, "tree_species_%u", i - kShrubSpecies + 1);
        if (!ini.section_exist(name))
            continue;
        const CInifile::Sect& s = ini.r_section(name);
        parse_species(s, g_data.species[i], &class_bits);
        pcstr id = da_ini_value(s, "name");
        g_data.species[i].name = id ? skip_space(id) : name;
        // (A species wears the models of its st_models that are there; one that names none is no species.)
        xr_vector<shared_str>& models = g_data.st_models[i];
        read_models(s, "st_models", "trees", g_data.species[i].name.c_str(), models);
        const u32 open = u32(models.size());
        read_models(s, "st_stand", "trees", g_data.species[i].name.c_str(), models);
        for (u32 k = open; k < models.size(); ++k)
            g_data.st_stand[i] |= 1u << k;
        if (models.empty())
        {
            Msg("! [trees] data: species %s has no SpeedTree model (st_models) in meshes\\da\\trees: it is no species",
                g_data.species[i].name.c_str());
            g_data.species[i] = Species{};
        }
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
    //  A community by a name of its own - a module's, [tree_community_<module>_<name>], for the levels it brings - takes
    //  a free slot after the numbered ones, which keep theirs. Its name is the section's unless it says another.
    {
        u32 slot = 0;
        for (const CInifile::Sect* sect : ini.sections())
        {
            pcstr section = sect->Name.c_str();
            constexpr size_t prefix = sizeof("tree_community_") - 1;
            if (strncmp(section, "tree_community_", prefix) != 0 || !section[prefix])
                continue;
            if (std::all_of(section + prefix, section + xr_strlen(section), [](char ch) { return ch >= '0' && ch <= '9'; }))
                continue;
            while (slot < kCommunities && g_data.communities[slot].used)
                ++slot;
            if (slot == kCommunities)
            {
                Msg("! [trees] no room for the community [%s]: %u at most", section, kCommunities);
                break;
            }
            Community& c = g_data.communities[slot];
            pcstr id = da_ini_value(*sect, "name");
            c.name = id ? skip_space(id) : section;
            parse_community(*sect, c, 16, &species_by_name);
        }
    }
    for (u32 i = kShrubSpecies; i < kSpecies; ++i)
        if (g_data.species[i].used)
        {
            string128 name;
            xr_sprintf(name, "%s_dead", g_data.species[i].name.c_str());
            g_data.dead_of[i] = s16(species_by_name(name));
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
        read_float(s, "min_scale", g_data.min_scale);
        read_float(s, "young_lead", g_data.young_lead);
        g_data.young_lead = std::clamp(g_data.young_lead, 0.f, 60.f);
        read_float(s, "young_h0", g_data.young_h[0]);
        read_float(s, "young_h1", g_data.young_h[1]);
        g_data.young_h[1] = std::max(g_data.young_h[1], g_data.young_h[0] + 0.5f);
        read_float(s, "wet_pull", g_data.wet_pull);
        string256 item;
        if (pcstr v = da_ini_value(s, "wet_species"))
            for (u32 i = 0, n = _GetItemCount(v); i < n; ++i)
                if (const s32 sp = species_by_name(skip_space(_GetItem(v, i, item))); sp >= 0)
                    g_data.wet_species[sp] = true;
        if (pcstr v = da_ini_value(s, "wet_ground"))
            for (u32 i = 0, n = _GetItemCount(v); i < n; ++i)
            {
                pcstr name = skip_space(_GetItem(v, i, item));
                for (u32 gc = 0; gc < da_grass_communities; ++gc)
                    if (!xr_stricmp(da_grass_community_name(gc), name))
                        g_data.wet_ground |= 1u << gc;
            }
        if (pcstr v = da_ini_value(s, "red_community"))
            g_data.red_comm = s8(community_by_name(skip_space(v)));
    }
    // The stock models: "<kind key> = CLASS[, dead][, red][, conifer][, sapling][, habitat][, species=<id>|community=<name>]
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
                else if (!xr_strnicmp(f, "species=", 8))
                    k.species = species_by_name(skip_space(f + 8));
                else if (!xr_strnicmp(f, "community=", 10))
                    k.community = community_by_name(skip_space(f + 10));
                else if (!xr_strnicmp(f, "h=", 2))
                    k.h = float(atof(f + 2));
                else if (!xr_strnicmp(f, "cb=", 3))
                    k.crown_base = float(atof(f + 3));
                else if (!xr_strnicmp(f, "w=", 2))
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
                        it->second.trunk.push_back(vec::v3(v[0], v[1], v[2]));
                        it->second.trunk_r.push_back(v[3]);
                    }
                    k = 0;
                }
            }
        }
    if (ini.section_exist("tree_families"))
        parse_families(ini.r_section("tree_families"), g_data.families);
    u32 species = 0, communities = 0;
    for (u32 i = kShrubSpecies; i < kSpecies; ++i)
        species += g_data.species[i].used ? 1 : 0;
    for (const Community& c : g_data.communities)
        communities += c.used ? 1 : 0;
    Msg("* [trees] data: %u species in %u communities, %u stock models (%u other compiles)", species, communities,
        u32(g_data.kinds.size()), u32(g_data.families.size()));
}

// A plant's placement. A stock tree's: its FLOD, its exact transform, its wind root, its light, its kind, its species. A
// bush's: the FLOD it stands for with the others of it, its root upright on the ground, its height (top) and its breadth.
struct Placement
{
    bool bush{};
    float width{};
    u32 candidate{};
    FHierrarhyVisual* parent{};
    CRenderVisual* flod{};
    u64 kind{};
    const Kind* k{};
    const FTreeVisual* wind{};
    Fmatrix xf{};
    // How far under its stock place the tree stands (m, in xf already): its base nowhere over the ground.
    float sunk{};
    float hemi{1.f}, sun{1.f};
    // The stock billboard's mean vertex light: the far billboard's.
    float bb_hemi{}; // the mean light of its billboards, 0..1
    float top{};
    s32 species{-1};
    bool dead{}, red{};
    // It stands in a grove (find_stands).
    bool stand{};
    float youth{};
    u32 tmpl{~0u};
};

// The collision of a template, template space: its trunk and its thickest limbs as chains of rings (x y z r), a ring where
// the line has gone a few radii on, each chain ending where the wood thins below its floor. The stock tree's own
// triangles give way to it in the level's collision (Trees::collide).
struct Hull
{
    xr_vector<Fvector4> rings;
    xr_vector<u32> chains; // the first ring of each chain, then the end
    xr_vector<Fvector> foot; // the rim of the wood's base: it stands in the ground all round
};

// A SpeedTree model's collision: its collision objects, each
// capsule a chain of two rings (the lowest first - the trunk -, a sphere a capsule of its radius upright); a model without
// them, its bones - the trunk's chain from the root bone on through the thickest child at every fork, and the thickest
// limbs off it by their volume, each a chain of its bones' joints, every chain ending where its bones thin below the
// floors.
void make_hull(const da_st9::Model& M, Hull& out)
{
    out = Hull{};
    const auto ring = [](const da_st9::V3& p, float r) { return Fvector4{p.x, p.y, p.z, r}; };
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
    follow(root, g_tree_wood->trunk_radius, trunk);
    xr_vector<u8> on_trunk(n, 0);
    for (const u32 b : trunk)
        on_trunk[b] = 1;
    xr_vector<std::pair<float, xr_vector<u32>>> limbs;
    for (u32 k = 0; k < n; ++k)
        if (!on_trunk[k] && parent[k] != ~0u && on_trunk[parent[k]])
        {
            xr_vector<u32> chain;
            follow(k, g_tree_wood->limb_radius, chain);
            if (!chain.empty())
                limbs.emplace_back(volume(chain), std::move(chain));
        }
    std::stable_sort(limbs.begin(), limbs.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    if (limbs.size() > g_tree_wood->limbs)
        limbs.resize(g_tree_wood->limbs);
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

// Of a bush's stems' feet the outermost each way round.
Hull bush_rim(const xr_vector<Fvector>& feet)
{
    Fvector rim[8];
    float far2[8];
    std::fill(std::begin(far2), std::end(far2), -1.f);
    for (const Fvector& p : feet)
    {
        const u32 side = std::min(u32((std::atan2(p.x, p.z) + PI) / (PI / 4.f)), 7u);
        if (const float r2 = p.x * p.x + p.z * p.z; r2 > far2[side])
        {
            far2[side] = r2;
            rim[side] = p;
        }
    }
    Hull out;
    for (u32 side = 0; side < 8; ++side)
        if (far2[side] >= 0.f)
            out.foot.push_back(rim[side]);
    return out;
}

// All of a species that goes into its mesh of a model: its vertices, its leaves' season order and the sites of its flowers,
// fruits and catkins (Trees::pack).
auto look_of(u32 species)
{
    const Species& s = g_data.species[species];
    return std::make_tuple(species < kShrubSpecies, s.autumn_order[0], s.autumn_order[1], s.bloom_tip, s.bloom_share, s.bloom_m2,
        s.bloom_size, s.bloom_from, s.bloom_droop, s.fruit_size, s.catkin_share, s.catkin_m2, s.catkin_len, s.catkin_droop);
}
// Whether two species make one mesh of a model.
bool same_look(u32 a, u32 b) { return a == b || look_of(a) == look_of(b); }

// The version of a plant's mesh and measures in the store of cooked data (docs/dead-air/ASSETS.md): it rises with every
// change of what they are made by - da_st9.cpp, make_hull, Trees::shape and Trees::pack with their constants - and of
// their layout.
constexpr u32 kPlantVersion = 2;

// A view of a template's billboard, one of eight round the tree: its rect in the module's atlas (u0 v0 u1 v1, its cell
// inset by the gutter), its quad in the template's space over the model's outline (round from the top left as it is
// seen), each corner's uv in the atlas, and the way it is looked along.
struct BbView
{
    Fvector4 rect{};
    Fvector corner[4]{};
    Fvector2 uv[4]{};
    Fvector normal{};
};
// A template's billboard: its eight views, whether they are to be baked again and hold a picture (the bake,
// da_trees_bake.cpp); the look the bake gives it: its trees' mean youth, its species' dead look (bare, the dead bark, the
// snow), the Red Forest's needles, their mean hemisphere light over their facets' vertex light.
struct BbCell
{
    BbView view[8];
    u32 placement{};
    bool filled{}, dirty{true};
    float youth{}, hemi{};
    bool dead{}, red{}, bush{};
};

// View f of a billboard: the way it is looked along and what is to its right.
Fvector view_dir(u32 f) { return Fvector{std::sin(0.25f * PI * float(f)), 0.f, std::cos(0.25f * PI * float(f))}; }
Fvector view_right(u32 f) { return Fvector{std::cos(0.25f * PI * float(f)), 0.f, -std::sin(0.25f * PI * float(f))}; }

// A triangle's area in texture coordinates within the texture's square (the part the leaf's texture can cover).
float square_area(const float (&uv)[3][2])
{
    // (Nearly every one lies in the square whole.)
    const auto within = [](const float (&p)[2]) { return p[0] >= 0.f && p[0] <= 1.f && p[1] >= 0.f && p[1] <= 1.f; };
    if (within(uv[0]) && within(uv[1]) && within(uv[2]))
        return 0.5f * std::abs((uv[1][0] - uv[0][0]) * (uv[2][1] - uv[0][1]) - (uv[2][0] - uv[0][0]) * (uv[1][1] - uv[0][1]));

    float a[10][2], b[10][2];
    u32 n = 3;
    for (u32 k = 0; k < 3; ++k)
        a[k][0] = uv[k][0], a[k][1] = uv[k][1];
    // (Clipped by the square's four sides in turn: axis, side, keep below or above.)
    for (u32 e = 0; e < 4 && n; ++e)
    {
        const u32 ax = e & 1u;
        const float lim = e < 2 ? 0.f : 1.f;
        const auto in = [&](const float* p) { return e < 2 ? p[ax] >= lim : p[ax] <= lim; };
        u32 m = 0;
        for (u32 k = 0; k < n; ++k)
        {
            const float *p = a[k], *q = a[(k + 1) % n];
            const bool ip = in(p), iq = in(q);
            if (ip)
                b[m][0] = p[0], b[m][1] = p[1], ++m;
            if (ip != iq)
            {
                const float t = (lim - p[ax]) / (q[ax] - p[ax]);
                b[m][0] = p[0] + (q[0] - p[0]) * t, b[m][1] = p[1] + (q[1] - p[1]) * t, ++m;
            }
        }
        n = m;
        std::memcpy(a, b, sizeof(float) * 2 * m);
    }
    float area = 0.f;
    for (u32 k = 1; k + 1 < n; ++k)
        area += (a[k][0] - a[0][0]) * (a[k + 1][1] - a[0][1]) - (a[k + 1][0] - a[0][0]) * (a[k][1] - a[0][1]);
    return 0.5f * std::abs(area);
}

// The 3x3 of a transform: its determinant.
float det3(const Fmatrix& m)
{
    Fvector c;
    c.crossproduct(m.j, m.k);
    return m.i.dotproduct(c);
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
// The population
// ======================================================================================================
class Plants final : public Population
{
public:
    u32 preset{2};
    PresetColumns cols{};
    float R{};      // the billboards from here this frame (m)
    float lod{1.f}; // r__trees_lod_scale (QA)
    u64 kind_pin{}; // QA: only this kind is upgraded
    // QA: the species every tree grows and every bush, by name (resolved at the level load). Plain characters: the
    // population is a static that outlives the string pool.
    string64 species_pin{}, bush_pin{};
    xr_vector<Placement> placements;
    xr_vector<Hull> hulls; // a template's collision
    // The billboards: the atlas pair, each template's cells, their shader, the cards' index buffer (SV_VertexID only: the
    // vertex stream is a placeholder), this frame's billboards and their records.
    ref_rt bb_d, bb_nm;
    u32 bb_w{}, bb_h{}, bb_cell{};
    xr_vector<BbCell> bb;
    ref_shader s_bb;
    GpuBuffer bb_cards_b;
    VertexStagingBuffer bb_vb;
    IndexStagingBuffer bb_ib;
    ref_geom bb_geom;
    bool bb_ready{};
    struct BbItem
    {
        float d;
        u32 inst;
        float alpha;
    };
    xr_vector<BbItem> bb_frame;
    xr_vector<BbItem> bb_sink[kFrameSinks];
    // A card (r3\da_tree_lod.vs).
    struct BbCard
    {
        Fvector corner;
        float hemi;
        Fvector across;
        u32 cells;
        Fvector down;
        u32 alpha_factor;
    };
    static_assert(sizeof(BbCard) == 48);
    xr_vector<BbCard> bb_cards;
    u32 bb_drawn{};

    // ---- SpeedTree models (docs/dead-air/TREES.md, "SpeedTree models") ----
    // One GPU mesh a model and its species' look (same_look, so a species and its variants wear one mesh), every
    // template of them wearing it (a tree's size is in its instance's transform). A level's wood and foliage each a run
    // of the vertex buffer (vbase, vcount) and of the index buffer (ifirst, icount: the wood's 32-bit indices from its
    // run's first vertex). The foliage is one run of vertices for every level, its leaves by rank, as the file has them
    // and then each as one triangle: part p of a level draws the first of them (leaf_first[p], leaf_i[p]: their
    // indices, the file's or the triangles') - the leaves its nearest tree wears (leaf_levels, by the preset's share;
    // `leaves` and `scale` the level's nearest tree's); a tree farther in the part drops the rest of its own in the
    // vertex shader. The model's bounding sphere (model space) for the view's cut.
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
        // A bush's: it bends by its axes, its bones (build_axes): their first in the axis buffer, how many of them have a
        // level under 1 .. Template::kAxisLevels.
        bool bush{};
        u32 axis_first{}, axes[Template::kAxisLevels]{};
        u32 levels{};
        MeshLevel lv[kStLevels];
        // The leaves: the first one's record, their count, how many of them the card holds (keep_leaves), the file's
        // leaves' indices - their first, the count of the first k of them (leaf_held + 1 entries) - and the triangles'
        // first (three a leaf), a leaf's mean length (model space).
        u32 leaf0{}, leaf_n{}, leaf_held{}, quad_first{}, tri_first{};
        xr_vector<u32> leaf_idx;
        float leaf_len{};
        // The inverse of a leaf card's mean area in its texture's square: the quads' (the file's leaves) and the
        // triangles' (the far parts').
        float card_quad{1.f}, card_tri{1.f};
        bool cards{}; // every leaf on the whole square of its texture (card_leaf): the view picks them one by one (plan_picks)
        // The species whose look it has. The flowers', fruits' and catkins' sites: the species' season decides which of
        // them show; the first record, the catkins' count and after them the flowers', by their rank; the length of the
        // larger of its flower and fruit; the thinning's a (z's b is the leaves').
        u32 species{}, bloom0{}, catkin_n{}, bloom_n{};
        float bloom_len{}, bloom_a{};
        // The thinning at the preset (leaf_levels; r3\da_tree_mesh_leaf_vs.h): the leaves a tree wears at most, a tree's
        // scale s = max(1, u), u = thin_a * exp(thin_b * z), and the preset's growth of every leaf.
        float thin_n{}, thin_a{}, thin_b{}, thin_w{1.f};
        // z's range (the logarithm of the heights it spans) and a level's z where the level begins.
        static float z_range() { return g_tree_detail->z_range; }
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
            const TreeDetail& law = *g_tree_detail;
            // (A leaf's length on the render of a tree at z 0 - px0 - over `leaf_px`.)
            const float px0 = leaf_len / std::max(height, 0.1f) * top_px * law.over_finest;
            thin_a = std::pow(std::max(px0 / law.leaf_px, 1e-3f), -law.leaf_grows);
            thin_b = law.leaf_grows * z_range();
            bloom_a = std::pow(std::max(bloom_len / std::max(height, 0.1f) * top_px * law.over_finest / law.flower_px, 1e-3f), -law.leaf_grows);
            for (u32 e = 0; e < levels; ++e)
            {
                MeshLevel& L = lv[e];
                for (u32 p = 0; p < kStParts; ++p)
                {
                    // (The leaves worn whole and the shrinking ones past them, as the vertex shader counts them.)
                    const float u = thin_a * std::exp(thin_b * part_z(e, p));
                    const float worn = std::min(thin_n, thin_n * (1.f + kStThinEdge) / (u * u * (1.f + kStThinEdge / 3.f)));
                    const u32 n = leaf_held ? std::clamp(u32(std::ceil(worn)), 1u, leaf_held) : 0u;
                    const bool tri = px0 * std::exp(-z_range() * part_z(e, p)) < law.triangle_px;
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
        // The sites that show on the season's day: the catkins while they hang, the flowers' and the fruits' share of
        // theirs (a bush's own lead on the season within the margin); none of a species out of its season.
        IndexRun bloom_sites() const
        {
            if (!blooming(species))
                return {0, 0};
            const Fvector4* t = tables() + kTabSeas + species * kSeasF4;
            const bool catkins = t[2].x > 0.25f && t[2].x < 2.99f;
            const float share = std::max(t[1].x, t[1].z);
            const u32 n = share > 0.01f ? std::min(u32(std::ceil(float(bloom_n) * (share + 0.1f))), bloom_n) : 0u;
            return {catkins ? 0u : catkin_n, (catkins ? catkin_n : 0u) + n};
        }
        Fvector crown{}; // the crown's middle (model space)
        float height{};
        Fvector bound_c{};
        float bound_r{};
        // The level its billboard is baked from: the coarsest that still has every limb (the last but one of three and
        // more; the last's limbs are thinned for the far shadow cascade and the rain map).
        u32 bb_level() const { return levels > 2 ? levels - 2 : levels - 1; }
        // A draw's constants (r3\da_tree_mesh_vs.h): da_tree_mesh - the run's first vertex (of the wood's vertices or the
        // foliage's), the draw's first item and the
        // first leaf's record, each an integer's bits (a float holds one exactly only up to 2^24); da_tree_mesh_b - the
        // crown's middle and the height; a foliage draw's da_tree_mesh_lod - the thinning (thin_n, thin_a, thin_b, thin_w).
        void constants(CBackend& cmd, u32 level, u32 kind, u32 item0) const
        {
            const MeshLevel& L = lv[level];
            cmd.set_c("da_tree_mesh", std::bit_cast<float>(L.vbase[kind]), std::bit_cast<float>(item0), std::bit_cast<float>(leaf0), 0.f);
            cmd.set_c("da_tree_mesh_b", crown.x, crown.y, crown.z, height);
            if (kind)
                cmd.set_c("da_tree_mesh_lod", thin_n, thin_a, thin_b, thin_w);
        }
        // The flowers' draw's (r3\da_tree_mesh_bloom.vs): the first site's record, the thinning's y and z.
        void bloom_constants(CBackend& cmd, u32 item0) const
        {
            cmd.set_c("da_tree_mesh", 0.f, std::bit_cast<float>(item0), std::bit_cast<float>(bloom0), 0.f);
            cmd.set_c("da_tree_mesh_b", crown.x, crown.y, crown.z, height);
            cmd.set_c("da_tree_mesh_lod", 0.f, bloom_a, thin_b, 1.f);
        }
    };
    xr_vector<Mesh> meshes;
    // A SpeedTree model as its GPU mesh holds it, for a species' look: the vertices, the leaves' records and the indices
    // from the mesh's own first ones.
    struct PackedNumbers
    {
        u32 axes_upto[Template::kAxisLevels]{};
        MeshLevel lv[kStLevels];
        u32 levels{}, tris[kStLevels]{}, leaf_n{}, max_v{}, quad_first{}, tri_first{};
        float leaf_len{}, card_quad{1.f}, card_tri{1.f};
        u32 cards{}; // whether each of its leaves is one (card_leaf)
    };
    struct Packed : PackedNumbers
    {
        u32 species{};
        xr_vector<u32> verts, lverts, leaves, indices, leaf_idx, sites[2], axes;
        float ms{}; // it was built in; 0 for one out of the store of cooked data
        std::optional<Assets::Recipe> to_keep; // of one the store lacks

        std::array<xr_vector<u32>*, 8> streams() { return {&verts, &lverts, &leaves, &indices, &leaf_idx, &sites[0], &sites[1], &axes}; }
    };
    struct StMeasures
    {
        Fvector lo{}, hi{};
        float height{}, crown_base{}, crown_r{};
        u32 bones{};
        Fvector2 outline[8]{};
    };
    // A species' SpeedTree model (meshes\da\<name>), read at its first use: its measures, its collision, the rim of its
    // wood's base and its billboards' outline, which stay, and its meshes, which go once they are on the GPU.
    struct StModel : StMeasures
    {
        bool tried{}, ok{};
        float read_ms{}; // its file, or its pieces of the store
        Hull hull;
        xr_vector<Packed> packed;

        Packed* as(u32 species)
        {
            for (Packed& p : packed)
                if (same_look(p.species, species))
                    return &p;
            return nullptr;
        }
    };
    xr_map<shared_str, StModel> st_models;
    // The share of their leaves the meshes on the card were made with.
    float held_leaves{};
    // What the meshes' thinning was made for (leaf_levels): the preset's share of the leaves and its finest level's
    // threshold.
    float mesh_thin[2]{};
    void mesh_thinning()
    {
        const float want[2] = {cols.st_leaves, g_tree_detail->finest_px[preset] / std::max(lod, 0.05f)};
        if (std::equal(want, want + 2, mesh_thin))
            return;
        std::copy(want, want + 2, mesh_thin);
        for (Mesh& M : meshes)
            M.leaf_levels(want[0], want[1]);
    }
    xr_vector<u32> tmpl_mesh; // a template's mesh
    xr_vector<std::array<Fvector2, 8>> outlines; // a template's breadth across each of its billboard's views (view_right)
    MeshShaders s_mesh;
    // The wood's vertices (36 bytes each), the foliage's (32 bytes each), the leaves', flowers', items' and lights' records.
    GpuBuffer mesh_v_b, mesh_lv_b, mesh_leaf_b, mesh_bloom_b, mesh_item_b, mesh_light_b;
    u32 bloom_first{}; // the sites' quads in the index buffer, six indices each, from a model's first site
    u32 leaf_squares{}; // and the picked leaves' (kPickDraw of them)
    VertexStagingBuffer mesh_vb;
    IndexStagingBuffer mesh_ib;
    ref_geom mesh_geom;
    // The frame's draws of the meshes: an item a tree in a list (a pass or a shadowed light, its mesh, level and flags,
    // list_of), its record and its word (item_word: its morph toward the next level, its fade into the billboard); the
    // lists' runs of the item buffer once sorted.
    // An item's place in the pass's walk (`order`: near to far in the view, the cascades' own order in a map) and a run's
    // nearest item's (`nearest`, its first: sort_items keeps the walk's order inside a list).
    struct MeshItem
    {
        u32 list, rec, word, order{};
    };
    struct MeshRange
    {
        u32 list, first, count, nearest{};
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
    u32 mesh_light_seen[kStLevels]{}, mesh_light_level_tris[kStLevels]{};

    void merge_run(u32 k) override
    {
        bb_frame.insert(bb_frame.end(), bb_sink[k].begin(), bb_sink[k].end());
        bb_sink[k].clear();
        for (const StampItem& it : stamp_sink[k])
            if (const u32 rec = frame_slot[it.rec]; rec != ~0u)
            {
                stamp_frame.push_back({it.pass, rec, it.word});
                ++mesh_pass_n[it.pass];
            }
        stamp_sink[k].clear();
        for (const MeshItem& it : mesh_sink[k])
            if (const u32 rec = frame_slot[it.rec]; rec != ~0u)
            {
                mesh_frame.push_back({it.list, rec, it.word});
                ++mesh_pass_n[list_slot(it.list)];
            }
        mesh_sink[k].clear();
    }

    float reach() const override { return std::max(R, latch().far_plane); }
    // How far a plant stands as its mesh: a tree to R, a bush by its own height.
    float mesh_reach(const Instance& I) const
    {
        if (!I.bush)
            return R;
        const BushDetail& bush = *g_bush_detail;
        return std::clamp(R * I.tree_h / (g_tree_detail->billboard_tree * bush.billboard), std::min(bush.mesh_least * lod, R), R);
    }
    // (Past that a plant with a billboard is its billboard alone: no record.)
    bool needs_record(u32 i, float d) const override { return d < mesh_reach(instances[i]) || !has_bb(i); }
    float bend_detail(u32 i, float d) const override
    {
        const float px = instances[i].tree_h * latch().px_per_m / std::max(d, 1.f);
        return std::clamp(1.f + std::log2(std::max(px, 1.f) / g_bush_detail->bend_px), 0.f, float(Template::kAxisLevels));
    }
    // (A template's billboard once the bake has drawn its cells: until then its plants keep their mesh's last level.)
    bool has_bb(u32 i) const
    {
        const u32 t = instances[i].tmpl;
        return bb_ready && t < bb.size() && bb[t].placement && bb[t].filled;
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
    void apply_preset(u32 p) override { preset = std::min(p, kPlantPresets - 1); }

    void frame_begin() override
    {
        cols = g_tree_detail->columns(preset);
        lod = ps_r__trees_lod_scale;
        mesh_thinning();
        // The billboard's distance: where the reference tree stands the preset's pixels tall on the render (the
        // upscaler's input).
        R = g_tree_detail->billboard_tree * latch().px_per_m / cols.bb_px * lod;
        bb_frame.clear();
        bb_cards.clear();
        mesh_frame.clear();
        stamp_frame.clear();
        std::fill(std::begin(mesh_pass_n), std::end(mesh_pass_n), 0u);
        stamps_frame();
    }

    // QA (r__dbg_trees): 1 the wood, 8 the foliage, 512 every shadow map and the rain map (256 the billboards:
    // render_billboards).
    static bool skip_draw(MeshPart part, u32 pass)
    {
        return (ps_r__dbg_trees & (part == mpLeaf ? 8 : 1)) || (pass && (ps_r__dbg_trees & 512));
    }

    void fill_tables(float day, Fvector4* tables) override
    {
        for (u32 s = 0; s < kSpecies; ++s)
        {
            if (!g_data.species[s].used)
                continue;
            fill_profile(g_data.species[s], &tables[s * kProfF4]);
            fill_season(g_data.species[s], day, &tables[kTabSeas + s * kSeasF4], s < kShrubSpecies ? 0.f : g_data.young_lead);
        }
        fill_cards(&tables[kTabCards]);
    }

    void rays(DaVegRays& out) const override
    {
        if (!mesh_geom)
            return;
        out.wood = mesh_v_b.buf;
        out.foliage = mesh_lv_b.buf;
        out.leaves = mesh_leaf_b.buf;
        out.indices = mesh_ib;
        // The share of a triangle its inscribed oval takes: pi / (3 sqrt 3).
        constexpr float kOval = 0.6046f;
        out.models.reserve(meshes.size());
        for (const Mesh& M : meshes)
        {
            const MeshLevel &wood = M.lv[M.bb_level()], &leaves = M.lv[0];
            const float cover = std::clamp(g_data.species[M.species].leaf_cover * M.card_tri / kOval, 0.f, 1.f);
            const u32 n = std::min(u32(std::ceil(float(M.leaf_n) * cover)), M.leaf_held);
            out.models.push_back({{wood.vbase[0], wood.vcount[0], wood.ifirst, wood.icount},
                {leaves.vbase[1], leaves.vcount[1], M.tri_first, n * 3}, M.leaf0});
        }
        out.plants.reserve(instances.size());
        for (const Instance& I : instances)
        {
            DaVegRays::Plant& P = out.plants.emplace_back();
            P.world.identity();
            P.world.i.set(I.row[0][0], I.row[1][0], I.row[2][0]);
            P.world.j.set(I.row[0][1], I.row[1][1], I.row[2][1]);
            P.world.k.set(I.row[0][2], I.row[1][2], I.row[2][2]);
            P.world.c.set(I.row[0][3], I.row[1][3], I.row[2][3]);
            P.model = tmpl_mesh[I.tmpl];
            P.species = I.species;
            P.foot = I.row[1][3] + I.ground;
            P.hemi = std::clamp(I.hemi, 0.f, 1.f);
            P.youth = I.youth;
            P.pheno = I.pheno;
            P.lead = I.lead;
            P.bush = I.bush;
            P.dead = I.dead;
            P.red = I.red;
        }
    }

    // ---- Level load ----
    StModel* st_model(const shared_str& name, u32 species)
    {
        StModel& e = st_models[name];
        if (!e.tried || (e.ok && !e.as(species)))
            read_model(name, {&species, 1}, e);
        e.tried = true;
        return e.ok ? &e : nullptr;
    }
    struct Wanted
    {
        bool species[kSpecies]{};
        // `dead`: what stands dead of them too.
        void community(s32 comm, bool dead)
        {
            if (comm < 0)
                return;
            for (u32 i = 0; i < g_data.communities[comm].count; ++i)
            {
                const u8 s = g_data.communities[comm].species[i];
                species[s] = true;
                if (dead && g_data.dead_of[s] >= 0)
                    species[g_data.dead_of[s]] = true;
            }
        }
    };
    // A model to read, for a species of every look it is worn in.
    struct ModelFile
    {
        shared_str name;
        StModel* model;
        xr_vector<u32> species;
    };
    // Side by side on the task pool.
    void read_files(const xr_vector<ModelFile>& files)
    {
        if (files.empty())
            return;
        const auto read = [this, &files](const TaskRange<size_t>& range) {
            for (size_t i = range.begin(); i != range.end(); ++i)
                read_model(files[i].name, files[i].species, *files[i].model);
        };
        xr_parallel_for("trees: models", TaskRange<size_t>(0, files.size(), 1), read);
    }
    // What was not read yet of the species' models.
    void read_models_of(const Wanted& wanted)
    {
        xr_vector<ModelFile> files;
        for (u32 species = 0; species < kSpecies; ++species)
            if (wanted.species[species])
                for (const shared_str& name : g_data.st_models[species])
                {
                    StModel& e = st_models[name];
                    const auto file = std::ranges::find(files, &e, &ModelFile::model);
                    if (file == files.end())
                    {
                        // (One that was read already is read again for a look it has no mesh of.)
                        if (!e.tried || (e.ok && !e.as(species)))
                            files.push_back({name, &e, {species}});
                        e.tried = true;
                    }
                    else if (std::none_of(file->species.begin(), file->species.end(), [species](u32 s) { return same_look(s, species); }))
                        file->species.push_back(species);
                }
        read_files(files);
    }
    // A model's piece of the store for a species' look: its measures, the mesh's numbers, the hull's three lists and the
    // mesh's streams.
    static Assets::Recipe recipe_of(const Assets::Recipe& file, u32 species)
    {
        Assets::Recipe recipe = file;
        std::apply([&recipe](auto... part) { (recipe.add(part), ...); }, look_of(species));
        return recipe;
    }
    static bool take_cooked(const Assets::Recipe& recipe, u32 species, StModel& e)
    {
        const Assets::Cooked piece = Assets::cooked().find(recipe);
        const StMeasures* measures = piece.one<StMeasures>(0);
        const PackedNumbers* numbers = piece.one<PackedNumbers>(1);
        if (!measures || !numbers)
            return false;
        static_cast<StMeasures&>(e) = *measures;
        const auto take = [&piece](auto& out, size_t part) {
            const auto from = piece.all<typename std::remove_reference_t<decltype(out)>::value_type>(part);
            out.assign(from.begin(), from.end());
        };
        take(e.hull.rings, 2);
        take(e.hull.chains, 3);
        take(e.hull.foot, 4);
        Packed& p = e.packed.emplace_back();
        static_cast<PackedNumbers&>(p) = *numbers;
        p.species = species;
        size_t part = 5;
        for (xr_vector<u32>* stream : p.streams())
            take(*stream, part++);
        return true;
    }
    // A mesh the store lacks is written beside the game, whole, before the preset takes leaves of it.
    class Keeping final : public Assets::Work
    {
    public:
        Keeping(const StModel& model, Packed mesh) : m_measures(model), m_hull(model.hull), m_mesh(std::move(mesh)) {}
        void load() override
        {
            const PackedNumbers& numbers = m_mesh;
            xr_vector<Platform::Bytes> parts{Platform::bytes_of(&m_measures, sizeof(m_measures)),
                Platform::bytes_of(&numbers, sizeof(numbers)), Platform::bytes_of(m_hull.rings), Platform::bytes_of(m_hull.chains),
                Platform::bytes_of(m_hull.foot)};
            for (const xr_vector<u32>* stream : m_mesh.streams())
                parts.push_back(Platform::bytes_of(*stream));
            Assets::cooked().keep(*m_mesh.to_keep, parts);
            for (xr_vector<u32>* stream : m_mesh.streams())
                xr_release(*stream);
        }

    private:
        StMeasures m_measures;
        Hull m_hull;
        Packed m_mesh;
    };
    static void keep(const StModel& model, Packed& mesh)
    {
        if (!mesh.to_keep)
            return;
        Assets::lane().add(std::make_unique<Keeping>(model, mesh), {Assets::Priority::Derived});
        mesh.to_keep.reset();
    }
    // Leaves a mesh the first `held` of its leaves, which by their rank are the ones a tree wears at a smaller share:
    // their vertices, records and indices. The rest is never given to the card.
    static void keep_leaves(Packed& p, u32 held)
    {
        if (held >= p.leaf_n)
            return;
        // The file's leaves' vertices of the first ones, then three a leaf of the triangles'.
        const u32 quads = u32(p.lverts.size() / kLeafVertexWords) - p.leaf_n * 3;
        u32 kept = 0;
        for (u32 past = quads; kept < past;)
        {
            const u32 at = kept + (past - kept) / 2;
            if (p.lverts[size_t(at) * kLeafVertexWords + kLeafRecordWord] < held)
                kept = at + 1;
            else
                past = at;
        }
        const auto word = [](u32 vertex) { return ptrdiff_t(vertex) * kLeafVertexWords; };
        p.lverts.erase(p.lverts.begin() + word(quads + held * 3), p.lverts.end());
        p.lverts.erase(p.lverts.begin() + word(kept), p.lverts.begin() + word(quads));
        p.leaves.resize(size_t(held) * 8);
        p.leaf_idx.resize(size_t(held) + 1);
        const auto triangles = p.indices.begin() + p.tri_first;
        p.indices.erase(triangles + ptrdiff_t(held) * 3, p.indices.end());
        p.indices.erase(p.indices.begin() + p.quad_first + p.leaf_idx[held], p.indices.begin() + p.tri_first);
        p.tri_first = p.quad_first + p.leaf_idx[held];
        for (size_t i = p.tri_first; i < p.indices.size(); ++i)
            p.indices[i] -= quads - kept;
        p.max_v = kept + held * 3;
        for (u32 l = 0; l < p.levels; ++l)
        {
            p.lv[l].vcount[1] = kept + held * 3;
            p.max_v = std::max(p.max_v, p.lv[l].vcount[0]);
        }
    }
    // Makes a model's mesh for each of the species: out of the store of cooked data, or from the model's file, one look at
    // a time in a thread - a model as the file has it is several times its meshes in memory.
    void read_model(const shared_str& name, std::span<const u32> species, StModel& e)
    {
        string_path file, path;
        xr_sprintf(file, "da" DELIMITER "%s", name.c_str());
        const u64 t_read = CPU::QPC();
        FS.update_path(path, "$game_meshes$", file);
        Assets::Recipe source("plant", kPlantVersion);
        source.add_file(path);
        add_rules(source);
        xr_vector<u32> missing;
        for (const u32 s : species)
            if (!take_cooked(recipe_of(source, s), s, e))
                missing.push_back(s);
        if (missing.empty())
        {
            e.ok = true;
            e.read_ms = float(CPU::QPC() - t_read) * 1000.f / float(CPU::qpc_freq);
            return;
        }
        IReader* r = FS.r_open("$game_meshes$", file);
        if (!r)
        {
            Msg("! [trees] st9 %s refused: %s not found", name.c_str(), file);
            return;
        }
        da_st9::Model M;
        std::string why;
        e.ok = da_st9::read(r->pointer(), size_t(r->length()), M, &why);
        FS.r_close(r);
        e.read_ms = float(CPU::QPC() - t_read) * 1000.f / float(CPU::qpc_freq);
        if (e.ok && M.hi.y <= 0.2f)
        {
            e.ok = false;
            why = "the model is under twenty centimetres tall";
        }
        if (!e.ok)
        {
            Msg("! [trees] st9 %s refused: %s", name.c_str(), why.empty() ? "unreadable" : why.c_str());
            return;
        }
        e.lo = Fvector{M.lo.x, M.lo.y, M.lo.z};
        e.hi = Fvector{M.hi.x, M.hi.y, M.hi.z};
        e.height = M.hi.y;
        e.crown_base = M.crown_base;
        e.crown_r = 0.5f * M.crown_width;
        e.bones = u32(M.bones.size());
        shape(M, e);
        for (const u32 s : missing)
        {
            Packed& p = e.packed.emplace_back();
            pack(M, s, p);
            p.to_keep = recipe_of(source, s);
        }
    }
    // A model's collision (a tree's: a bush keeps the stock one, which is passable), the vertices of its wood's lowest ring
    // and its outline in the eight views.
    static void shape(const da_st9::Model& M, StModel& e)
    {
        make_hull(M, e.hull);
        const da_st9::Lod& L = M.lods[0];
        float base = flt_max;
        for (const da_st9::Vertex& v : L.wood_v)
            base = std::min(base, v.pos.y);
        for (const da_st9::Vertex& v : L.wood_v)
            if (v.pos.y < base + g_tree_wood->foot)
                e.hull.foot.push_back(Fvector{v.pos.x, v.pos.y, v.pos.z});
        for (u32 f = 0; f < 8; ++f)
        {
            const Fvector across = view_right(f);
            Fvector2& w = e.outline[f];
            w.set(flt_max, -flt_max);
            for (const auto* run : {&L.wood_v, &L.leaf_v})
                for (const da_st9::Vertex& v : *run)
                {
                    const float x = v.pos.x * across.x + v.pos.z * across.z;
                    w.set(std::min(w.x, x), std::max(w.y, x));
                }
        }
    }

    // A species' model's height, the height its crown starts at and its crown's radius (model space; false: it cannot
    // be read).
    bool measures(u32 species, const shared_str& name, float& H, float& base, float& radius)
    {
        const StModel* S = st_model(name, species);
        if (!S)
            return false;
        H = S->height;
        base = S->crown_base;
        radius = S->crown_r;
        return true;
    }

    // The SpeedTree model that stands for a kind in a species: of the species' models the one nearest the kind in height (h,
    // model space) and in its crown's form - the share of its height the crown starts at, its span over its height - (of
    // two as near, the tree's own pick by its salt), its height the kind's within `fit` of the model's. A grove's tree
    // (`stand`) takes the species' trees of a closed stand, one in the open the others.
    bool pick_model(const Kind& K, u64 salt, u32 species, float h, bool stand, u32& variant, float& height)
    {
        const TreeModel& law = *g_tree_model;
        float best = 1e9f;
        xr_vector<std::pair<float, u32>> fit;
        const xr_vector<shared_str>& models = g_data.st_models[species];
        for (u32 v = 0; v < models.size(); ++v)
            if (float H, base, radius; measures(species, models[v], H, base, radius))
            {
                float d = std::abs(std::log(h / H));
                if (K.crown_base > 0.f && K.h > 0.5f)
                    d += law.crown_base * std::abs(K.crown_base / K.h - base / H);
                if (K.span > 0.f && K.h > 0.5f && radius > 0.05f)
                    d += law.breadth * std::abs(std::log(0.5f * K.span / K.h / (radius / H)));
                if ((g_data.st_stand[species] >> v & 1u) != u32(stand))
                    d += law.other_growth;
                fit.emplace_back(d, v);
                best = std::min(best, d);
            }
        if (fit.empty())
            return false;
        xr_vector<u32> alike;
        for (const auto& [d, v] : fit)
            if (d <= best + law.alike)
                alike.push_back(v);
        variant = alike[u32(salt ^ (salt >> 29)) * 2654435761u % alike.size()];
        float H, base, radius;
        measures(species, models[variant], H, base, radius);
        height = std::clamp(h, H * g_tree_choice->fit.x, H * g_tree_choice->fit.y);
        return true;
    }

    // The model a bush wears: of its species' models the one nearest the stock bush in height and in its breadth over its
    // height (of two as near, the bush's own pick by its salt), its height within `fit` of the model's.
    bool pick_bush(u32 species, u64 salt, float h, float breadth, u32& variant, float& height)
    {
        const xr_vector<shared_str>& models = g_data.st_models[species];
        const auto away = [&](u32 v) {
            float H, base, radius;
            if (!measures(species, models[v], H, base, radius))
                return flt_max;
            return std::abs(std::log(h / H)) + g_tree_model->breadth * std::abs(std::log(std::max(breadth, 0.05f) / std::max(2.f * radius / H, 0.05f)));
        };
        float best = flt_max;
        for (u32 v = 0; v < models.size(); ++v)
            best = std::min(best, away(v));
        if (best == flt_max)
            return false;
        xr_vector<u32> alike;
        for (u32 v = 0; v < models.size(); ++v)
            if (away(v) <= best + g_tree_model->alike)
                alike.push_back(v);
        variant = alike[u32(salt ^ (salt >> 29)) * 2654435761u % alike.size()];
        float H, base, radius;
        measures(species, models[variant], H, base, radius);
        height = std::clamp(h, H * g_tree_choice->fit.x, H * g_tree_choice->fit.y);
        return true;
    }

    // The level's bushes (da_shrubs.cpp): the census's models they stand for are theirs.
    void collect_bushes()
    {
        xr_vector<BushSite> sites;
        shrubs_sites(sites, bush_pin);
        for (const BushSite& s : sites)
        {
            if (s.species < 0)
                continue;
            census().candidates[s.candidate].taken = true;
            Placement P;
            P.bush = true;
            P.candidate = s.candidate;
            P.parent = s.parent;
            P.flod = s.flod;
            P.xf.identity();
            P.xf.c = s.root;
            P.top = s.height;
            P.width = s.width;
            P.hemi = s.hemi;
            P.sun = s.sun;
            P.species = s.species;
            P.dead = s.dead;
            placements.push_back(P);
        }
    }

    // Every stock tree of the level the bushes did not take: the census's FLODs whose content the data names a TREE or
    // a YOUNG tree; each one placement on its exact transform (rotation, the uneven scale, the tilt, the translation), its
    // wind root (a part with foliage), its baked light.
    void collect_trees()
    {
        Census& C = census();
        const size_t bushes = placements.size();
        u32 known = 0, stock = 0, lying = 0, tiny = 0;
        for (u32 ci = 0; ci < C.candidates.size(); ++ci)
        {
            const Candidate& c = C.candidates[ci];
            if (c.taken)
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
            // A tree lying on the ground stays the stock dead wood: a model would stand on its transform and sway.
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
            const StockLight baked = stock_light(*first);
            P.hemi = baked.hemi;
            P.sun = baked.sun;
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
            u32(C.candidates.size()), known, u32(placements.size() - bushes), stock, lying, tiny);
    }

    // Which trees stand in a grove: the six sides of each looked at for trees of its storey.
    void find_stands()
    {
        const TreeStand& law = *g_tree_stand;
        const float one_root = law.one_root * law.one_root;
        xr_vector<u32> row;
        for (u32 i = 0; i < placements.size(); ++i)
            if (!placements[i].bush)
                row.push_back(i);
        std::sort(row.begin(), row.end(), [this](u32 a, u32 b) { return placements[a].xf.c.x < placements[b].xf.c.x; });
        u32 grown = 0;
        for (size_t at = 0; at < row.size(); ++at)
        {
            Placement& P = placements[row[at]];
            const float reach = std::clamp(law.reach * P.top, law.reach_between.x, law.reach_between.y);
            u32 sides = 0;
            const auto look = [&](const Placement& N) {
                const float x = N.xf.c.x - P.xf.c.x, z = N.xf.c.z - P.xf.c.z, far2 = x * x + z * z;
                // (Two trunks of one root are no neighbours.)
                if (N.top >= law.height * P.top && far2 <= reach * reach && far2 > one_root)
                    sides |= 1u << std::min(u32((std::atan2(x, z) + PI) / (PI / 3.f)), 5u);
            };
            for (size_t i = at; i-- > 0 && P.xf.c.x - placements[row[i]].xf.c.x <= reach;)
                look(placements[row[i]]);
            for (size_t i = at + 1; i < row.size() && placements[row[i]].xf.c.x - P.xf.c.x <= reach; ++i)
                look(placements[row[i]]);
            P.stand = std::popcount(sides) >= law.sides;
            grown += P.stand;
        }
        Msg("* [trees] %u of %u trees stand in groves", grown, u32(row.size()));
    }

    // A species' heights in the world (m): its shortest model's within `fit` to its tallest's and a little more (a box
    // elder or an apple does not grow to thirty metres).
    std::pair<float, float> species_heights(u32 species)
    {
        float lo = 1e9f, hi = 0.f;
        for (const shared_str& name : g_data.st_models[species])
            if (float H, base, radius; measures(species, name, H, base, radius))
            {
                lo = std::min(lo, H * g_tree_choice->fit.x);
                hi = std::max(hi, H * g_tree_choice->tallest);
            }
        return {lo, hi};
    }
    // Whether a species may stand for a stock tree of a height (m): one its models reach, a little under allowed, or up to
    // twice its own - an apple stands where the orchard's stock trees are fifteen metres tall, and stays an apple's height.
    bool reaches(u32 species, float h)
    {
        const auto [lo, hi] = species_heights(species);
        return hi > 0.f && h >= lo * g_tree_choice->reach.x && h <= hi * g_tree_choice->reach.y;
    }
    // The community the level's habitat trees take ([tree_levels]; -1 none).
    s32 level_community()
    {
        const shared_str level = g_pGamePersistent->Level_Name();
        for (const auto& [name, comm] : g_data.level_comm)
            if (!xr_stricmp(name.c_str(), level.c_str()))
                return comm;
        return -1;
    }
    // The species every tree grows (QA), -1 none.
    s32 pinned_species() const { return species_pin[0] ? species_by_name(species_pin) : -1; }

    // The placements' species. A habitat's tree takes one of the level's own community by share, whatever its stock look
    // (the stock model gives it its place and its size); a tree whose stock look is plainly a species keeps it two times
    // out of three where the level grows that species, else it too is the level's; a dead one wears the species' dead look.
    // Without a community of the level a tree is its kind's species or community (the Red Forest's for the red stock).
    // Of a community's species count those whose models reach the stock tree's height (any where none does): a conifer's
    // stock tree draws conifers four times as often, a tree on wet ground the species that seek it. Trees stand in groups
    // of their kind: near two in five take the draw of their spot, some thirty metres across.
    void pick_species()
    {
        const TreeChoice& law = *g_tree_choice;
        const s32 pinned = pinned_species();
        if (species_pin[0] && pinned < 0)
            Msg("! [trees] species pin: no species '%s'", species_pin);
        const s32 level = level_community();
        for (Placement& P : placements)
        {
            if (P.bush)
                continue;
            const Kind& k = *P.k;
            if (pinned >= 0)
            {
                P.species = P.dead && g_data.dead_of[pinned] >= 0 ? g_data.dead_of[pinned] : pinned;
                continue;
            }
            const u32 h = pos_hash(P.xf.c);
            const Community* grown = level >= 0 ? &g_data.communities[level] : nullptr;
            const bool own = grown && k.species >= 0 && !k.dead && !k.red &&
                (hash01(h ^ 0x2545f491u) > law.keeps_species || std::find(grown->species, grown->species + grown->count, u8(k.species)) == grown->species + grown->count);
            P.species = -1;
            if (k.species >= 0 && !(k.habitat && grown) && !own)
                P.species = k.species;
            else
            {
                const s32 comm = grown && (k.habitat || own) ? level : k.community >= 0 ? k.community : k.red ? g_data.red_comm : -1;
                if (comm < 0 || !g_data.communities[comm].used)
                    continue;
                const Community& C = g_data.communities[comm];
                const s32 ground = da_grass_community_at(P.xf.c.x, P.xf.c.z);
                const bool wet = ground >= 0 && ground < 32 && (g_data.wet_ground >> ground & 1u);
                const u32 spot = hash32(u32(iFloor(P.xf.c.x / law.group)) * 73856093u ^ u32(iFloor(P.xf.c.z / law.group)) * 19349663u);
                float x = hash01(hash01(h ^ 0x6c078965u) < law.grouped ? spot : h);
                for (u32 pass = 0; pass < 2 && P.species < 0; ++pass)
                {
                    float w[16]{}, total = 0.f;
                    for (u32 i = 0; i < C.count; ++i)
                        if (const u32 sp = C.species[i]; pass || reaches(sp, P.top))
                            total += w[i] = C.share[i] * (k.conifer && !conifer_species(g_data.species[sp]) ? law.conifer_other : 1.f) *
                                (wet && g_data.wet_species[sp] ? g_data.wet_pull : 1.f);
                    float at = x * total;
                    for (u32 i = 0; i < C.count; ++i)
                        if (w[i] > 0.f && (at -= w[i]) <= 0.f)
                        {
                            P.species = s32(C.species[i]);
                            break;
                        }
                }
                if (P.species >= 0 && k.dead && g_data.dead_of[P.species] >= 0)
                    P.species = g_data.dead_of[P.species];
            }
        }
    }

    // The templates the placements need (a species and one of its SpeedTree models, the nearest the stock tree), their
    // measures and collision made on the task pool, one GPU mesh a model and species; the instances on the stock trees'
    // roots, each its own heading, mirror and size. A tree whose species has no model that reads stays stock.
    void grow() override
    {
        if (!growing)
            return;
        meshes.clear();
        const TreeChoice& law = *g_tree_choice;
        const auto between = [](const Fvector2& pair, float at) { return pair.x + (pair.y - pair.x) * at; };
        std::map<std::pair<u32, u32>, u32> tmpl_of;
        struct Job
        {
            u32 species, variant;
            const StModel* st;
        };
        xr_vector<Job> jobs;
        for (Placement& P : placements)
        {
            if (P.species < 0)
                continue;
            const u32 species = u32(P.species), h = pos_hash(P.xf.c) ^ u32(P.kind ^ (P.kind >> 32));
            u32 variant;
            float height;
            if (P.bush)
            {
                const float* range = g_data.species[species].height;
                if (!pick_bush(species, h, std::clamp(P.top, range[0] * g_bushes->grows.x, range[1] * g_bushes->grows.y), P.width / std::max(P.top, 0.1f), variant, height))
                    continue;
            }
            else
            {
                // The tree's height: the stock tree's, its own share over and under it, within its species'.
                const float tall = std::min(P.top * between(law.own_height, hash01(h ^ 0x3c6ef372u)), species_heights(species).second);
                if (!pick_model(*P.k, h, species, tall, P.stand, variant, height))
                    continue;
            }
            const StModel* st = st_model(g_data.st_models[species][variant], species);
            const auto [it, made] = tmpl_of.emplace(std::pair{species, variant}, u32(jobs.size()));
            if (made)
                jobs.push_back({species, variant, st});
            P.tmpl = it->second;
            // Its place: on the stock tree's root and along its trunk, turned about it any way, one in two mirrored, its
            // crown a little wider or narrower than its height asks: no two trees of a model look alike.
            const float turn = 2.f * PI * hash01(h ^ 0x1f83d9abu), up = height / st->height;
            const float across = up * (P.bush ? std::clamp(P.width * height / (std::max(P.top, 0.1f) * std::max(2.f * st->crown_r * up, 0.1f)), g_bushes->width.x, g_bushes->width.y)
                                              : between(law.own_width, hash01(h ^ 0x5be0cd19u)));
            Fvector j = P.xf.j, i, k;
            j.normalize_safe();
            i.crossproduct(j, Fvector{std::sin(turn), 0.f, std::cos(turn)});
            i.normalize();
            k.crossproduct(i, j);
            P.xf.i.mul(i, hash32(h ^ 0x9b05688cu) & 1u ? across : -across);
            P.xf.j.mul(j, up);
            P.xf.k.mul(k, across);
            P.top = height;
        }
        if (jobs.empty())
            return;
        templates.assign(jobs.size(), Template{});
        hulls.resize(jobs.size());
        tmpl_mesh.assign(jobs.size(), 0u);
        outlines.resize(jobs.size());
        for (u32 i = 0; i < jobs.size(); ++i)
        {
            // A template's box, measures and collision and its billboard's outline.
            const Job& j = jobs[i];
            hulls[i] = j.species < kShrubSpecies ? bush_rim(j.st->hull.foot) : j.st->hull;
            std::copy(std::begin(j.st->outline), std::end(j.st->outline), outlines[i].begin());
            Template& T = templates[i];
            T.height = j.st->height;
            T.width = 2.f * j.st->crown_r;
            T.lo = j.st->lo;
            T.hi = j.st->hi;
            T.centre.add(T.lo, T.hi).mul(0.5f);
            T.radius = T.lo.distance_to(T.hi) * 0.5f;
            // (The trunk's radius at its root and the top of the wood on the collision: the hull's.)
            for (const Fvector4& r : hulls[i].rings)
                T.climb_top = std::max(T.climb_top, r.y);
            T.trunk_r = hulls[i].rings.empty() ? 0.f : hulls[i].rings[0].w;
            T.species = j.species;
            const shared_str& name = g_data.st_models[j.species][j.variant];
            u32 m = 0;
            while (m < meshes.size() && !(meshes[m].name == name && same_look(meshes[m].species, j.species)))
                ++m;
            if (m == meshes.size())
            {
                meshes.emplace_back();
                meshes.back().name = name;
                meshes.back().species = T.species;
                meshes.back().bush = T.species < kShrubSpecies;
            }
            tmpl_mesh[i] = m;
        }
        tables_dirty();
        // (Meshes that cannot be made leave their trees stock.)
        if (!build_meshes())
        {
            for (Placement& P : placements)
                P.tmpl = ~0u;
            meshes.clear();
        }
        // (The templates' axes: their meshes'.)
        for (u32 i = 0; i < templates.size() && !meshes.empty(); ++i)
        {
            const Mesh& M = meshes[tmpl_mesh[i]];
            templates[i].axis_first = M.axis_first;
            std::copy(std::begin(M.axes), std::end(M.axes), templates[i].axes);
        }
        // The instances: the stock placement's transform, lowered where the ground falls away under the plant's base (a
        // bush's root stands on the ground already).
        const TreeGround& land = *g_tree_ground;
        instances.clear();
        max_height[0] = max_height[1] = 0.f;
        for (u32 pi = 0; pi < placements.size(); ++pi)
        {
            Placement& P = placements[pi];
            if (P.tmpl == ~0u)
                continue;
            const Template& T = templates[P.tmpl];
            const u32 hp = pos_hash(P.xf.c);
            const float above = land.search[P.bush ? 1 : 0], under = land.under[P.bush ? 1 : 0];
            P.sunk = 0.f;
            for (const Fvector& f : hulls[P.tmpl].foot)
            {
                Fvector w;
                P.xf.transform_tiny(w, f);
                if (const float y = ground_at(w.x, w.z, P.xf.c.y + above, 2.f * above, flt_max, true); y < flt_max)
                    P.sunk = std::max(P.sunk, w.y - y + under);
            }
            P.sunk = std::min(P.sunk, P.bush ? P.top / land.bush_deepest : land.deepest);
            P.xf.c.y -= P.sunk;
            Instance I;
            I.tmpl = P.tmpl;
            I.species = u32(P.species);
            I.bush = P.bush;
            I.placement = pi;
            const Fmatrix& m = P.xf;
            const float rows[3][4] = {{m.i.x, m.j.x, m.k.x, m.c.x}, {m.i.y, m.j.y, m.k.y, m.c.y}, {m.i.z, m.j.z, m.k.z, m.c.z}};
            memcpy(I.row, rows, sizeof(rows));
            const float sc = std::cbrt(std::abs(det3(m)));
            I.scale = sc;
            I.hemi = P.hemi;
            I.sun = P.sun;
            I.seed = u16(hp >> 16);
            I.pheno = s8(std::lround((hash01(hp ^ 0x9e3779b9u) * 2.f - 1.f) * 127.f));
            I.dead = P.dead;
            I.red = P.red;
            // A young tree's spring lead: its youth's share of the policy's days, each tree its own share of it.
            I.youth = P.youth;
            I.lead = u8(std::lround(255.f * P.youth * (law.young_spring.x + law.young_spring.y * hash01(hp ^ 0x68e31da4u))));
            I.wind = P.wind;
            I.tree_h = P.top;
            I.climb_top = T.climb_top > 0.f ? T.climb_top * m.j.y : 0.f;
            // The ground round the trunk: the median of the level's static ground at four points past its widest
            // ring, not far over or under its root, past the trees' own collision (a low limb's over the ground).
            if (!I.bush)
            {
                const float rr = T.trunk_r * sc + land.around;
                float hit[4];
                u32 hits = 0;
                for (u32 k = 0; k < 4; ++k)
                {
                    const float a = 1.5707963f * float(k) + 0.785398f;
                    if (const float y = ground_at(m.c.x + rr * std::cos(a), m.c.z + rr * std::sin(a), m.c.y + land.around_search, 2.f * land.around_search, flt_max, true); y < flt_max)
                        hit[hits++] = y;
                }
                std::sort(hit, hit + hits);
                const float mid = hits ? 0.5f * (hit[(hits - 1) / 2] + hit[hits / 2]) : m.c.y;
                I.ground = std::clamp(mid - m.c.y, land.around_between.x, land.around_between.y);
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
            max_height[I.bush] = std::max(max_height[I.bush], I.box.vMax.y - m.c.y);
            instances.push_back(I);
        }
    }

    // A wood vertex (36 bytes, r3\da_tree_mesh_vs.h tree_mesh_load): the position (model space), the offset to the next
    // level's place (half floats, x y then z), the occlusion and the flags (1 the file's binormal mirrored, 2 bits the
    // bone's order off the trunk, 5 bits its radius, 0.5 cm x 2^(k/3)), the normal, the texture's side (octahedral,
    // along its v), the bark's word and the motion word (a tree's limb: limb_word, a bush's axis: Axes::word).
    static void pack_vertex(xr_vector<u32>& out, const da_st9::Vertex& v, u32 bark, u32 w8)
    {
        const vec::V3 n = vec3(v.normal), t = vec3(v.tangent);
        // (The texture side is the binormal: cross(tangent, normal), the file's other way where mirrored.)
        const vec::V3 b = v.mirrored ? vec::cross(n, t) : vec::cross(t, n);
        const float r_cm = std::max(v.radius * 100.f, 0.5f);
        const u32 r_code = std::min(u32(std::lround(3.f * std::log2(r_cm / 0.5f))), 31u);
        const u32 flags = (v.mirrored ? 1u : 0u) | (std::min(v.level, 3u) << 1) | (r_code << 3);
        out.insert(out.end(), {std::bit_cast<u32>(v.pos.x), std::bit_cast<u32>(v.pos.y), std::bit_cast<u32>(v.pos.z),
                                  h2(v.next.x - v.pos.x, v.next.y - v.pos.y), f16(v.next.z - v.pos.z) | (u8f(v.ao) << 16) | (flags << 24),
                                  oct(n), oct(vec::normalize(b)), bark, w8});
    }
    // A foliage vertex (32 bytes, r3\da_tree_mesh_vs.h tree_mesh_leaf_load): the position, the occlusion and the flags (1
    // the file's binormal mirrored, 2 a triangle's first vertex, 4 of a flat leaf on the whole square of its texture, whose
    // corners its layer's card moves: build_meshes), the normal, the texture's +u (octahedral), the texture's coordinates and
    // the leaf (its record).
    static constexpr u32 kLeafVertexWords = 8, kLeafFlagsWord = 3, kLeafRecordWord = 7;
    static constexpr u32 kLeafLead = 2u << 24, kLeafCard = 4u << 24;
    // The corner of the texture's square a vertex stands on, round it from the first; 4 none.
    static u32 square_corner(const da_st9::Vertex& v)
    {
        const bool right = v.u > 0.5f, up = v.v > 0.5f;
        if (!fsimilar(v.u, right ? 1.f : 0.f, EPS_L) || !fsimilar(v.v, up ? 1.f : 0.f, EPS_L))
            return 4;
        return up ? (right ? 2 : 3) : (right ? 1 : 0);
    }
    static bool card_leaf(const da_st9::Lod& L, const da_st9::Leaf& leaf)
    {
        u32 corners = 0;
        for (u32 k = leaf.first; k < leaf.first + leaf.count; ++k)
            corners |= 1u << square_corner(L.leaf_v[k]);
        return leaf.count == 4 && corners == 15u;
    }
    static void pack_leaf_vertex(xr_vector<u32>& out, const da_st9::Vertex& v, u32 leaf)
    {
        out.insert(out.end(), {std::bit_cast<u32>(v.pos.x), std::bit_cast<u32>(v.pos.y), std::bit_cast<u32>(v.pos.z),
                                  (u8f(v.ao) << 16) | ((v.mirrored ? 1u : 0u) << 24), oct(vec3(v.normal)),
                                  oct(vec::normalize(vec3(v.tangent))), h2(v.u, v.v), leaf});
    }
    static vec::V3 vec3(const da_st9::V3& p) { return vec::v3(p.x, p.y, p.z); }
    // A tree's limb: its weight, its phase, its sway axis's heading and its length in decimetres, a byte each.
    static u32 limb_word(const da_st9::Vertex& v)
    {
        const float heading = std::atan2(v.limb_axis.z, v.limb_axis.x);
        const u32 a = u32(std::lround((heading / (2.f * PI) + 1.f) * 256.f)) & 255u;
        return u8f(v.limb_w) | ((v.limb_phase & 255u) << 8) | (a << 16) | (std::min(u32(std::lround(v.limb_len * 10.f)), 255u) << 24);
    }
    // A bush's axes: its model's bones - a stem, a limb on it, a twig: each a spine of the model, straight -, by their
    // level, with what the wind makes of each (r3\da_tree_mesh_bend.h): its flex, a longer and a thinner axis bending
    // further, and its own frequency.
    struct Axes
    {
        struct Axis
        {
            vec::V3 base, dir;
            float len;
        };
        xr_vector<Axis> axis;
        xr_map<u32, u32> of; // a bone's id -> its axis
        xr_vector<u32> rec;
        u32 upto[Template::kAxisLevels]{};

        void build(const da_st9::Model& M)
        {
            const u32 n = std::min(u32(M.bones.size()), 0xFFFEu);
            xr_map<u32, u32> bone_of;
            for (u32 k = 0; k < n; ++k)
                bone_of.emplace(M.bones[k].id, k);
            const auto parent = [&](u32 k) {
                const auto it = M.bones[k].parent ? bone_of.find(M.bones[k].parent) : bone_of.end();
                return it != bone_of.end() && it->second != k ? it->second : ~0u;
            };
            xr_vector<u32> level(n, 0), order(n);
            for (u32 k = 0; k < n; ++k)
                for (u32 p = parent(k); p != ~0u && level[k] < 5; p = parent(p))
                    ++level[k];
            std::iota(order.begin(), order.end(), 0u);
            std::stable_sort(order.begin(), order.end(), [&level](u32 a, u32 b) { return level[a] < level[b]; });
            for (u32 a = 0; a < n; ++a)
            {
                const da_st9::Bone& B = M.bones[order[a]];
                const vec::V3 d = vec3(B.end) - vec3(B.start);
                of.emplace(B.id, a);
                axis.push_back({vec3(B.start), vec::normalize(d), std::max(vec::length(d), 1e-3f)});
                for (u32 l = level[order[a]]; l < Template::kAxisLevels; ++l)
                    ++upto[l];
            }
            const BushBend& law = *g_bush_bend;
            for (u32 a = 0; a < n; ++a)
            {
                const u32 k = order[a], up = parent(k), l = level[k];
                const u32 p = up != ~0u ? of.find(M.bones[up].id)->second : 0xFFFFu;
                const Axis& A = axis[a];
                const float r = std::max(M.bones[k].radius, law.thinnest);
                const float flex = std::clamp(law.flex * A.len / (A.len + law.flex_length) * std::pow(law.flex_radius / r, law.flex_power),
                    law.flex_between.x, law.flex_between.y);
                const float freq = law.pace[std::min(l, 3u)] *
                    std::clamp(1.f / std::sqrt(std::max(A.len, 0.05f) / law.pace_length), law.pace_between.x, law.pace_between.y);
                rec.insert(rec.end(), {std::bit_cast<u32>(A.base.x), std::bit_cast<u32>(A.base.y), std::bit_cast<u32>(A.base.z),
                                          p | (p != 0xFFFFu ? share(p, A.base) << 16 : 0u), oct(A.dir), h2(A.len, flex),
                                          f16(freq) | (hash32(a * 2654435761u) & 0xFFFF0000u), l});
            }
        }
        // Where along axis a (16 bits of its length) a point sits.
        u32 share(u32 a, const vec::V3& p) const
        {
            return u32(std::lround(std::clamp(vec::dot(p - axis[a].base, axis[a].dir) / axis[a].len, 0.f, 1.f) * 65535.f));
        }
        // The motion word of what follows a bone at a point: its axis and its place along it (without a bone, the axis
        // that passes nearest).
        u32 word(u32 bone, const vec::V3& p) const
        {
            if (axis.empty())
                return 0u;
            u32 a = 0;
            if (const auto it = of.find(bone); it != of.end())
                a = it->second;
            else
            {
                float best = flt_max;
                for (u32 k = 0; k < axis.size(); ++k)
                {
                    const vec::V3 d = p - axis[k].base;
                    if (const float apart = vec::length(d - axis[k].dir * std::clamp(vec::dot(d, axis[k].dir), 0.f, axis[k].len)); apart < best)
                    {
                        best = apart;
                        a = k;
                    }
                }
            }
            return a | (share(a, p) << 16);
        }
    };
    // The bark round the wood's parts. A part - the trunk, a limb, a twig: a tube of its own in the file - wears its texture
    // in whole turns round it and as long as it is wide, at a scale of its own: one scale for the whole model is its
    // twigs' (most of the wood's skin), and it drew the bark four times its size on a trunk.
    struct BarkPart
    {
        float u0{}, turns{1.f}, girth{}; // its first u, the units of u in a turn, the way round it (model metres)
    };
    // Each wood vertex's part. A coarser level's takes its girth from the finest level's part of the same bone (`girths`),
    // so the count of tiles round it is the same at every level.
    static void bark_parts(const da_st9::Lod& L, bool finest, xr_map<u32, float>& girths, xr_vector<BarkPart>& parts, xr_vector<u32>& part_of)
    {
        const u32 n = u32(L.wood_v.size());
        part_of.resize(n);
        std::iota(part_of.begin(), part_of.end(), 0u);
        const auto root = [&part_of](u32 v) {
            while (part_of[v] != v)
                v = part_of[v] = part_of[part_of[v]];
            return v;
        };
        for (size_t t = 0; t + 2 < L.wood_i.size(); t += 3)
            for (const u32 k : {1u, 2u})
            {
                const u32 a = root(L.wood_i[t]), b = root(L.wood_i[t + k]);
                part_of[std::max(a, b)] = std::min(a, b);
            }
        // (A root is the least of its part's vertices: its number stands before it is asked for.)
        parts.clear();
        xr_vector<u32> bone;
        xr_vector<float> u1;
        for (u32 v = 0; v < n; ++v)
        {
            const da_st9::Vertex& V = L.wood_v[v];
            if (part_of[v] == v)
            {
                part_of[v] = u32(parts.size()) | 0x80000000u;
                parts.push_back({V.u, 1.f, 0.f});
                u1.push_back(V.u);
                bone.push_back(V.bone);
                continue;
            }
            u32 r = part_of[v];
            while (!(r & 0x80000000u))
                r = part_of[r];
            part_of[v] = r;
            const u32 k = r & 0x7fffffffu;
            parts[k].u0 = std::min(parts[k].u0, V.u);
            u1[k] = std::max(u1[k], V.u);
            bone[k] = std::min(bone[k], V.bone);
        }
        for (u32& k : part_of)
            k &= 0x7fffffffu;
        for (size_t k = 0; k < parts.size(); ++k)
            parts[k].turns = std::max(std::round(u1[k] - parts[k].u0), 1.f);
        // Each part's girth: the model's metres a unit of its texture, by its triangles' areas, times its turn.
        struct Skin
        {
            u32 part;
            float unit, area;
        };
        xr_vector<Skin> skin;
        skin.reserve(L.wood_i.size() / 3);
        for (size_t t = 0; t + 2 < L.wood_i.size(); t += 3)
        {
            const da_st9::Vertex &a = L.wood_v[L.wood_i[t]], &b = L.wood_v[L.wood_i[t + 1]], &c = L.wood_v[L.wood_i[t + 2]];
            const vec::V3 e1 = vec::v3(b.pos.x - a.pos.x, b.pos.y - a.pos.y, b.pos.z - a.pos.z);
            const vec::V3 e2 = vec::v3(c.pos.x - a.pos.x, c.pos.y - a.pos.y, c.pos.z - a.pos.z);
            const float area = vec::length(vec::cross(e1, e2));
            const float uv = std::abs((b.u - a.u) * (c.v - a.v) - (c.u - a.u) * (b.v - a.v));
            if (area > 1e-8f && uv > 1e-10f)
                skin.push_back({part_of[L.wood_i[t]], std::sqrt(area / uv), area});
        }
        std::sort(skin.begin(), skin.end(), [](const Skin& a, const Skin& b) { return a.part != b.part ? a.part < b.part : a.unit < b.unit; });
        for (size_t i = 0; i < skin.size();)
        {
            size_t e = i;
            double total = 0.0, run = 0.0;
            for (; e < skin.size() && skin[e].part == skin[i].part; ++e)
                total += skin[e].area;
            size_t at = i;
            while (at + 1 < e && (run += skin[at].area) < double(g_tree_wood->bark_girth) * total)
                ++at;
            parts[skin[i].part].girth = skin[at].unit * parts[skin[i].part].turns;
            i = e;
        }
        for (size_t k = 0; k < parts.size(); ++k)
            if (finest)
                girths.emplace(bone[k], parts[k].girth).first->second = std::max(girths[bone[k]], parts[k].girth);
            else if (const auto it = girths.find(bone[k]); it != girths.end() && it->second > 0.f)
                parts[k].girth = it->second;
    }
    // A wood vertex's place on its part's bark: the turn round it (10 bits, 0 and 1 the seam's two sides) and the girth's
    // code (6 bits: 1 cm x 2^(k/6)), then the turns along it (half float).
    static u32 bark_word(const da_st9::Vertex& v, const BarkPart& P)
    {
        const float a = std::clamp((v.u - P.u0) / P.turns, 0.f, 1.f);
        const float g = std::clamp(6.f * std::log2(std::max(P.girth, 0.01f) / 0.01f), 0.f, 63.f);
        return u32(std::lround(a * 1023.f)) | (u32(std::lround(g)) << 10) | (u32(f16(v.v / P.turns)) << 16);
    }

    // A flower's or a catkin's site: its rank and its record (32 bytes, r3\da_tree_mesh_bloom.vs).
    struct Site
    {
        float rank;
        u32 rec[8];
    };
    // A model's mesh for a species.
    static void pack(const da_st9::Model& M, u32 species, Packed& out)
    {
        const u64 t_build = CPU::QPC();
        out.species = species;
        const Species& A = g_data.species[species];
        const TreeFoliage& law = *g_tree_foliage;
        const float hw = std::clamp(A.autumn_order[0], 0.f, 0.9f), sw = std::clamp(A.autumn_order[1], -0.9f, 0.9f);
        const float own = std::max(1.f - hw - std::abs(sw), 0.1f);
        const float crown_h = std::max(M.hi.y - M.crown_base, 0.5f);
        // The species' flowers and fruits, and its catkins: the share of the leaves' anchors that bear one.
        const float crown_m2 = PI * M.crown_width * crown_h;
        xr_vector<Site> sites[2];
        out.levels = u32(M.lods.size());
        // What moves a vertex and a leaf: a bush's axis, a tree's limb.
        const bool bush = species < kShrubSpecies;
        Axes axes;
        if (bush)
        {
            axes.build(M);
            out.axes = axes.rec;
            std::copy(std::begin(axes.upto), std::end(axes.upto), out.axes_upto);
        }
        const auto motion = [&](const da_st9::Vertex& v, const da_st9::V3& at) { return bush ? axes.word(v.bone, vec3(at)) : limb_word(v); };
        // (Every stream at its size at once: they are the bulk of a level's loading in memory.)
        const da_st9::Lod& F = M.lods[0];
        const u32 n = u32(F.leaves.size());
        size_t wood_v = 0, wood_i = 0;
        for (const da_st9::Lod& L : M.lods)
        {
            wood_v += L.wood_v.size();
            wood_i += L.wood_i.size();
        }
        out.verts.reserve(wood_v * 9);
        out.lverts.reserve((F.leaf_v.size() + size_t(n) * 3) * kLeafVertexWords);
        out.leaves.reserve(size_t(n) * 8);
        out.leaf_idx.reserve(size_t(n) + 1);
        out.indices.reserve(wood_i + F.leaf_i.size() + size_t(n) * 3);
        // The wood: the file's levels, each running to the next one's places.
        xr_map<u32, float> girths;
        xr_vector<BarkPart> parts;
        xr_vector<u32> part_of;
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
            bark_parts(L, l == 0, girths, parts, part_of);
            for (size_t v = 0; v < L.wood_v.size(); ++v)
                pack_vertex(out.verts, L.wood_v[v], bark_word(L.wood_v[v], parts[part_of[v]]), motion(L.wood_v[v], L.wood_v[v].pos));
        }
        // The foliage: the finest level's leaves, one run for every level, ordered by their rank - FNV-1a of
        // the anchor's bytes as a share of 2^32 times `open_last` less the leaf's exposure (its occlusion's mean), the
        // hash breaking ties - so a level's leaves are a prefix of it (leaf_idx: the indices of the first k).
        struct Rank
        {
            double rank;
            u32 h, leaf;
        };
        xr_vector<Rank> order(n);
        for (u32 f = 0; f < n; ++f)
        {
            const da_st9::Leaf& lf = F.leaves[f];
            order[f] = {double(lf.fnv) / 4294967296.0 * (double(law.open_last) - double(lf.ao)), lf.fnv, f};
        }
        std::sort(order.begin(), order.end(), [](const Rank& a, const Rank& b) { return a.rank != b.rank ? a.rank < b.rank : a.h < b.h; });
        // Each leaf's triangles (a triangle is its first vertex's leaf's).
        xr_vector<u32> owner(F.leaf_v.size(), 0), tri_at(n + 1, 0), tris, uses;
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
        foliage.vbase[1] = u32(out.lverts.size() / kLeafVertexWords);
        foliage.vcount[1] = u32(F.leaf_v.size()) + n * 3;
        out.quad_first = u32(out.indices.size());
        out.max_v = std::max(out.max_v, foliage.vcount[1]);
        xr_vector<u32> remap(F.leaf_v.size(), 0);
        out.leaf_idx.assign(1, 0u);
        // (Flowers at the shoots' tips - and the fruits they set - stand on the crown's outside: a leaf's share of
        // them goes by the cube of its light.)
        double tips = 0.;
        for (const da_st9::Leaf& lf : F.leaves)
            tips += std::pow(std::clamp(lf.ao, 0.f, 1.f), 3.f);
        u32 written = 0;
        double leaf_len = 0., card_quad = 0., card_tri = 0.;
        bool whole_cards = n != 0;
        xr_vector<da_st9::Vertex> tri_v;
        tri_v.reserve(size_t(n) * 3);
        xr_vector<u32> tri_card;
        tri_card.reserve(size_t(n) * 3);
        const auto sub = [](const da_st9::V3& a, const da_st9::V3& b) { return vec::v3(a.x - b.x, a.y - b.y, a.z - b.z); };
        for (u32 j = 0; j < n; ++j)
        {
            const u32 f = order[j].leaf;
            const da_st9::Leaf& lf = F.leaves[f];
            float len = 0.f, v_lo = 1e9f, v_hi = -1e9f;
            const u32 card = card_leaf(F, lf) ? kLeafCard : 0u;
            whole_cards &= card != 0;
            for (u32 k = lf.first; k < lf.first + lf.count; ++k)
            {
                len = std::max(len, vec::length(sub(F.leaf_v[k].pos, lf.anchor)));
                v_lo = std::min(v_lo, F.leaf_v[k].v);
                v_hi = std::max(v_hi, F.leaf_v[k].v);
            }
            leaf_len += len;
            for (u32 t = tri_at[f]; t < tri_at[f + 1]; ++t)
            {
                float uv[3][2];
                for (u32 c = 0; c < 3; ++c)
                {
                    const da_st9::Vertex& lv = F.leaf_v[F.leaf_i[tris[t] + c]];
                    uv[c][0] = lv.u;
                    uv[c][1] = lv.v;
                }
                card_quad += square_area(uv);
            }
            // The leaf's triangles each from one vertex of it where they share one: a triangle's look is
            // its first vertex's (the pixel shader's flat inputs), so the vertex shader makes the look for
            // that vertex alone (the vertex's flag 2).
            uses.assign(lf.count, 0);
            for (u32 t = tri_at[f]; t < tri_at[f + 1]; ++t)
                for (u32 c = 0; c < 3; ++c)
                    if (const u32 k = F.leaf_i[tris[t] + c] - lf.first; k < lf.count)
                        ++uses[k];
            u32 lead = ~0u, lead_n = 0;
            for (u32 k = 0; k < lf.count; ++k)
                if (uses[k] > lead_n)
                {
                    lead = lf.first + k;
                    lead_n = uses[k];
                }
            // (A card's round its square from the lead: its triangles are the corners 0 1 2 and 0 2 3, leaf_squares.)
            xr_vector<u32>& ring = uses;
            ring.resize(lf.count);
            for (u32 k = 0; k < lf.count; ++k)
                ring[card ? (square_corner(F.leaf_v[lf.first + k]) + 4 - square_corner(F.leaf_v[lead])) % 4 : k] = lf.first + k;
            for (const u32 k : ring)
            {
                remap[k] = written++;
                pack_leaf_vertex(out.lverts, F.leaf_v[k], j);
                out.lverts[out.lverts.size() - kLeafVertexWords + kLeafFlagsWord] |= card;
            }
            for (u32 t = tri_at[f]; t < tri_at[f + 1]; ++t)
            {
                u32 c0 = 0;
                for (u32 c = 0; c < 3; ++c)
                    if (F.leaf_i[tris[t] + c] == lead)
                        c0 = c;
                const u32 first = remap[F.leaf_i[tris[t] + c0]];
                out.lverts[(size_t(foliage.vbase[1]) + first) * kLeafVertexWords + kLeafFlagsWord] |= kLeafLead;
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
                    tri_card.push_back(flat ? card : 0u);
                }
            }
            // Its middle: halfway from its base (the texture's v = 1 side) to its tip (v = 0); its length
            // and its width across the texture's +u.
            const float v_tol = 0.01f * std::max(v_hi - v_lo, 1e-6f);
            vec::V3 base = vec::v3(0.f, 0.f, 0.f), tip = base;
            u32 nb = 0, nt = 0;
            const da_st9::V3& t0 = F.leaf_v[lf.first].tangent;
            const vec::V3 side = vec::normalize(vec::v3(t0.x, t0.y, t0.z));
            float w_lo = 1e9f, w_hi = -1e9f;
            for (u32 k = lf.first; k < lf.first + lf.count; ++k)
            {
                const da_st9::Vertex& v = F.leaf_v[k];
                const vec::V3 q = sub(v.pos, lf.anchor);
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
                w_lo = std::min(w_lo, vec::dot(q, side));
                w_hi = std::max(w_hi, vec::dot(q, side));
            }
            base = base * (1.f / float(std::max(nb, 1u)));
            tip = tip * (1.f / float(std::max(nt, 1u)));
            const vec::V3 mid = (base + tip) * 0.5f;
            const float aspect = std::clamp((w_hi - w_lo) / std::max(vec::length(tip - base), 1e-4f), 0.01f, 100.f);
            // A leaf's record (32 bytes, r3\da_tree_mesh_leaf_vs.h): its anchor, its limb, its season orders (the
            // height's weight, the shade's - its occlusion -, the rest its own), its light, its length - its
            // farthest vertex from the anchor - and its width over its length, its middle off the anchor and its
            // identity: a hash of its anchor apart from its rank, so a leaf's season, layer, mirror and flutter
            // are its own on every level.
            const float upper = std::clamp((lf.anchor.y - M.crown_base) / crown_h, 0.f, 1.f);
            const float lit = std::clamp(lf.ao, 0.f, 1.f);
            const float shade = sw >= 0.f ? sw * lit : -sw * (1.f - lit);
            const u32 id = hash32(lf.fnv ^ 0x9e3779b9u);
            const u32 moves = lf.count ? motion(F.leaf_v[lf.first], lf.anchor) : 0u;
            const float rank = std::clamp(law.spring[0] * hash01(id) + law.spring[1] * upper, 0.f, 1.f);
            const float fall = std::clamp(own * hash01(id ^ 0x68e31da4u) + hw * (1.f - upper) + shade, 0.f, 1.f);
            out.leaves.insert(out.leaves.end(), {std::bit_cast<u32>(lf.anchor.x), std::bit_cast<u32>(lf.anchor.y),
                                                    std::bit_cast<u32>(lf.anchor.z), moves,
                                                    u8f(rank) | (u8f(fall) << 8) | (u8f(lit) << 16), h2(len, aspect),
                                                    h2(mid.x, mid.y), f16(mid.z) | (id & 0xFFFF0000u)});
            // What it bears: a flower's or a catkin's site on its anchor, along the leaf and drawn up or down
            // by the species' droop; those at the shoots' tips more where the crown is lit.
            for (u32 k = 0; k < 2; ++k)
            {
                const float most = n ? float(law.flowers) / float(n) : 0.f;
                const float size = k ? A.catkin_len : std::max(A.bloom_size, A.fruit_size), droop = k ? A.catkin_droop : A.bloom_droop;
                const float m2 = k ? A.catkin_m2 : A.bloom_m2;
                float share = m2 > 0.f ? m2 * crown_m2 / float(std::max(n, 1u)) : k ? A.catkin_share : A.bloom_share;
                if (!k && A.bloom_tip)
                    share *= m2 > 0.f ? lit * lit * lit * float(double(n) / std::max(tips, 1e-3)) : law.flowers_at_tips[0] + law.flowers_at_tips[1] * lit;
                share = std::min(share, m2 > 0.f ? law.flowers_most * most : most);
                if (!k && A.bloom_from > 0.f)
                    share = upper > A.bloom_from ? share : 0.f;
                const u32 hs = hash32(id ^ (k ? 0xb5297a4du : 0x1b56c4e9u));
                if (size <= 0.f || hash01(hs) >= share)
                    continue;
                const vec::V3 up = vec::v3(0.f, 1.f, 0.f);
                vec::V3 d = vec::normalize(tip, up);
                d = vec::normalize(d + ((droop > 0.f ? up * -1.f : up) - d) * std::min(std::abs(droop), 1.f), up);
                const float rank = hash01(hash32(hs ^ 0x68e31da4u));
                sites[k].push_back({rank, {std::bit_cast<u32>(lf.anchor.x), std::bit_cast<u32>(lf.anchor.y), std::bit_cast<u32>(lf.anchor.z),
                                              moves, oct(d),
                                              h2(size * (law.flower_size[0] + law.flower_size[1] * hash01(hash32(hs ^ 0x2c1b3c6du))), 0.f),
                                              u32(rank * 65535.f) | (u8f(lit) << 16) | (k << 24), hash32(hs ^ 0x9e3779b9u)}});
            }
        }
        for (u32 k = 0; k < 2; ++k)
        {
            std::sort(sites[k].begin(), sites[k].end(), [](const Site& a, const Site& b) { return a.rank < b.rank; });
            for (const Site& s : sites[k])
                out.sites[k].insert(out.sites[k].end(), s.rec, s.rec + 8);
        }
        // (The triangles' vertices after the file's, each triangle's look its first vertex's.)
        out.tri_first = u32(out.indices.size());
        for (u32 k = 0; k + 2 < n * 3; k += 3)
        {
            const float uv[3][2] = {{tri_v[k].u, tri_v[k].v}, {tri_v[k + 1].u, tri_v[k + 1].v}, {tri_v[k + 2].u, tri_v[k + 2].v}};
            card_tri += square_area(uv);
        }
        for (u32 k = 0; k < n * 3; ++k)
        {
            pack_leaf_vertex(out.lverts, tri_v[k], k / 3);
            out.lverts[out.lverts.size() - kLeafVertexWords + kLeafFlagsWord] |= tri_card[k] | (k % 3 ? 0u : kLeafLead);
            out.indices.push_back(written + k);
        }
        out.leaf_n = n;
        out.leaf_len = n ? float(leaf_len / double(n)) : 0.f;
        out.cards = whole_cards ? 1 : 0;
        // (Its leaves' cards' mean area in the texture's square, as its inverse: the leaf texture's coverage
        // of the square times it is a card's.)
        out.card_quad = card_quad > 1e-6 ? float(double(n) / card_quad) : 1.f;
        out.card_tri = card_tri > 1e-6 ? float(double(n) / card_tri) : 1.f;
        for (u32 l = 0; l < out.levels; ++l)
        {
            out.lv[l].vbase[1] = foliage.vbase[1];
            out.lv[l].vcount[1] = foliage.vcount[1];
        }
        out.ms = float(CPU::QPC() - t_build) * 1000.f / float(CPU::qpc_freq);
    }

    // The meshes of the level's SpeedTree models (every template's mesh named in meshes) in one vertex, leaf and index
    // buffer for them all, with the preset's share of their leaves; a mesh's memory given back as soon as it is on its
    // way to the GPU.
    bool build_meshes()
    {
        const float share = g_tree_detail->leaves[preset];
        held_leaves = share;
        xr_vector<Packed*> packed(meshes.size());
        xr_vector<u32> blooms, axes;
        size_t verts = 0, lverts = 0, leaves = 0, indices = 0; // words
        u32 max_v = 1, max_sites = 0;
        for (u32 m = 0; m < meshes.size(); ++m)
        {
            Mesh& M = meshes[m];
            StModel& S = st_models.find(M.name)->second;
            packed[m] = S.as(M.species);
            Packed& p = *packed[m];
            keep(S, p);
            keep_leaves(p, u32(std::ceil(share * float(p.leaf_n))));
            const u32 v0 = u32(verts / 9), lv0 = u32(lverts / kLeafVertexWords), l0 = u32(leaves / 8), i0 = u32(indices);
            M.levels = p.levels;
            // (The leaves' records after the meshes before.)
            for (size_t w = kLeafRecordWord; w < p.lverts.size(); w += kLeafVertexWords)
                p.lverts[w] += l0;
            for (u32 l = 0; l < p.levels; ++l)
            {
                M.lv[l] = p.lv[l];
                M.lv[l].vbase[0] = p.lv[l].vbase[0] + v0;
                M.lv[l].vbase[1] = p.lv[l].vbase[1] + lv0;
                M.lv[l].ifirst = p.lv[l].ifirst + i0;
            }
            M.axis_first = u32(axes.size() * 4 / kAxisRec);
            std::copy(std::begin(p.axes_upto), std::end(p.axes_upto), M.axes);
            axes.insert(axes.end(), p.axes.begin(), p.axes.end());
            M.leaf0 = l0;
            M.leaf_n = p.leaf_n;
            M.leaf_held = u32(p.leaves.size() / 8);
            M.leaf_len = p.leaf_len;
            M.card_quad = p.card_quad;
            M.card_tri = p.card_tri;
            M.cards = p.cards != 0;
            M.leaf_idx = std::move(p.leaf_idx);
            M.quad_first = p.quad_first + i0;
            M.tri_first = p.tri_first + i0;
            const Species& A = g_data.species[M.species];
            M.bloom0 = u32(blooms.size() / 8);
            M.bloom_n = u32(p.sites[0].size() / 8);
            M.catkin_n = u32(p.sites[1].size() / 8);
            M.bloom_len = std::max({A.bloom_size, A.fruit_size, A.catkin_len, 0.01f});
            for (const u32 k : {1u, 0u})
                blooms.insert(blooms.end(), p.sites[k].begin(), p.sites[k].end());
            max_sites = std::max(max_sites, M.bloom_n + M.catkin_n);
            const StModel& D = S;
            M.height = D.height;
            M.leaf_levels(share, g_tree_detail->finest_px[preset] / std::max(ps_r__trees_lod_scale, 0.05f));
            M.crown = Fvector{0.5f * (D.lo.x + D.hi.x), D.crown_base + 0.5f * (D.hi.y - D.crown_base), 0.5f * (D.lo.z + D.hi.z)};
            M.bound_c = Fvector{0.5f * (D.lo.x + D.hi.x), 0.5f * (D.lo.y + D.hi.y), 0.5f * (D.lo.z + D.hi.z)};
            M.bound_r = 0.5f * Fvector{D.hi.x - D.lo.x, D.hi.y - D.lo.y, D.hi.z - D.lo.z}.magnitude();
            const u32 bytes = u32((p.verts.size() + p.lverts.size() + p.leaves.size() + p.indices.size()) * 4);
            string512 per;
            per[0] = 0;
            for (u32 l = 0; l < p.levels; ++l)
            {
                string64 one;
                xr_sprintf(one, "%s%u / %u x%.2f", l ? ", " : "", p.tris[l], M.lv[l].leaves, M.lv[l].scale);
                xr_strcat(per, one);
            }
            string64 made;
            if (p.ms > 0.f)
                xr_sprintf(made, "read in %.1f ms, its mesh built in %.1f ms", S.read_ms, p.ms);
            else
                xr_sprintf(made, "its mesh out of the store in %.1f ms", S.read_ms);
            Msg("* [trees] st9 %s: %u levels (wood triangles / the leaves a tree wears where the level begins, their scale: %s), "
                "%u vertices, %u of %u leaves of %.2f m, %u flower and %u catkin sites, %u bones, %u KB; %s",
                M.name.c_str(), p.levels, per, u32(p.verts.size() / 9 + p.lverts.size() / kLeafVertexWords), M.leaf_held,
                p.leaf_n, M.leaf_len, M.bloom_n, M.catkin_n, D.bones, bytes >> 10, made);
            verts += p.verts.size();
            lverts += p.lverts.size();
            leaves += p.leaves.size();
            indices += p.indices.size();
            max_v = std::max(max_v, p.max_v);
        }
        // (A model of the level's species that no plant took.)
        for (auto& [name, S] : st_models)
            for (Packed& p : S.packed)
                if (std::find(packed.begin(), packed.end(), &p) == packed.end())
                {
                    keep(S, p);
                    xr_release(p.verts, p.lverts, p.leaves, p.indices);
                }
        if (!verts || !indices)
            return false;
        const auto stream = [&packed](da_veg::GpuBuffer& b, size_t words, xr_vector<u32> Packed::*part, pcstr name) {
            if (!make_buffer(b, u32(std::max<size_t>(words, 8) * 4), nullptr, false, true, 0, name))
                return false;
            u64 at = 0;
            for (Packed* p : packed)
            {
                xr_vector<u32>& from = p->*part;
                gvk::FillNewBuffer(b.buf, at, from.data(), from.size() * sizeof(u32));
                at += from.size() * sizeof(u32);
                xr_release(from);
            }
            return true;
        };
        if (!stream(mesh_v_b, verts, &Packed::verts, "trees st9 vertices") ||
            !stream(mesh_lv_b, lverts, &Packed::lverts, "trees st9 foliage vertices") ||
            !stream(mesh_leaf_b, leaves, &Packed::leaves, "trees st9 leaves") ||
            !make_buffer(mesh_bloom_b, u32(std::max<size_t>(blooms.size(), 8) * 4), blooms.empty() ? nullptr : blooms.data(), false, true, 0,
                "trees st9 flowers") ||
            !make_buffer(axes_b, u32(std::max<size_t>(axes.size(), 8) * 4), axes.empty() ? nullptr : axes.data(), false, true, 0, "bushes axes"))
            return false;
        max_sites = std::max(max_sites, kPickDraw);
        bloom_first = u32(indices);
        leaf_squares = bloom_first + max_sites * 6;
        max_v = std::max(max_v, max_sites * 4);
        // The indexed draws' streams: the indices (32-bit, from a run's first vertex) and a placeholder vertex stream as
        // long as the longest run (the vertex shaders read the vertex buffer by the vertex's index).
        static const VertexElement decl[] = {{0, 0, gvk::DECLTYPE_FLOAT1, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 0}, gvk::DECL_END()};
        mesh_vb.Create(max_v * sizeof(float));
        memset(mesh_vb.Map(), 0, max_v * sizeof(float));
        mesh_vb.Unmap(true);
        mesh_ib.Create((indices + (size_t(max_sites) + kPickDraw) * 6) * sizeof(u32));
        u32* index = static_cast<u32*>(static_cast<void*>(mesh_ib.Map()));
        for (u32 m = 0; m < meshes.size(); ++m)
        {
            Packed& p = *packed[m];
            index = std::copy(p.indices.begin(), p.indices.end(), index);
            xr_release(p.indices);
        }
        for (u32 site = 0; site < max_sites; ++site)
            for (const u32 c : {0u, 1u, 2u, 2u, 1u, 3u})
                *index++ = site * 4 + c;
        for (u32 leaf = 0; leaf < kPickDraw; ++leaf)
            for (const u32 c : {0u, 1u, 2u, 0u, 2u, 3u})
                *index++ = leaf * 4 + c;
        mesh_ib.Unmap(true);
        mesh_geom.create(decl, mesh_vb, mesh_ib);
        Msg("* [trees] st9: %u meshes, %u KB of vertices (%u KB of them the foliage's), %u KB of leaf records, %u KB of indices, %u KB of the "
            "bushes' axes", u32(meshes.size()), u32((verts + lverts) >> 8), u32(lverts >> 8), u32(leaves >> 8), u32(indices >> 8), u32(axes.size() >> 8));
        return bool(mesh_geom);
    }

    // The billboards: each template's eight cells in the module's atlas (a row of eight a template), their quads over the
    // model's outline in its own space, the atlas pair made.
    bool build_billboards()
    {
        bb.assign(templates.size(), BbCell{});
        if (templates.empty())
            return true;
        // The look the bake gives each template (da_trees_bake.cpp): its trees' mean youth, its dead look or the Red Forest's
        // needles, and the mean of their records' hemisphere light over their billboards' (the stock billboard's mean vertex
        // light, by which lod.vs scales the atlas's).
        xr_vector<u32> n_tree(templates.size(), 0);
        for (Placement& P : placements)
        {
            if (P.tmpl == ~0u)
                continue;
            BbCell& B = bb[P.tmpl];
            float hemi = 0.f;
            for (const FLOD::_face& F : static_cast<const FLOD*>(P.flod)->facets)
                for (const FLOD::_vertex& v : F.v)
                    hemi += float(color_get_A(v.c_rgb_hemi)) / 32.f;
            P.bb_hemi = hemi / 255.f;
            ++n_tree[P.tmpl];
            B.hemi += P.hemi / std::max(P.bb_hemi, 0.05f);
            B.youth += P.youth;
            B.bush = P.bush;
            // (A dead tree is its species' dead variant; a bush's template has its live ones' picture while any lives.)
            B.dead = P.bush ? P.dead && (n_tree[P.tmpl] == 1 || B.dead) : P.dead;
            B.red = B.red || P.red;
        }
        for (u32 t = 0; t < bb.size(); ++t)
        {
            bb[t].hemi /= float(std::max(n_tree[t], 1u));
            bb[t].youth /= float(std::max(n_tree[t], 1u));
        }
        // The cells, a row of eight a template (halved for every row when they do not fit 4096 lines).
        const u32 sets = u32(templates.size());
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
        bb_w = kBbWidth;
        bb_h = std::max(rows * bb_cell, bb_cell);
        // (The gutter round a facet's rect: the bake draws the trees beyond the facet's edges into it, so the filtering and
        // the mips never reach the next cell.)
        const float gutter = float(bb_cell / 16);
        for (u32 pi = 0; pi < placements.size(); ++pi)
        {
            const Placement& P = placements[pi];
            if (P.tmpl == ~0u || bb[P.tmpl].placement || P.tmpl >= room)
                continue;
            BbCell& B = bb[P.tmpl];
            B.placement = pi + 1;
            const Template& T = templates[P.tmpl];
            const u32 row = P.tmpl / per_row, col = (P.tmpl % per_row) * 8;
            for (u32 f = 0; f < 8; ++f)
            {
                BbView& V = B.view[f];
                // (The quad's uv runs edge to edge over its rect; the bake fills every texel of it.)
                const float x0 = float((col + f) * bb_cell) + gutter, y0 = float(row * bb_cell) + gutter, s = float(bb_cell) - 2.f * gutter;
                V.rect.set(x0 / float(bb_w), y0 / float(bb_h), (x0 + s) / float(bb_w), (y0 + s) / float(bb_h));
                const Fvector across = view_right(f);
                const Fvector2 w = outlines[P.tmpl][f];
                for (u32 k = 0; k < 4; ++k)
                {
                    const bool right = k == 1 || k == 2, low = k >= 2;
                    V.corner[k].mul(across, right ? w.y : w.x);
                    V.corner[k].y = low ? T.lo.y : T.hi.y;
                    V.uv[k].set(right ? V.rect.z : V.rect.x, low ? V.rect.w : V.rect.y);
                }
                V.normal = view_dir(f);
            }
        }
        // (With the bake the pair has a cell's chain of levels, down to its texel: the bake writes them.)
        Flags32 mips{};
        if (da_trees_bake_available())
            mips.assign(CRT::CreateMips | (bb_mips() << CRT::MipsShift));
        bb_d.create(kBbAlbedo, bb_w, bb_h, gvk::FMT_A8R8G8B8, 1, mips);
        bb_nm.create(kBbNormal, bb_w, bb_h, gvk::FMT_A8R8G8B8, 1, mips);
        if (!bb_d || !bb_d->valid() || !bb_nm || !bb_nm->valid())
            return false;
        if (!cards_geometry())
            return false;
        // The cards draw with the stock billboards' states (r3\details_lod.s l_special) and their lod.ps, writing the
        // foliage material of the meshes from the bake's foliage atlas and the frame's snow (the sky's light on it from the
        // environment's cubes: r3\da_shrub_snow.h), on the module's atlas pair.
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
                C.r_Pass("da_tree_lod", "da_tree_lod", FALSE, TRUE, TRUE);
                // (A card always faces the eye; a mirrored tree's winds the other way round.)
                C.r_CullMode(gvk::LEGACY_CULL_NONE);
                C.r_Stencil(TRUE, gvk::CMP_ALWAYS, 0xff, 0x7f, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
                C.r_StencilRef(0x01);
                C.r_Texture("s_base", kBbAlbedo);
                C.r_Texture("s_hemi", kBbNormal);
                C.r_Texture("s_tree_mtl", kBbMaterial);
                C.r_Texture("env_s0", r2_T_envs0);
                C.r_Texture("env_s1", r2_T_envs1);
                C.r_SamplerState("smp_base");
                C.r_SamplerState("smp_linear");
                C.r_SamplerState("smp_rtlinear");
                C.r_End();
            }
        } b_bb;
        s_bb.create(&b_bb, "r2" DELIMITER "da_tree_bb");
        bb_ready = s_bb && s_bb->E[0];
        return bb_ready;
    }

    // kBbDrawCards cards, two triangles each.
    bool cards_geometry()
    {
        constexpr u32 verts = kBbDrawCards * 4;
        static const VertexElement decl[] = {{0, 0, gvk::DECLTYPE_FLOAT1, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 0}, gvk::DECL_END()};
        bb_vb.Create(verts * sizeof(float));
        memset(bb_vb.Map(), 0, verts * sizeof(float));
        bb_vb.Unmap(true);
        xr_vector<u16> indices;
        for (u32 card = 0; card < kBbDrawCards; ++card)
            for (const u32 corner : {0u, 1u, 2u, 2u, 1u, 3u})
                indices.push_back(u16(card * 4 + corner));
        bb_ib.Create(indices.size() * sizeof(u16));
        memcpy(bb_ib.Map(), indices.data(), indices.size() * sizeof(u16));
        bb_ib.Unmap(true);
        bb_geom.create(decl, bb_vb, bb_ib);
        return bool(bb_geom);
    }
    static void cards_render(CBackend& cmd, u32 n)
    {
        cmd.RenderInstanced(gvk::PT_TRIANGLELIST, 0, 0, kBbDrawCards * 4, 0, kBbDrawCards * 2, (n + kBbDrawCards - 1) / kBbDrawCards);
    }

    // The meshes' and the billboards' frame on the immediate context before the G-buffer (the billboards' cells are the
    // bake's: da_trees_bake.cpp).
    void frame_upload(CBackend& cmd) override
    {
        mesh_upload(cmd);
        cards_upload(cmd);
        stamps_upload(cmd);
    }

    // A placement's eight views' normals in the world. Static: made at a placement's first billboard, kept until the
    // population is released.
    struct BbFrame
    {
        Fvector normal[8]{};
        bool made{};
    };
    xr_vector<BbFrame> bb_frames;
    const Fvector* bb_normals(u32 pi)
    {
        if (bb_frames.size() != placements.size())
            bb_frames.assign(placements.size(), BbFrame{});
        BbFrame& F = bb_frames[pi];
        if (!std::exchange(F.made, true))
            for (u32 f = 0; f < 8; ++f)
            {
                placements[pi].xf.transform_dir(F.normal[f], view_dir(f));
                F.normal[f].normalize_safe();
            }
        return F.normal;
    }
    // The frame's cards, near to far: each plant's two views nearest the eye's, one over the other as the stock billboards
    // are (r__dsgraph_render_lods.cpp) - shifted half a radius toward the eye, the alpha its band's and the far plane's
    // dissolve.
    void cards_upload(CBackend& cmd)
    {
        bb_cards.clear();
        if (bb_frame.empty() || !bb_ready)
            return;
        std::sort(bb_frame.begin(), bb_frame.end(), [](const BbItem& a, const BbItem& b) { return a.d < b.d; });
        const Latch& L = latch();
        const auto share = [](float x) { return u32(std::clamp(x, 0.f, 1.f) * 65535.f + 0.5f); };
        bb_cards.reserve(bb_frame.size());
        for (const BbItem& item : bb_frame)
        {
            const Instance& I = instances[item.inst];
            const Placement& P = placements[I.placement];
            Fvector dir;
            dir.sub(I.bound.P, L.cam);
            const float dist = dir.magnitude();
            dir.div(std::max(dist, EPS_S));
            float alpha = item.alpha;
            if (L.far_plane > 1.f)
            {
                alpha *= std::clamp(
                    (L.far_plane * g_far_cards->gone_at - dist) / (L.far_plane * g_far_cards->dissolves_over), 0.f, 1.f);
            }
            // The eight views as the plant stands: the two nearest the way it is looked at.
            const Fvector* N = bb_normals(I.placement);
            u32 best = 0, next = 1;
            float d_best = -2.f, d_next = -2.f, d_third = -2.f;
            for (u32 f = 0; f < 8; ++f)
            {
                const float dd = dir.dotproduct(N[f]);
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
            // The card between the two views' quads (their corners: the top left, the top right, the low right, the low left).
            const Fvector(&A)[4] = bb[I.tmpl].view[next].corner;
            const Fvector(&B)[4] = bb[I.tmpl].view[best].corner;
            Fvector corner[4];
            for (const u32 k : {0u, 1u, 3u})
            {
                Fvector p;
                p.lerp(A[k], B[k], factor);
                P.xf.transform_tiny(corner[k], p);
            }
            BbCard card;
            card.across.sub(corner[1], corner[0]);
            card.down.sub(corner[3], corner[0]);
            card.corner.mad(corner[0], dir, -g_far_cards->nearer * I.bound.R);
            card.hemi = P.bb_hemi * kLodScale;
            card.cells = (I.tmpl * 8 + next) | ((I.tmpl * 8 + best) << 16);
            card.alpha_factor = share(alpha) | (share(factor) << 16);
            bb_cards.push_back(card);
        }
        const u32 bytes = u32(bb_cards.size() * sizeof(BbCard));
        if (!room(bb_cards_b, bytes, false, true, 0, "trees billboards' cards"))
        {
            bb_cards.clear();
            return;
        }
        const gvk::Box box{0, 0, 0, bytes, 1, 1};
        HW.get_context(cmd.context_id)->UpdateSubresource(bb_cards_b.buf, 0, &box, bb_cards.data(), 0, 0);
    }
    // The far billboards in the G-buffer.
    void render_billboards(CBackend& cmd) override
    {
        bb_drawn = 0;
        if (bb_cards.empty() || (ps_r__dbg_trees & 256))
            return;
        CGpuTimerScope gpu(CGpuTimers::TreesBb);
        const u32 n = u32(bb_cards.size());
        cmd.set_xform_world(Fidentity);
        cmd.set_Element(s_bb->E[0]);
        // (The foliage codes' dither turns with the frame as the meshes' does: da_tree_lod.ps.)
        cmd.set_c("da_tree_lod", float(da_dither_frame()), 0.f, 0.f, 0.f);
        cmd.set_c("da_tree_card", float(n), float(bb_cell), 0.f, 0.f);
        cmd.set_c("da_tree_card_atlas", 1.f / float(bb_w), 1.f / float(bb_h), float(bb_w / bb_cell), 0.f);
        cmd.set_Resource(gvk::Stage::VS, 0, bb_cards_b.srv);
        // (The billboards' sway takes the trees' frame-wide wave and wind: no stock tree may have set them.)
        FTreeVisual::SetupInstancedGlobals(cmd);
        cmd.set_Geometry(bb_geom);
        cards_render(cmd, n);
        cmd.set_CullMode(CULL_CCW);
        bb_drawn = n;
    }

    // ---- Lifecycle ----
    void read_kinds(bool shaders) override
    {
        data_reload();
        if (std::none_of(std::begin(g_data.species), std::end(g_data.species), [](const Species& s) { return s.used; }))
            Msg("* [trees] no species of dead_air_x64_trees.ltx or dead_air_x64_shrubs.ltx: the stock trees and bushes stand");
        else if (!shaders)
        {
            Msg("! [trees] the trees and the bushes are off on this level (the shaders or the textures are missing): the stock ones "
                "stand");
            failed = true;
        }
        else
            growing = true;
    }

    void read_own_models() override
    {
        if (!growing || pinned_species() >= 0)
            return;
        Wanted wanted;
        wanted.community(level_community(), false);
        read_models_of(wanted);
    }

    void find_places() override
    {
        if (!growing)
            return;
        CGpuTimers::RegisterField("trees_cpu", [] {
            Population& P = plants();
            const u64 ticks = P.cpu_ticks.exchange(0, std::memory_order_relaxed);
            const u32 frames = P.cpu_frames.exchange(0, std::memory_order_relaxed);
            return frames ? float(double(ticks) * 1000.0 / double(CPU::qpc_freq) / frames) : 0.f;
        });
        placements.clear();
        collect_bushes();
        collect_trees();
        find_stands();
    }

    void read_other_models() override
    {
        if (!growing || pinned_species() >= 0)
            return;
        Wanted wanted;
        const s32 level = level_community();
        for (const Placement& P : placements)
        {
            if (P.bush)
            {
                wanted.species[P.species] = true;
                continue;
            }
            const Kind& k = *P.k;
            if (k.species >= 0)
                wanted.species[k.species] = true;
            wanted.community(k.community, k.dead);
            if (k.red)
                wanted.community(g_data.red_comm, k.dead);
            if (k.habitat)
                wanted.community(level, k.dead);
        }
        read_models_of(wanted);
    }

    bool choose() override
    {
        if (!growing)
            return false;
        growing = false;
        if (!create_mesh_shaders(s_mesh))
        {
            Msg("! [trees] the trees and the bushes are off on this level (the shaders of the SpeedTree models are missing): the stock ones "
                "stand");
            failed = true;
            return false;
        }
        pick_species();
        if (std::none_of(placements.begin(), placements.end(), [](const Placement& P) { return P.species >= 0; }))
        {
            Msg("* [trees] no stock tree or bush of this level grows a plant of the data (%u placements)", u32(placements.size()));
            placements.clear();
            return false;
        }
        for (const Placement& P : placements)
            if (P.species >= 0)
                census().candidates[P.candidate].taken = true;
        growing = true;
        return true;
    }

    void take_places() override
    {
        if (!growing)
            return;
        growing = false;
        if (!build_billboards())
            Msg("! [trees] the billboard atlas could not be made: the far trees keep their meshes' last level");
        stamps_create();
        build_grid(*this);
        tables_dirty();
        loaded = active = !instances.empty();
        if (wanted())
            set_detached(true, false);
        const auto sunk = std::count_if(placements.begin(), placements.end(), [](const Placement& P) { return P.sunk > 0.f; });
        const auto bushes = std::count_if(instances.begin(), instances.end(), [](const Instance& I) { return I.bush; });
        Msg("* [trees] %u trees and %u bushes of %u placements (%u lowered into the ground), %u templates, %u meshes, billboard atlas %ux%u (%u px cells)",
            u32(instances.size() - bushes), u32(bushes), u32(placements.size()), u32(sunk), u32(templates.size()), u32(meshes.size()), bb_w, bb_h, bb_cell);
    }

    // The level's collision of the trees that stand in for stock ones (CObjectSpace::Edit), made once a level load: every
    // triangle of a tree material goes to the stock tree it belongs to - among the trees whose boxes hold it, the one on
    // whose trunk it lies, else the nearest (a replaced tree by its trunk line, the others by their boxes, a tie theirs) -,
    // the replaced trees' leave, and each replaced tree's model's wood comes in as prisms along its hull's chains, of the
    // material and in the sector its stock trunk had. The stock models shown again (r__trees 0) keep the new collision.
    void collide() override
    {
        if (!g_pWorld || instances.empty())
            return;
        CObjectSpace& space = g_pWorld->ObjectSpace;
        const CDB::MODEL* model = space.GetStaticModel();
        const CDB::TRI* tris = space.GetStaticTris();
        const Fvector* verts = space.GetStaticVerts();
        if (!model || !tris || !verts)
            return;
        const u64 start = CPU::QPC();
        const u32 n_tris = u32(model->get_tris_count());
        // The tree materials by their names (ground_at's rule); the wood a tree without a stock trunk is given: a
        // trunk's, else any solid tree material.
        const TreeWood& law = *g_tree_wood;
        const pcstr of_tree = law.material.c_str(), of_trunk = law.trunk_material.c_str();
        xr_vector<u8> tree_mtl;
        u16 wood = u16(-1);
        for (auto I = GMLib.FirstMaterial(); I != GMLib.LastMaterial(); ++I)
        {
            const pcstr name = (*I)->m_Name.c_str();
            const bool tree = name && strstr(name, of_tree);
            const bool solid = tree && !(*I)->Flags.test(SGameMtl::flPassable);
            if (solid && (wood == u16(-1) || (strstr(name, of_trunk) && !strstr(GMLib.GetMaterialByIdx(wood)->m_Name.c_str(), of_trunk))))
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
        // (A replaced bush keeps the stock bush's triangles, as a model that is not replaced does.)
        for (u32 pi = 0; pi < placements.size(); ++pi)
            if (inst_of[pi] >= 0 && !placements[pi].bush)
            {
                owners[placements[pi].candidate].inst = inst_of[pi];
                owners[placements[pi].candidate].k = placements[pi].k;
            }
        constexpr float kCell = 8.f;
        const auto cell_key = [](int x, int z) { return (u64(u32(x)) << 32) | u64(u32(z)); };
        xr_flat_hash_map<u64, xr_vector<u32>> grid;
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
            o.box.grow(law.stock_margin / o.scale);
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
            if (tris[t].face.material < tree_mtl.size() && tree_mtl[tris[t].face.material])
                candidates.push_back(t);
        xr_vector<s32> goes(candidates.size(), -1);
        xr_parallel_for("trees: collision", TaskRange<size_t>(0, candidates.size(), 4096), [&](const TaskRange<size_t>& range) {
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
                        if (d < law.stock_trunk && (!on_trunk || d < best))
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
        xr_flat_hash_map<u16, u32> by_mtl;
        for (size_t i = 0; i < candidates.size(); ++i)
        {
            if (goes[i] < 0)
                continue;
            const CDB::TRI& T = tris[candidates[i]];
            removed.push_back(candidates[i]);
            ++by_mtl[u16(T.face.material)];
            Look& L = look[goes[i]];
            if (!L.known && solid_mtl(T.face.material))
                L = {u16(T.face.material), u16(T.face.sector), true};
        }
        // The models' wood: rings around each chain, every face turned outward, the
        // chain's thin end closed.
        xr_vector<Fvector> add_verts;
        xr_vector<CDB::TRI> add_tris;
        u32 hulled = 0;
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
                if (wood == u16(-1) || H.rings[0].w * scale < law.solid)
                    continue;
                // (The sector of the ground under the trunk.)
                Fvector base;
                P.xf.transform_tiny(base, Fvector{H.rings[0].x, H.rings[0].y + law.ground_from, H.rings[0].z});
                ray.ray_query(CDB::OPT_ONLYNEAREST, model, base, Fvector{0.f, -1.f, 0.f}, law.ground_reach);
                L = {wood, ray.r_count() ? u16(tris[ray.r_begin()->id].face.sector) : u16(0), true};
            }
            const SGameMtl* M = GMLib.GetMaterialByIdx(L.material);
            CDB::TRI proto{};
            proto.face.material = L.material;
            proto.face.sector = L.sector;
            proto.face.suppress_shadows = M && M->Flags.is(SGameMtl::flSuppressShadows);
            proto.face.suppress_wm = M && M->Flags.is(SGameMtl::flSuppressWallmarks);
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
                const u32 n = u32(c.size()), sides = law.sides[rad[0] >= law.round_from ? 0 : 1];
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
            ++hulled;
        }
        if (removed.empty() && add_tris.empty())
            return;
        space.Edit(removed, add_verts, add_tris);
        string256 mtls{};
        for (const auto& [m, count] : by_mtl)
            if (const SGameMtl* M = GMLib.GetMaterialByIdx(m); M && xr_strlen(mtls) < 200)
            {
                string128 one;
                xr_sprintf(one, "%s%s %u", mtls[0] ? ", " : "", M->m_Name.c_str(), count);
                xr_strcat(mtls, one);
            }
        Msg("* [trees] collision: %u stock triangles of %u tree-material ones left (%s), %u trees' models came in as %u triangles, "
            "%.0f ms",
            u32(removed.size()), u32(candidates.size()), mtls[0] ? mtls : "none", hulled, u32(add_tris.size()),
            float(CPU::QPC() - start) * 1000.f / float(CPU::qpc_freq));
    }

    // The stock trees the trees replace leave (or rejoin) their parent hierarchy, whole: every consumer of the sector
    // hierarchies is rid of them; their parts stay alive (the wind roots).
    void set_detached(bool detach, bool announce) override
    {
        if (detached == detach)
            return;
        for (const Instance& I : instances)
        {
            const Placement& P = placements[I.placement];
            if (!P.flod || !P.parent)
                continue;
            auto& children = P.parent->children;
            const auto it = std::find(children.begin(), children.end(), P.flod);
            // (A group's bushes share their stock model.)
            if (detach)
            {
                if (it != children.end())
                    children.erase(it);
            }
            else if (it == children.end())
                children.push_back(P.flod);
        }
        detached = detach;
        RImplementation.Statics.outdate();
        if (announce)
            Msg("* [trees] %s", detached ? "the trees and the bushes stand in for the stock ones" : "the stock trees and bushes are back (QA)");
    }

    void drop_data() override
    {
        shrubs_drop();
        g_data.~Data();
        new (&g_data) Data();
    }

    void release_meshes()
    {
        mesh_v_b.release();
        mesh_lv_b.release();
        mesh_leaf_b.release();
        mesh_bloom_b.release();
        axes_b.release();
        mesh_geom.destroy();
        // Called before the first build too: a buffer never made has no reference to give back.
        if (mesh_vb.IsValid())
            mesh_vb.Release();
        if (mesh_ib.IsValid())
            mesh_ib.Release();
    }

    // Another preset: the card holds another share of the leaves.
    bool outdated() const override { return !meshes.empty() && held_leaves != g_tree_detail->leaves[preset]; }
    void refit() override
    {
        xr_vector<ModelFile> files;
        for (const Mesh& M : meshes)
        {
            StModel& model = st_models.find(M.name)->second;
            const auto file = std::ranges::find(files, &model, &ModelFile::model);
            if (file == files.end())
                files.push_back({M.name, &model, {M.species}});
            else
                file->species.push_back(M.species);
        }
        for (const ModelFile& file : files)
        {
            file.model->packed.clear();
            file.model->ok = false;
        }
        read_files(files);
        held_leaves = g_tree_detail->leaves[preset];
        if (!std::all_of(files.begin(), files.end(), [](const ModelFile& file) { return file.model->ok; }))
        {
            Msg("! [trees] the models could not be read again: the leaves of the preset before stay");
            return;
        }
        release_meshes();
        if (!build_meshes())
            Msg("! [trees] the meshes of the preset could not be made");
        da_trees_bake_rebake();
    }

    void release() override
    {
        set_detached(false, false);
        s_bb.destroy();
        bb_d.destroy();
        bb_nm.destroy();
        bb_cards_b.release();
        stamps_release();
        bb_geom.destroy();
        if (bb_vb.IsValid())
            bb_vb.Release();
        if (bb_ib.IsValid())
            bb_ib.Release();
        bb.clear();
        bb_cards.clear();
        bb_frame.clear();
        bb_frames.clear();
        lamp_held.clear();
        lamp_hold = nullptr;
        bb_ready = false;
        bb_w = bb_h = bb_cell = 0;
        release_meshes();
        mesh_item_b.release();
        mesh_light_b.release();
        mesh_cut_table_b.release();
        for (GpuBuffer* b : {&mesh_pick_jobs_b, &mesh_pick_b, &mesh_pick_tally_b})
            b->release();
        for (u32 s = 0; s < kCutSlots; ++s)
        {
            mesh_cut_items_b[s].release();
            cut_row0[s] = cut_rows_n[s] = 0;
            cut_frame[s] = ~0u;
        }
        for (u32 s = 0; s < kPasses; ++s)
        {
            mesh_args_b[s].release();
            plans[s].groups.clear();
        }
        mesh_rec_b.release();
        mesh_light_args_b.release();
        mesh_light_rec_b.release();
        light_plans.clear();
        cut_rows.clear();
        cut_table.clear();
        s_mesh = MeshShaders{};
        st_models.clear();
        meshes.clear();
        tmpl_mesh.clear();
        outlines.clear();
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
        frame_slot.clear();
        loaded = active = detached = failed = growing = false;
        max_height[0] = max_height[1] = 0.f;
    }

    // ---- The frame ----
    // The trunk's sway on the stock root's oscillator now and a frame back, the tree's height and its collision's top, and
    // the tree's youth over its first junction slot, 0: a model has none (record words 20..23).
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
        w[3] = u8f(I.youth) << 24;
    }

    // ---- The SpeedTree models' frame ----
    // A list of the frame's (slot: a pass, or a shadowed light's place among the frame's) or the lights' items: its mesh,
    // level and flags - the tree stands bare (no foliage draw), its transform mirrors (the wood's front faces turn), it
    // fades into its billboard (the view's: its wood under the far bark's dither), the level's part its foliage is
    // drawn in (the view's: kListPart times it), a map's foliage drawn depth-only (kListDepth: leaf_depth).
    static constexpr u32 kListBare = 1, kListMirror = 2, kListFade = 4, kListDepth = 8, kListPart = 16, kListFlags = kListPart * kStParts;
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

    // A tree's level by its height on the render (render pixels): the finest from the preset's `finest_px` (over
    // r__trees_lod_scale) on, each next from `next_level` of the one before, the last on; over the last of a level's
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
        const TreeDetail& law = *g_tree_detail;
        const float next = law.next_level;
        float t = law.finest_px[preset] / std::max(lod, 0.05f);
        z = std::clamp(std::log(std::max(t * law.over_finest * d / std::max(h, 1e-3f), 1.f)) / law.z_range, 0.f, 1.f);
        // (As the item's word carries it: the part a tree is drawn in is its z's there.)
        z = std::round(z * 4095.f) / 4095.f;
        u32 k = 0;
        while (k < last && h < t * d)
        {
            t *= next;
            ++k;
        }
        if (k < last)
        {
            const float d_end = h / t, d_start = k ? h / (t / next) : 0.f;
            morph = smoothstep(d_end - law.morphs_over * (d_end - d_start), d_end, d);
        }
        return k;
    }
    // The view's level for a tree h_px tall on the render (mesh_level's rule without the pin, the morph or z).
    u32 height_level(const Instance& I, float h_px) const
    {
        const u32 last = meshes[tmpl_mesh[I.tmpl]].levels - 1;
        const float next = g_tree_detail->next_level;
        float t = g_tree_detail->finest_px[preset] / std::max(lod, 0.05f);
        u32 k = 0;
        while (k < last && h_px < t)
        {
            t *= next;
            ++k;
        }
        return k;
    }
    // The level a tree casts its shadow from, `coarser` than its finest (r__trees_st_lod: than the pinned one): the
    // map's own, never the distance's - a caster that changed its level as the eye walked flashed its whole shadow.
    u32 mesh_caster_level(const Instance& I, u32 coarser) const
    {
        const u32 last = meshes[tmpl_mesh[I.tmpl]].levels - 1;
        return std::min(u32(std::max(ps_r__trees_st_lod, 0)) + coarser, last);
    }
    // The word of a tree's item in a pass that is not the view's, on a level: unmorphed, its foliage as the next level
    // begins (Mesh::pass_level), `share` of its shadow left.
    u32 pass_word(const Instance& I, u32 level, float share) const
    {
        const Mesh& M = meshes[tmpl_mesh[I.tmpl]];
        return item_word(0.f, Mesh::level_z(M.pass_level(level)), share);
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
        if (const u32 run = frame_run(); run != ~0u)
        {
            mesh_sink[run].push_back({list, i, word});
            return;
        }
        if (rec == ~0u)
            return;
        mesh_frame.push_back({list, rec, word});
        ++mesh_pass_n[pass];
    }
    bool casts(u32 pass) const override { return pass < kPasses && mesh_pass_n[pass] > 0; }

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
        for (u32 k = from; k < items.size(); ++k)
            items[k].order = k;
        std::stable_sort(items.begin() + from, items.end(), [](const MeshItem& a, const MeshItem& b) { return a.list < b.list; });
        for (u32 k = from; k < items.size(); ++k)
        {
            const u32 at = u32(words.size() / 2);
            if (k == from || items[k].list != items[k - 1].list)
                ranges.push_back({items[k].list, at, 0, items[k].order});
            ++ranges.back().count;
            words.push_back(items[k].rec);
            words.push_back(items[k].word);
        }
    }
    // A run's triangles (its foliage's but where it stands bare); view: a run of the view.
    u32 range_tris(const MeshRange& r, bool view) const
    {
        const Mesh& M = meshes[list_mesh(r.list)];
        const u32 level = list_level(r.list);
        const u32 leaf_i = (r.list & kListBare) ? 0u : M.leaf_run(level, list_part(r.list), view).count;
        return r.count * ((M.lv[level].icount + leaf_i) / 3);
    }

    // The frame's draws merged by pipeline (draw_plan): a pass's (or a shadowed light's) groups - a pipeline's run of
    // indexed draws' arguments (kArgWords each, one a run of the pass and a kind) and, at the same places, their draw
    // records (kRecWords each: r3\da_tree_mesh_vs.h tree_mesh_draw) -, each group one indirect call. The view's groups:
    // the wood under the near bark (its finest level, not fading) and the far one, each by the faces' winding; the
    // foliage, from r__trees_st_far on without its flutter; the flowers. A map's: the wood (not the rain map's); the
    // foliage alpha-tested, and depth-only where a leaf spans too few of the map's texels (kListDepth), each near and far.
    enum DrawSh : u8
    {
        dsWood,
        dsWoodFar,
        dsLeaf,
        dsLeafFar,
        dsBloom,
        dsWoodShadow,
        dsLeafShadow,
        dsLeafFarShadow,
        dsLeafDepth,
        dsLeafFarDepth
    };
    struct DrawGroup
    {
        u8 sh;
        bool cw;
        u32 first, count;
        bool picked{}; // its pieces are the picked ones (plan_picks)
    };
    struct DrawPlan
    {
        xr_vector<DrawGroup> groups;
        u32 rec0{};
    };
    static constexpr u32 kArgWords = 5;
    DrawPlan plans[kPasses];
    xr_vector<DrawPlan> light_plans;
    xr_vector<u32> draw_args, draw_recs, light_args, light_recs;
    GpuBuffer mesh_args_b[kPasses], mesh_rec_b, mesh_light_args_b, mesh_light_rec_b;
    // Counts of the last frame for r__trees_stats: indirect calls by pass (the lights' together), and the items drawn
    // depth-only of each map's.
    u32 draw_calls[kPasses + 1]{}, last_calls[kPasses + 1]{};

    // A run's draw of a kind (0 wood, 1 foliage, 2 flowers) into a plan's arrays: its arguments and its record.
    // (pick: the first of its picked pieces + 1, 0 none.)
    void plan_draw(const MeshRange& r, u32 kind, IndexRun ir, bool view, xr_vector<u32>& args, xr_vector<u32>& recs, u32 pick = 0) const
    {
        const Mesh& M = meshes[list_mesh(r.list)];
        const u32 level = list_level(r.list);
        const MeshLevel& lv = M.lv[level];
        const MeshLevel& pl = M.lv[view ? level : M.pass_level(level)];
        const float card = pl.leaf_first[0] == M.tri_first ? M.card_tri : M.card_quad;
        args.insert(args.end(), {pick ? 0u : ir.count, pick ? 1u : r.count, ir.first, 0u, 0u});
        const auto f = [](float v) { return std::bit_cast<u32>(v); };
        recs.insert(recs.end(), {kind == 0 ? lv.vbase[0] : (kind == 1 ? lv.vbase[1] : 0u), r.first, kind == 2 ? M.bloom0 : M.leaf0, pick,
                                    f(M.crown.x), f(M.crown.y), f(M.crown.z), f(M.height),
                                    kind == 2 ? 0u : f(M.thin_n), f(kind == 2 ? M.bloom_a : M.thin_a), f(M.thin_b), kind == 2 ? f(1.f) : f(M.thin_w),
                                    f(card), 0u, 0u, 0u});
    }
    // The view's leaves and flowers picked one by one (r3\da_tree_mesh_pick.cs; docs/dead-air/TREES.md, "The leaves that are
    // seen"). A run's leaves, where each is a square of four vertices, and its flowers' sites go through the card's pick: the
    // run takes room for every one of them in the list of picked pieces, as many draws of up to kPickDraw squares as that
    // needs - their counts written by the pick - and a job a plant and kPickJob of its pieces. A job's words: da_tree_mesh_pick.cs.
    static constexpr u32 kPickDraw = 16384, kPickJob = 2048, kPickPlants = 1 << 12, kPickPieces = 1 << 20, kPickMost = 1 << 23;
    static constexpr u32 kPickJobWords = 12;
    xr_vector<u32> pick_jobs;
    u32 pick_room{}, pick_runs{}, pick_frame{~0u};
    GpuBuffer mesh_pick_jobs_b, mesh_pick_b, mesh_pick_tally_b;
    // The pieces of a run's kind (1 foliage, 2 flowers) for the pick: the first and the count, none where it is drawn whole.
    IndexRun picks_of(const MeshRange& r, u32 kind) const
    {
        const Mesh& M = meshes[list_mesh(r.list)];
        IndexRun of = kind == 2 ? M.bloom_sites() : IndexRun{};
        if (kind == 1 && M.cards)
            if (const IndexRun ir = M.leaf_run(list_level(r.list), list_part(r.list), true); ir.first == M.quad_first)
                of = {0, ir.count / 6};
        return r.count <= kPickPlants && of.first + of.count <= kPickPieces ? of : IndexRun{};
    }
    void plan_picks(const MeshRange& r, u32 kind, IndexRun of, u32 arg_base, xr_vector<u32>& args, xr_vector<u32>& recs)
    {
        const Mesh& M = meshes[list_mesh(r.list)];
        const auto f = [](float v) { return std::bit_cast<u32>(v); };
        const u32 draw = u32(args.size() / kArgWords), tally = pick_runs++ | (kind == 2 ? 1u << 31 : 0u), most = of.count * r.count;
        for (u32 at = 0; at < most; at += kPickDraw)
            plan_draw(r, kind, {kind == 2 ? bloom_first : leaf_squares, 0}, true, args, recs, pick_room + at + 1);
        pick_room += most;
        for (u32 plant = 0; plant < r.count; ++plant)
            for (u32 at = 0; at < of.count; at += kPickJob)
                pick_jobs.insert(pick_jobs.end(), {draw, draw - arg_base, tally, plant, of.first + at, std::min(of.count - at, kPickJob), 0u, 0u,
                                                      f(M.bound_c.x), f(M.bound_c.y), f(M.bound_c.z), f(M.bound_r)});
    }
    // The plan of slot `slot`'s runs of `ranges` [from, to) drawn in pass `pass`; slots: each run's three draws' places
    // among the pass's arguments (~0u none), by the run's index.
    void plan_pass(const xr_vector<MeshRange>& ranges, u32 from, u32 to, u32 slot, u32 pass, DrawPlan& plan, xr_vector<u32>& args,
        xr_vector<u32>& recs, u32 arg_base, xr_vector<std::array<u32, 3>>* slots)
    {
        plan.groups.clear();
        plan.rec0 = arg_base;
        const bool view = pass == 0, rain = pass == kRainPass;
        const u32 far_leaf = u32(std::max(ps_r__trees_st_far, 0));
        // (The slot's runs by their nearest item: each group runs near to far as a whole, so the depth test turns away
        // what a nearer run hides.)
        const ScratchScope scratch;
        ScratchVector<u32> runs(scratch);
        struct Taken
        {
            u32 run, kind;
            bool operator==(const Taken&) const = default;
        };
        ScratchVector<Taken> taken(scratch); // (the runs' kinds that the pick took)
        for (u32 k = from; k < to; ++k)
            if (list_slot(ranges[k].list) == slot)
                runs.push_back(k);
        std::sort(runs.begin(), runs.end(), [&ranges](u32 a, u32 b) { return ranges[a].nearest < ranges[b].nearest; });
        const auto group = [&](u8 sh, bool cw, auto pick) {
            DrawGroup g{sh, cw, u32(args.size() / kArgWords) - arg_base, 0};
            for (const u32 k : runs)
            {
                const MeshRange& r = ranges[k];
                u32 kind = 0;
                IndexRun ir{0, 0};
                if (!pick(r, kind, ir) || !ir.count || std::ranges::find(taken, Taken{k, kind}) != taken.end())
                    continue;
                if (slots)
                    (*slots)[k][kind] = u32(args.size() / kArgWords) - arg_base;
                plan_draw(r, kind, ir, view, args, recs);
                ++g.count;
            }
            if (g.count)
                plan.groups.push_back(g);
        };
        // A run's pieces of a kind go through the pick.
        const bool picks = view && slots && mesh_cut_ready(s_mesh);
        const auto picked = [&](const MeshRange& r, u32 kind) {
            const IndexRun of = picks ? picks_of(r, kind) : IndexRun{};
            const u64 jobs = pick_jobs.size() / kPickJobWords + u64(r.count) * (of.count / kPickJob + 1);
            return of.count && pick_room + u64(of.count) * r.count <= kPickMost && jobs < 65536 ? of : IndexRun{};
        };
        const auto pick_group = [&](u8 sh, u32 kind, auto test) {
            DrawGroup g{sh, false, u32(args.size() / kArgWords) - arg_base, 0, true};
            for (const u32 k : runs)
                if (test(ranges[k]))
                    if (const IndexRun of = picked(ranges[k], kind); of.count)
                    {
                        plan_picks(ranges[k], kind, of, arg_base, args, recs);
                        taken.push_back({k, kind});
                    }
            g.count = u32(args.size() / kArgWords) - arg_base - g.first;
            if (g.count)
                plan.groups.push_back(g);
        };
        // (cw: the view's faces wound the other way round; a map's draw both sides.)
        const auto wood = [this](int cw, auto test) {
            return [this, cw, test](const MeshRange& r, u32& kind, IndexRun& ir) {
                if ((cw >= 0 && (cw != 0) != ((r.list & kListMirror) != 0)) || !test(r))
                    return false;
                const MeshLevel& lv = meshes[list_mesh(r.list)].lv[list_level(r.list)];
                kind = 0;
                ir = {lv.ifirst, lv.icount};
                return true;
            };
        };
        const auto leaf = [this, view, far_leaf](bool close, bool depth) {
            return [this, view, far_leaf, close, depth](const MeshRange& r, u32& kind, IndexRun& ir) {
                const u32 level = list_level(r.list);
                if ((r.list & kListBare) || (level < far_leaf) != close || ((r.list & kListDepth) != 0) != depth)
                    return false;
                kind = 1;
                ir = meshes[list_mesh(r.list)].leaf_run(level, list_part(r.list), view);
                return true;
            };
        };
        if (view)
        {
            const auto near_bark = [](const MeshRange& r) { return list_level(r.list) == 0 && !(r.list & kListFade); };
            const auto far_bark = [](const MeshRange& r) { return list_level(r.list) > 0 || (r.list & kListFade); };
            for (const int cw : {0, 1})
                group(dsWood, cw != 0, wood(cw, near_bark));
            for (const int cw : {0, 1})
                group(dsWoodFar, cw != 0, wood(cw, far_bark));
            for (const bool close : {true, false})
            {
                const u8 sh = close ? dsLeaf : dsLeafFar;
                pick_group(sh, 1, [far_leaf, close](const MeshRange& r) {
                    return !(r.list & kListBare) && (list_level(r.list) < far_leaf) == close;
                });
                group(sh, false, leaf(close, false));
            }
            if (mesh_bloom_b.srv)
                pick_group(dsBloom, 2, [](const MeshRange&) { return true; });
            if (mesh_bloom_b.srv)
                group(dsBloom, false, [this](const MeshRange& r, u32& kind, IndexRun& ir) {
                    const IndexRun sites = meshes[list_mesh(r.list)].bloom_sites();
                    kind = 2;
                    ir = {bloom_first + sites.first * 6, sites.count * 6};
                    return sites.count != 0;
                });
            return;
        }
        if (!rain)
        {
            const auto any = [](const MeshRange&) { return true; };
            group(dsWoodShadow, false, wood(-1, any));
        }
        group(dsLeafShadow, false, leaf(true, false));
        group(dsLeafFarShadow, false, leaf(false, false));
        group(dsLeafDepth, false, leaf(true, true));
        group(dsLeafFarDepth, false, leaf(false, true));
    }

    // The cuts (r3\da_tree_mesh_cut.cs) of the view and the sun cascades: their table - a row a run of the pass (cut_rows
    // the runs: the view's first, then each cascade's, cut_row0 / cut_rows_n a slot's) -, per slot the survivors' items;
    // the cut writes each survivor count into the pass's arguments. A row: the run's first item and count, its wood's,
    // foliage's and flowers' places among the pass's arguments (~0u none), the model's bounding sphere (model space).
    static constexpr u32 kCutSlots = 1 + kCascades;
    GpuBuffer mesh_cut_table_b, mesh_cut_items_b[kCutSlots];
    xr_vector<u32> cut_rows, cut_table;
    u32 cut_row0[kCutSlots]{}, cut_rows_n[kCutSlots]{};
    // The frame a cascade's cut ran in (its draws take the survivors then).
    u32 cut_frame[kCutSlots]{~0u, ~0u, ~0u, ~0u};
    // The frame's plans of its passes, their arguments and records on the GPU, and the cuts' table.
    void plans_upload(CBackend& cmd)
    {
        draw_args.clear();
        draw_recs.clear();
        pick_jobs.clear();
        pick_room = pick_runs = 0;
        cut_rows.clear();
        cut_table.clear();
        std::fill(std::begin(cut_rows_n), std::end(cut_rows_n), 0u);
        xr_vector<std::array<u32, 3>> slots(mesh_ranges.size(), std::array<u32, 3>{~0u, ~0u, ~0u});
        u32 arg_from[kPasses + 1]{};
        for (u32 s = 0; s < kPasses; ++s)
        {
            arg_from[s] = u32(draw_args.size() / kArgWords);
            plan_pass(mesh_ranges, 0, u32(mesh_ranges.size()), s, s, plans[s], draw_args, draw_recs, arg_from[s], &slots);
        }
        arg_from[kPasses] = u32(draw_args.size() / kArgWords);
        bool ok = upload_items(cmd, mesh_rec_b, draw_recs, "trees st9 draw records");
        for (u32 s = 0; ok && s < kPasses; ++s)
            if (const u32 n = arg_from[s + 1] - arg_from[s]; n)
            {
                ok = room(mesh_args_b[s], n * kArgWords * 4, true, false, gvk::RESOURCE_MISC_DRAWINDIRECT_ARGS, "trees st9 draw args");
                if (ok)
                {
                    const gvk::Box box{0, 0, 0, n * kArgWords * 4, 1, 1};
                    HW.get_context(cmd.context_id)->UpdateSubresource(mesh_args_b[s].buf, 0, &box, draw_args.data() + size_t(arg_from[s]) * kArgWords, 0, 0);
                }
            }
        ok = ok && upload_items(cmd, mesh_pick_jobs_b, pick_jobs, "trees st9 pick jobs") &&
            (pick_jobs.empty() || (room(mesh_pick_b, pick_room * 4, true, true, 0, "trees st9 picks") &&
                room(mesh_pick_tally_b, pick_runs * 4, true, false, 0, "trees st9 pick tallies")));
        if (!ok)
        {
            for (DrawPlan& p : plans)
                p.groups.clear();
            pick_jobs.clear();
            return;
        }
        if (!mesh_cut_ready(s_mesh))
            return;
        for (u32 s = 0; s < kCutSlots; ++s)
        {
            cut_row0[s] = u32(cut_rows.size());
            for (u32 k = 0; k < mesh_ranges.size(); ++k)
                if (list_slot(mesh_ranges[k].list) == s)
                    cut_rows.push_back(k);
            cut_rows_n[s] = u32(cut_rows.size()) - cut_row0[s];
        }
        for (const u32 k : cut_rows)
        {
            const MeshRange& r = mesh_ranges[k];
            const Mesh& M = meshes[list_mesh(r.list)];
            cut_table.insert(cut_table.end(), {r.first, r.count, slots[k][0], slots[k][1], slots[k][2], 0u, 0u, 0u,
                                                  std::bit_cast<u32>(M.bound_c.x), std::bit_cast<u32>(M.bound_c.y),
                                                  std::bit_cast<u32>(M.bound_c.z), std::bit_cast<u32>(M.bound_r)});
        }
        ok = !cut_rows.empty() && upload_items(cmd, mesh_cut_table_b, cut_table, "trees st9 cut table");
        // (A slot's own buffers: the cascades cut and draw on their own contexts.)
        for (u32 s = 0; ok && s < kCutSlots; ++s)
            ok = !cut_rows_n[s] || room(mesh_cut_items_b[s], mesh_item_b.bytes, true, true, 0, "trees st9 cut items");
        if (!ok)
        {
            cut_rows.clear();
            std::fill(std::begin(cut_rows_n), std::end(cut_rows_n), 0u);
        }
    }

    xr_vector<u32> mesh_words;
    void mesh_upload(CBackend& cmd)
    {
        for (DrawPlan& p : plans)
            p.groups.clear();
        std::copy(std::begin(draw_calls), std::end(draw_calls), std::begin(last_calls));
        std::fill(std::begin(draw_calls), std::end(draw_calls), 0u);
        mesh_ranges.clear();
        mesh_words.clear();
        cut_rows.clear();
        std::fill(std::begin(cut_rows_n), std::end(cut_rows_n), 0u);
        std::fill(std::begin(mesh_seen), std::end(mesh_seen), 0u);
        std::fill(std::begin(mesh_tris), std::end(mesh_tris), 0u);
        std::fill(std::begin(mesh_cascade_tris), std::end(mesh_cascade_tris), 0u);
        mesh_bb = mesh_band = 0;
        for (const BbItem& b : bb_frame)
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
                mesh_tris[list_level(r.list)] += range_tris(r, true);
            }
            else
            {
                if (slot <= kCascades)
                    mesh_cascade_tris[slot - 1] += range_tris(r, false);
            }
        plans_upload(cmd);
    }

    // A plan's groups, each pipeline bound once and its runs drawn by one indirect call over its arguments in `args`
    // (`items` the runs' items: the cut's survivors, else every item; `recs` their draw records).
    // (stat: the pass's count of calls, kPasses the lights'.)
    void draw_plan(CBackend& cmd, const DrawPlan& plan, const GpuBuffer& items, const GpuBuffer& recs, const GpuBuffer& args, u32 pass,
        const Fvector& sun, float texel, u32 stat)
    {
        const bool view = pass == 0;
        u32& calls = draw_calls[stat];
        for (const DrawGroup& g : plan.groups)
        {
            const ref_shader* s = nullptr;
            CGpuTimers::Slot slot = CGpuTimers::Count;
            u32 kind = 1;
            switch (g.sh)
            {
            case dsWood: s = &s_mesh.wood, kind = 0, slot = CGpuTimers::VegWood; break;
            case dsWoodFar: s = &s_mesh.wood_far, kind = 0, slot = CGpuTimers::VegWoodFar; break;
            case dsLeaf: s = &s_mesh.leaf, slot = CGpuTimers::VegLeaf; break;
            case dsLeafFar: s = &s_mesh.leaf_far, slot = CGpuTimers::VegLeafFar; break;
            case dsBloom: s = &s_mesh.bloom, kind = 2, slot = CGpuTimers::VegBloom; break;
            case dsWoodShadow: s = &s_mesh.wood_shadow, kind = 0; break;
            case dsLeafShadow: s = &s_mesh.leaf_shadow; break;
            case dsLeafFarShadow: s = &s_mesh.leaf_far_shadow; break;
            case dsLeafDepth: s = &s_mesh.leaf_depth; break;
            default: s = &s_mesh.leaf_far_depth; break;
            }
            if (skip_draw(kind == 0 ? mpWood : (kind == 1 ? mpLeaf : mpBloom), pass))
                continue;
            CGpuTimerScope gpu(slot == CGpuTimers::Count ? CGpuTimers::VegCut : slot, view && slot != CGpuTimers::Count);
            mesh_begin(cmd, *s, pass, sun, texel);
            cmd.set_Resource(gvk::Stage::VS, 7, kind == 1 ? mesh_lv_b.srv : mesh_v_b.srv);
            cmd.set_Resource(gvk::Stage::VS, 8, kind == 2 ? mesh_bloom_b.srv : mesh_leaf_b.srv);
            cmd.set_Resource(gvk::Stage::VS, 9, g.picked ? mesh_item_b.srv : items.srv);
            cmd.set_Resource(gvk::Stage::VS, 11, g.picked ? mesh_pick_b.srv : nullptr);
            cmd.set_Resource(gvk::Stage::VS, 10, recs.srv);
            cmd.set_CullMode(view && kind == 0 ? (g.cw ? CULL_CW : CULL_CCW) : CULL_NONE);
            // (w: the group's first record + 1 - the vertex shaders read each draw's own: r3\da_tree_mesh_vs.h.)
            cmd.set_c("da_tree_mesh", 0.f, 0.f, 0.f, std::bit_cast<float>(plan.rec0 + g.first + 1));
            cmd.set_Geometry(mesh_geom);
            HW.get_context(cmd.context_id)->IASetIndexBuffer(mesh_ib, gvk::FORMAT_R32_UINT, 0);
            cmd.RenderIndirect(args.buf, g.first * kArgWords * 4, g.count);
            ++calls;
        }
        cmd.set_CullMode(CULL_CCW);
    }
    void pick(CBackend& cmd)
    {
        if (!pick_jobs.empty() && std::exchange(pick_frame, Device.dwFrame) != Device.dwFrame)
            mesh_pick(cmd, s_mesh, {mesh_item_b, mesh_rec_b, mesh_pick_jobs_b, mesh_leaf_b, mesh_bloom_b, mesh_pick_b, mesh_args_b[0], mesh_pick_tally_b},
                u32(pick_jobs.size() / kPickJobWords));
    }
    void render(CBackend& cmd, u32 pass, const Fvector& sun, float texel) override
    {
        if (pass >= kPasses)
            return;
        if (pass < kCutSlots && cut_rows_n[pass] && cut_frame[pass] != Device.dwFrame && pass == 0)
        {
            CGpuTimerScope gpu(CGpuTimers::VegCut);
            pick(cmd);
            if (mesh_cut(cmd, s_mesh, mesh_item_b, mesh_cut_table_b, mesh_cut_items_b[0], mesh_args_b[0], 0, cut_rows_n[0]))
                cut_frame[0] = Device.dwFrame;
        }
        const bool cut = pass < kCutSlots && cut_frame[pass] == Device.dwFrame;
        draw_plan(cmd, plans[pass], cut ? mesh_cut_items_b[pass] : mesh_item_b, mesh_rec_b, mesh_args_b[pass], pass, sun, texel, pass);
        if (pass && pass <= kCascades)
            stamps_draw(cmd, pass, sun, texel);
    }
    // A sun cascade's cut by its planes, or the view's (pass 0, no planes) inside a break another pass made.
    void cut_cascade(CBackend& cmd, u32 pass, const Fvector4* planes) override
    {
        if (pass >= kCutSlots || !cut_rows_n[pass])
            return;
        CGpuTimerScope gpu(CGpuTimers::VegCut, !pass);
        if (!pass)
            pick(cmd);
        if (mesh_cut(cmd, s_mesh, mesh_item_b, mesh_cut_table_b, mesh_cut_items_b[pass], mesh_args_b[pass], cut_row0[pass],
                cut_rows_n[pass], planes, false))
            cut_frame[pass] = Device.dwFrame;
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
            light_plans.clear();
            light_args.clear();
            light_recs.clear();
            mesh_light_tris = 0;
            std::fill(std::begin(mesh_light_seen), std::end(mesh_light_seen), 0u);
            std::fill(std::begin(mesh_light_level_tris), std::end(mesh_light_level_tris), 0u);
            std::erase_if(lamp_held, [](const auto& h) { return Device.dwFrame - h.second.frame > g_tree_shadows->lamp_hold; });
        }
        light_from = u32(light_items.size());
        mesh_lights.push_back(key);
        lamp_hold = nullptr;
    }
    bool light_end() override { return mesh_lights_frame == Device.dwFrame && light_items.size() > light_from; }
    void lights_upload(CBackend& cmd) override
    {
        if (mesh_lights_frame != Device.dwFrame || light_items.size() == light_sorted)
            return;
        const u32 from = u32(light_ranges.size());
        sort_items(light_items, light_sorted, light_ranges, light_words);
        // (The new lights' plans after the ones before, each over the new runs: a light's lists are sorted in one go.)
        const u32 planned = u32(light_plans.size());
        light_plans.resize(mesh_lights.size());
        for (u32 k = planned; k < light_plans.size(); ++k)
            plan_pass(light_ranges, from, u32(light_ranges.size()), k, 1, light_plans[k], light_args, light_recs, 0, nullptr);
        light_sorted = u32(light_items.size());
        for (size_t k = from; k < light_ranges.size(); ++k)
        {
            const u32 tris = range_tris(light_ranges[k], false), level = list_level(light_ranges[k].list);
            mesh_light_tris += tris;
            mesh_light_seen[level] += light_ranges[k].count;
            mesh_light_level_tris[level] += tris;
        }
        if (!upload_items(cmd, mesh_light_b, light_words, "trees st9 light items") ||
            !upload_items(cmd, mesh_light_rec_b, light_recs, "trees st9 light draw records") ||
            !room(mesh_light_args_b, u32(light_args.size() * 4), true, false, gvk::RESOURCE_MISC_DRAWINDIRECT_ARGS, "trees st9 light draw args"))
        {
            light_ranges.clear();
            light_plans.clear();
            return;
        }
        if (!light_args.empty())
        {
            const gvk::Box box{0, 0, 0, u32(light_args.size() * 4), 1, 1};
            HW.get_context(cmd.context_id)->UpdateSubresource(mesh_light_args_b.buf, 0, &box, light_args.data(), 0, 0);
        }
    }
    void render_light(CBackend& cmd, const void* key, const Fvector& to_light, float texel) override
    {
        if (mesh_lights_frame != Device.dwFrame)
            return;
        for (u32 k = 0; k < mesh_lights.size(); ++k)
            if (mesh_lights[k] == key)
            {
                if (k < light_plans.size())
                    draw_plan(cmd, light_plans[k], mesh_light_b, mesh_light_rec_b, mesh_light_args_b, 1, to_light, texel, kPasses);
                return;
            }
    }

    // One plant in the view at distance d: its mesh's level by its height on the render (its leaves leaving by their own
    // hashes and its wood dithered away over the band), its billboard over the last 15 % before its mesh's reach and on to
    // the far plane, a bush's until it is a few pixels tall.
    void view(u32 i, float d) override
    {
        const Instance& I = instances[i];
        const float gone = I.bush ? I.tree_h * latch().px_per_m / g_bush_detail->gone_px * lod : flt_max;
        if (d >= gone)
            return;
        // The billboard's alpha rises over the band the plant dissolves in (a template the atlas has no picture of keeps
        // its mesh's last level out to the far plane).
        const float edge = mesh_reach(I), fbb = has_bb(i) ? smoothstep(edge * (1.f - g_plant_sight->fade_band), edge, d) : 0.f;
        if (fbb > 0.f)
        {
            const u32 run = frame_run();
            (run != ~0u ? bb_sink[run] : bb_frame).push_back(BbItem{d, i, I.bush ? fbb * (1.f - smoothstep(g_bush_detail->fades_from * gone, gone, d)) : fbb});
        }
        if (fbb >= 1.f)
            return;
        const float fR = 1.f - fbb;
        float morph, z;
        const u32 level = mesh_level(I, d, morph, z);
        mesh_push(0, i, level, item_word(morph, z, fR), (fR < 1.f ? kListFade : 0u) | Mesh::part_of(level, z) * kListPart);
    }

    // One plant in sun cascade c: a card where the cascade's texels cannot tell it from the mesh; else a tree c + 1 coarser
    // than its finest, a bush - smaller on the map - c; in the farthest cascade their last. The foliage depth-only
    // (leaf_depth): the sun's own breadth blurs what a leaf's edge would add, and a crown near the eye launched tens of
    // millions of pixels for it.
    void cascade(u32 c, u32 i, float share) override
    {
        const Instance& I = instances[i];
        if (stamps_on && stamp_fits(I, cascade_texel(c)))
        {
            stamp_push(1 + c, i, share);
            return;
        }
        const u32 level = c + 1 >= cols.cascades ? meshes[tmpl_mesh[I.tmpl]].levels - 1 : mesh_caster_level(I, I.bush ? c : 1 + c);
        mesh_push(1 + c, i, level, pass_word(I, level, share), kListDepth);
    }

    // ---- Shadows as cards (docs/dead-air/TREES.md) ----------------------------------------------------------------
    // A plant's shadow in a cascade as a card (r3\da_tree_stamp.vs) with a picture of the shadow: the template's mesh as the
    // farthest cascade draws it, carried along the sun onto the upright plane through its trunk that faces the sun's side,
    // from DA_STAMP_VIEWS sides (da_tree_stamps.h). One depth atlas holds them all for one height of the sun and one day of
    // the season; it is baked again whole, before the cascade's list runs, once the sun has climbed or sunk by `card_turn`
    // or the look has moved - so a card never waits for its picture. A plant takes the card where a texel of its picture is
    // at most `card_texels` of the cascade's, and only where it wears its template's look.
    // (Near the zenith a shadow is a view from above: the plane's picture would be all smear, the meshes cast.)
    struct Stamp
    {
        u32 tile{~0u}; // its first tile, ~0u none
        float stretch{1.f}; // its plants' mean width over their height, both over the model's
        float rise{}; // the tangent of the sun's height in the model's space
        StampBox box;
    };
    struct StampItem
    {
        u32 pass, rec, word; // the word: the template, from bit 16 on the share of its shadow
    };
    xr_vector<Stamp> stamps; // by template
    xr_vector<StampItem> stamp_frame, stamp_sink[kFrameSinks];
    gvk::Texture2D* stamp_tex{};
    gvk::DepthStencilView* stamp_dsv{};
    gvk::ShaderResourceView* stamp_srv{};
    u32 stamp_w{}, stamp_h{}, stamp_sets{};
    GpuBuffer stamp_rec_b, stamp_word_b, stamp_table_b, stamp_item_b;
    u32 stamp_first[kCascades]{}, stamp_n[kCascades]{};
    // The frame draws cards, their pictures are to be baked first; what they were made for.
    bool stamps_on{}, stamps_due{}, stamps_made{};
    float stamp_sun{}, stamp_day{}, stamp_thin[2]{};
    u32 stamp_bakes{};

    void stamps_create()
    {
        stamps_release();
        if (!bb_ready || instances.empty() || !da_trees_bake_available())
            return;
        stamps.assign(templates.size(), Stamp{});
        for (u32 t = 0; t < stamps.size() && stamp_sets < g_tree_shadows->cards; ++t)
            if (bb[t].placement)
                stamps[t].tile = stamp_sets++ * DA_STAMP_VIEWS;
        xr_vector<std::pair<float, u32>> width(stamps.size(), {0.f, 0u});
        for (const Instance& I : instances)
        {
            const auto column = [&I](u32 k) { return Fvector{I.row[0][k], I.row[1][k], I.row[2][k]}.magnitude(); };
            width[I.tmpl].first += std::sqrt(column(0) * column(2)) / std::max(column(1), 1e-3f);
            ++width[I.tmpl].second;
        }
        for (u32 t = 0; t < stamps.size(); ++t)
            if (width[t].second)
                stamps[t].stretch = width[t].first / float(width[t].second);
        stamp_w = DA_STAMP_ROW * DA_STAMP_W;
        stamp_h = (stamp_sets * DA_STAMP_VIEWS + DA_STAMP_ROW - 1) / DA_STAMP_ROW * DA_STAMP_H;
        gvk::Texture2DDesc desc{};
        desc.Width = stamp_w;
        desc.Height = std::max<u32>(stamp_h, DA_STAMP_H);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = gvk::FORMAT_R16_TYPELESS;
        desc.SampleDesc.Count = 1;
        desc.Usage = gvk::USAGE_DEFAULT;
        desc.BindFlags = gvk::BIND_DEPTH_STENCIL | gvk::BIND_SHADER_RESOURCE;
        gvk::DepthStencilViewDesc depth{};
        depth.Format = gvk::FORMAT_D16_UNORM;
        depth.ViewDimension = gvk::DSV_DIMENSION_TEXTURE2D;
        gvk::ShaderResourceViewDesc view{};
        view.Format = gvk::FORMAT_R16_UNORM;
        view.ViewDimension = gvk::SRV_DIMENSION_TEXTURE2D;
        view.Texture2D.MipLevels = 1;
        if (!stamp_sets || gvk::Failed(HW.pDevice->CreateTexture2D(&desc, nullptr, &stamp_tex)) ||
            gvk::Failed(HW.pDevice->CreateDepthStencilView(stamp_tex, &depth, &stamp_dsv)) ||
            gvk::Failed(HW.pDevice->CreateShaderResourceView(stamp_tex, &view, &stamp_srv)) ||
            !make_buffer(stamp_table_b, u32(stamps.size()) * 16, nullptr, false, true, 0, "trees shadow table"))
        {
            Msg("! [trees] the atlas of the plants' shadows could not be made: every cascade draws their meshes");
            stamps_release();
        }
    }

    void stamps_release()
    {
        _RELEASE(stamp_srv);
        _RELEASE(stamp_dsv);
        _RELEASE(stamp_tex);
        for (GpuBuffer* b : {&stamp_rec_b, &stamp_word_b, &stamp_table_b, &stamp_item_b})
            b->release();
        stamps.clear();
        stamp_frame.clear();
        std::fill(std::begin(stamp_n), std::end(stamp_n), 0u);
        stamp_w = stamp_h = stamp_sets = stamp_bakes = 0;
        stamps_on = stamps_due = stamps_made = false;
    }

    // The frame's decision, before its plants are picked: whether it draws cards and for what height of the sun their
    // pictures stand (the light's own way: a weather may hold it off the sun's, CLight_DB::Update).
    void stamps_frame()
    {
        stamps_on = false;
        std::fill(std::begin(stamp_n), std::end(stamp_n), 0u);
        const auto* light_of_sun = static_cast<const xray::render::light*>(RImplementation.Lights.sun._get());
        if (!stamp_srv || !light_of_sun)
            return;
        const TreeShadows& law = *g_tree_shadows;
        const float up = -light_of_sun->direction.y;
        if (up <= 0.01f || up >= law.card_zenith)
            return;
        stamps_on = true;
        const float sun = std::asin(up), day = da_season_day(), days = std::abs(day - stamp_day);
        if (stamps_made && std::abs(sun - stamp_sun) < law.card_turn && std::min(days, 365.f - days) < law.card_day &&
            std::equal(mesh_thin, mesh_thin + 2, stamp_thin))
            return;
        stamp_sun = sun;
        stamp_day = day;
        std::copy(mesh_thin, mesh_thin + 2, stamp_thin);
        stamps_made = stamps_due = true;
        for (u32 t = 0; t < stamps.size(); ++t)
        {
            Stamp& S = stamps[t];
            if (S.tile == ~0u)
                continue;
            const Mesh& M = meshes[tmpl_mesh[t]];
            float breadth = 0.f;
            for (const Fvector2& w : outlines[t])
                breadth = std::max({breadth, std::abs(w.x), std::abs(w.y)});
            S.rise = std::tan(sun) * S.stretch;
            // (A leaf grown about its middle sticks out by half its card's diagonal at most.)
            S.box = stamp_box(breadth, templates[t].lo.y, templates[t].hi.y, 0.7f * M.leaf_len * M.lv[M.levels - 1].scale, S.rise);
        }
    }

    bool stamp_fits(const Instance& I, float texel) const
    {
        const Stamp& S = stamps[I.tmpl];
        const BbCell& B = bb[I.tmpl];
        if (S.tile == ~0u || I.dead != B.dead || I.red != B.red)
            return false;
        const float across = 2.f * S.box.reach / float(DA_STAMP_W), down = (S.box.high - S.box.low) / float(DA_STAMP_H) * std::cos(stamp_sun);
        return std::max(across, down) * I.scale <= g_tree_shadows->card_texels * texel;
    }

    void stamp_push(u32 pass, u32 i, float share)
    {
        const u32 rec = frame_record(*this, i), word = instances[i].tmpl | (u32(std::lround(share * 65535.f)) << 16);
        if (const u32 run = frame_run(); run != ~0u)
            stamp_sink[run].push_back({pass, i, word});
        else if (rec != ~0u)
        {
            stamp_frame.push_back({pass, rec, word});
            ++mesh_pass_n[pass];
        }
    }

    void stamps_upload(CBackend& cmd)
    {
        if (stamp_frame.empty())
            return;
        std::stable_sort(stamp_frame.begin(), stamp_frame.end(), [](const StampItem& a, const StampItem& b) { return a.pass < b.pass; });
        xr_vector<u32> words;
        words.reserve(stamp_frame.size() * 2);
        for (u32 k = 0; k < stamp_frame.size(); ++k)
        {
            const StampItem& it = stamp_frame[k];
            if (!stamp_n[it.pass - 1]++)
                stamp_first[it.pass - 1] = k;
            words.insert(words.end(), {it.rec, it.word});
        }
        if (!upload_items(cmd, stamp_item_b, words, "trees shadow cards"))
            std::fill(std::begin(stamp_n), std::end(stamp_n), 0u);
    }

    // Every template's pictures: a draw of its wood and one of its foliage, an instance a view, its record the model's way
    // into the view's tile (the rain map's pass: nothing sways). The cascades' lists are being recorded meanwhile: what they
    // bind - the atlas, the table - was made with the level and only its content changes here.
    void stamps_bake(CBackend& cmd)
    {
        stamps_due = false;
        ++stamp_bakes;
        xr_vector<u32> recs, words, table(stamps.size() * 4, 0u);
        recs.reserve(stamp_sets * DA_STAMP_VIEWS * (kInstRec / 4));
        words.reserve(stamp_sets * DA_STAMP_VIEWS * 2);
        const auto bits = [](float v) { return std::bit_cast<u32>(v); };
        for (u32 t = 0; t < stamps.size(); ++t)
        {
            const Stamp& S = stamps[t];
            DaTreeBbTemplate look;
            if (S.tile == ~0u || !da_trees_bb_template(t, look))
                continue;
            const Mesh& M = meshes[tmpl_mesh[t]];
            const u32 word = item_word(0.f, Mesh::level_z(M.pass_level(M.levels - 1)), 1.f);
            for (u32 view = 0; view < DA_STAMP_VIEWS; ++view)
            {
                float rows[12];
                stamp_rows(S.box, S.rise, view, S.tile + view, float(stamp_w), float(stamp_h), rows);
                da_trees_rest_record(look, rows, recs);
                words.insert(words.end(), {S.tile + view, word});
            }
            const u32 row[4] = {bits(S.box.reach), bits(S.box.low), bits(S.box.high), S.tile};
            std::copy(std::begin(row), std::end(row), table.begin() + t * 4);
        }
        if (!upload_items(cmd, stamp_rec_b, recs, "trees shadow records") || !upload_items(cmd, stamp_word_b, words, "trees shadow items") ||
            !upload_items(cmd, stamp_table_b, table, "trees shadow table"))
            return;
        RImplementation.Target->u_setrt(cmd, stamp_w, stamp_h, nullptr, nullptr, nullptr, stamp_dsv);
        cmd.SetViewport({0.f, 0.f, float(stamp_w), float(stamp_h), 0.f, 1.f});
        cmd.set_Stencil(FALSE);
        cmd.ClearZB(stamp_dsv, 1.f);
        cmd.set_xform_world(Fidentity);
        cmd.set_xform_view(Fidentity);
        cmd.set_xform_project(Fidentity);
        const auto leaves = [this](u32 t) { return !bb[t].dead && (bb[t].red || leafy(templates[t].species)); };
        const auto draw = [&](const ref_shader& shader, u32 kind, auto wanted) {
            bool begun = false;
            for (u32 t = 0; t < stamps.size(); ++t)
            {
                if (stamps[t].tile == ~0u || !wanted(t))
                    continue;
                const Mesh& M = meshes[tmpl_mesh[t]];
                const u32 last = M.levels - 1;
                const MeshLevel& L = M.lv[last];
                const IndexRun run = kind ? M.leaf_run(last, 0, false) : IndexRun{L.ifirst, L.icount};
                if (!run.count)
                    continue;
                if (!std::exchange(begun, true))
                {
                    mesh_begin(cmd, shader, kRainPass, latch().sun, 0.f);
                    cmd.set_Resource(gvk::Stage::VS, 2, stamp_rec_b.srv);
                    cmd.set_Resource(gvk::Stage::VS, 7, kind ? mesh_lv_b.srv : mesh_v_b.srv);
                    cmd.set_Resource(gvk::Stage::VS, 8, mesh_leaf_b.srv);
                    cmd.set_Resource(gvk::Stage::VS, 9, stamp_word_b.srv);
                    cmd.set_CullMode(CULL_NONE);
                    cmd.set_Geometry(mesh_geom);
                    HW.get_context(cmd.context_id)->IASetIndexBuffer(mesh_ib, gvk::FORMAT_R32_UINT, 0);
                }
                M.constants(cmd, last, kind, stamps[t].tile);
                cmd.set_c("da_tree_mesh_card", L.leaf_first[0] == M.tri_first ? M.card_tri : M.card_quad, 0.f, 0.f, 0.f);
                cmd.RenderInstanced(gvk::PT_TRIANGLELIST, 0, 0, L.vcount[kind], run.first, run.count / 3, DA_STAMP_VIEWS);
            }
        };
        draw(s_mesh.wood_shadow, 0, [](u32) { return true; });
        draw(s_mesh.leaf_far_depth, 1, leaves);
    }

    void stamps_draw(CBackend& cmd, u32 pass, const Fvector& sun, float texel)
    {
        const u32 n = stamp_n[pass - 1];
        if (!n || (ps_r__dbg_trees & 512))
            return;
        mesh_begin(cmd, s_mesh.stamp, pass, sun, texel);
        cmd.set_c("da_tree_stamp", float(n), float(stamp_first[pass - 1]), 0.f, 0.f);
        cmd.set_Resource(gvk::Stage::VS, 7, stamp_item_b.srv);
        cmd.set_Resource(gvk::Stage::VS, 8, stamp_table_b.srv);
        cmd.set_Resource(gvk::Stage::PS, 5, stamp_srv);
        cmd.set_CullMode(CULL_NONE);
        cmd.set_Geometry(bb_geom);
        cards_render(cmd, n);
        cmd.set_CullMode(CULL_CCW);
    }

    // A map's foliage depth-only (kListDepth): each leaf's card, shrunk about its middle to the leaf texture's coverage of it
    // (its area kept: the crown lets the same share of light through), is drawn with no pixel shader. The sun's always; a
    // lamp's, whose shadows are sharp, where a leaf spans fewer than `leaf_texels` of the map's texels (`texel`, m).
    // `held` the plant's last choice in that map: the threshold `leaf_hold` either side of it, so a plant at the edge does
    // not flip each frame. Each lamp's holds by the light (light_begin's key), dropped once the light has cast no plant for
    // `lamp_hold` frames.
    struct LampHold
    {
        xr_vector<u8> held;
        u32 frame{};
    };
    xr_map<const void*, LampHold> lamp_held;
    xr_vector<u8>* lamp_hold{};
    u32 leaf_depth(const Instance& I, u32 level, float texel, xr_vector<u8>& last, u32 i) const
    {
        if (i >= last.size())
            return 0u;
        u8& held = last[i];
        const Mesh& M = meshes[tmpl_mesh[I.tmpl]];
        const float leaf = M.leaf_len * I.scale * M.lv[M.pass_level(level)].scale;
        const bool depth = leaf < g_tree_shadows->leaf_texels * texel * (held ? g_tree_shadows->leaf_hold.y : g_tree_shadows->leaf_hold.x);
        held = depth ? 1 : 0;
        return depth ? kListDepth : 0u;
    }

    // The rain's occlusion map: the crown from above, its mesh's last level's foliage (a bare or dead tree shelters
    // little).
    void rain(u32 i) override
    {
        const Instance& I = instances[i];
        if (I.dead || !(I.red || leafy(I.species)))
            return;
        const u32 last = meshes[tmpl_mesh[I.tmpl]].levels - 1;
        mesh_push(kRainPass, i, last, pass_word(I, last, 1.f), 0u);
    }

    // A shadowed local light: by the light's map texel at the plant - the level the view would pick for the plant as tall
    // in the map's texels, its leaves held to `lamp_leaf_texels` there where the view holds them to `leaf_px` pixels -, never
    // finer than the view would pick for a camera at the light, nor than one level coarser than a tree's finest (a
    // bush's finest).
    void light(u32 i, float px_m, const Fvector& at, float share) override
    {
        const Instance& I = instances[i];
        if (mesh_lights.empty() || mesh_lights_frame != Device.dwFrame)
            return;
        u32 level = mesh_caster_level(I, I.bush ? 0 : 1);
        if (ps_r__trees_st_lod < 0)
        {
            const float d = std::max(I.bound.P.distance_to(at), 0.5f), h = I.box.vMax.y - I.box.vMin.y;
            level = std::max({level, height_level(I, h * px_m / d * (g_tree_detail->leaf_px / g_tree_shadows->lamp_leaf_texels)), height_level(I, h * latch().px_per_m / d)});
        }
        // (A texel at the plant: its distance over the map's pixels a metre at one metre.)
        const float texel = std::max(I.bound.P.distance_to(at), 0.5f) / std::max(px_m, 1e-3f);
        // (The light's holds are made with its first plant: most lights cast none.)
        if (!lamp_hold)
        {
            LampHold& hold = lamp_held[mesh_lights.back()];
            hold.frame = Device.dwFrame;
            if (hold.held.size() != instances.size())
                hold.held.assign(instances.size(), 0);
            lamp_hold = &hold.held;
        }
        const u32 depth = leaf_depth(I, level, texel, *lamp_hold, i);
        if (const u32 rec = frame_record(*this, i); rec != ~0u)
            light_items.push_back({mesh_list(u32(mesh_lights.size() - 1), I, level, depth), rec, pass_word(I, level, share)});
    }
};

Plants& trees()
{
    static Plants P;
    return P;
}
} // namespace

namespace da_veg
{
Population& plants() { return trees(); }
} // namespace da_veg

// ======================================================================================================
// QA and the billboard bake's entry points
// ======================================================================================================
void da_trees_stats()
{
    Plants& P = trees();
    if (!P.loaded)
    {
        Msg("* [trees] off%s", P.failed ? " (failed on this level)" : "");
        da_trees_bake_stats();
        return;
    }
    const PresetColumns c = g_tree_detail->columns(P.preset);
    Msg("* [trees] preset %u: billboards from %.0f m (this frame: %.0f px), a model's leaves at %.0f %%, %u cascades; %s", P.preset,
        P.R, c.bb_px, c.st_leaves * 100.f, c.cascades, P.detached ? "standing" : "the stock trees and bushes stand (r__trees 0)");
    u32 per_species[kSpecies]{}, dead = 0, red = 0, saplings = 0, growing = 0, bushes = 0;
    for (const Instance& I : P.instances)
    {
        ++per_species[I.species];
        bushes += I.bush ? 1u : 0u;
        dead += I.dead ? 1u : 0u;
        red += I.red ? 1u : 0u;
        saplings += I.youth >= 1.f ? 1u : 0u;
        growing += I.youth > 0.f && I.youth < 1.f ? 1u : 0u;
    }
    Msg("* [trees] %u trees and %u bushes on %u placements, %u templates; this frame %u billboards, %u records, %u axes of bushes bent",
        u32(P.instances.size()) - bushes, bushes, u32(P.placements.size()), u32(P.templates.size()), P.bb_drawn, frame_records(), frame_bends());
    for (u32 s = 0; s < kSpecies; ++s)
        if (per_species[s])
            Msg("* [trees]   %-10s %5u %s", g_data.species[s].name.c_str(), per_species[s], s < kShrubSpecies ? "bushes" : "trees");
    Msg("* [trees]   %u standing dead, %u Red Forest pines with their red needles, %u saplings, %u growing up (youth 0..1)", dead,
        red, saplings, growing);
    string512 per;
    per[0] = 0;
    for (u32 l = 0; l < kStLevels; ++l)
        if (P.mesh_seen[l])
        {
            string64 one;
            xr_sprintf(one, "%sL%u %u trees %u triangles", per[0] ? ", " : "", l, P.mesh_seen[l], P.mesh_tris[l]);
            xr_strcat(per, one);
        }
    Msg("* [trees]   SpeedTree models: %u meshes; this frame's view %s (r__trees_st_lod %d, r__trees_st_far %d); %u as their "
        "billboards, %u in the band; instances: view %u, cascades %u / %u / %u, rain %u, lights %u; triangles: cascades %u / %u / %u, "
        "lights %u; the view's cut %s (%u runs)",
        u32(P.meshes.size()), per[0] ? per : "none", ps_r__trees_st_lod, ps_r__trees_st_far, P.mesh_bb, P.mesh_band, P.mesh_pass_n[0],
        P.mesh_pass_n[1], P.mesh_pass_n[2], P.mesh_pass_n[3], P.mesh_pass_n[kRainPass], u32(P.light_items.size()), P.mesh_cascade_tris[0],
        P.mesh_cascade_tris[1], P.mesh_cascade_tris[2], P.mesh_light_tris, P.cut_rows_n[0] ? "on" : "off", P.cut_rows_n[0]);
    u32 lamp_items = 0, lamp_depth = 0;
    for (const auto& r : P.light_ranges)
        if (!(r.list & P.kListBare))
        {
            lamp_items += r.count;
            lamp_depth += r.list & P.kListDepth ? r.count : 0u;
        }
    Msg("* [trees]   draws (indirect calls a frame): view %u, cascades %u / %u / %u, rain %u, lights %u; the lamps' foliage "
        "depth-only (a leaf under %.1f texels): %u of %u",
        P.last_calls[0], P.last_calls[1], P.last_calls[2], P.last_calls[3], P.last_calls[kRainPass], P.last_calls[kPasses],
        g_tree_shadows->leaf_texels, lamp_depth, lamp_items);
    string512 lamps;
    lamps[0] = 0;
    for (u32 l = 0; l < kStLevels; ++l)
        if (P.mesh_light_seen[l])
        {
            string64 one;
            xr_sprintf(one, "%sL%u %u plants %u triangles", lamps[0] ? ", " : "", l, P.mesh_light_seen[l], P.mesh_light_level_tris[l]);
            xr_strcat(lamps, one);
        }
    Msg("* [trees]   the lights' maps: %s; the cascades' cut by their side planes %s", lamps[0] ? lamps : "none",
        Device.dwFrame - P.cut_frame[1] <= 1 || Device.dwFrame - P.cut_frame[2] <= 1 || Device.dwFrame - P.cut_frame[3] <= 1 ? "on" : "off");
    Msg("* [trees]   shadows as cards: cascades %u / %u / %u; %u templates' pictures, %ux%u atlas, baked %u times, "
        "the sun at %.1f degrees",
        P.stamp_n[0], P.stamp_n[1], P.stamp_n[2], P.stamp_sets, P.stamp_w, P.stamp_h, P.stamp_bakes, rad2deg(P.stamp_sun));
    Msg("* [trees]   %u shadowed local lights cast the plants this frame (%u offered, %u within %.0f m), %u sun cascades asked before "
        "their frame was built",
        lights_cast(), lights_offered(), lights_near(), g_plant_sight->lamp_reach, stale_passes());
    da_trees_bake_stats();
}

void da_trees_probe(pcstr args)
{
    Plants& P = trees();
    if (!P.loaded)
    {
        Msg("* [trees] probe: off");
        return;
    }
    // (`templates`: every template's species, model and height, how many plants wear it and where the one of them that
    // stands the most alone is.)
    if (args && strstr(args, "templates"))
    {
        xr_vector<u32> wearers(P.templates.size(), 0), alone(P.templates.size(), ~0u);
        xr_vector<float> room(P.templates.size(), -1.f);
        for (u32 i = 0; i < P.instances.size(); ++i)
        {
            const Instance& I = P.instances[i];
            ++wearers[I.tmpl];
            float gap = flt_max;
            for (u32 j = 0; j < P.instances.size(); ++j)
                if (j != i)
                    gap = std::min(gap, I.bound.P.distance_to_sqr(P.instances[j].bound.P));
            if (gap > room[I.tmpl])
            {
                room[I.tmpl] = gap;
                alone[I.tmpl] = i;
            }
        }
        for (u32 t = 0; t < P.templates.size(); ++t)
        {
            const Template& T = P.templates[t];
            Msg("* [trees] template %2u: %-12s %s, %.1f m tall, %.1f m wide, %u plants (one at %.1f %.1f %.1f)", t,
                g_data.species[T.species].name.c_str(),
                P.meshes[P.tmpl_mesh[t]].name.c_str(), T.height, T.width, wearers[t],
                alone[t] != ~0u ? P.instances[alone[t]].bound.P.x : 0.f,
                alone[t] != ~0u ? P.instances[alone[t]].box.vMin.y : 0.f, alone[t] != ~0u ? P.instances[alone[t]].bound.P.z : 0.f);
        }
        return;
    }
    const Fvector cam = Device.vCameraPosition, dir = Device.vCameraDirection;
    // (`ray`: the trees whose bounds the view's ray passes through, nearest first.)
    const bool ray = args && strstr(args, "ray");
    // (`lowered`: the trees that went the deepest into the ground.)
    const bool lowered = args && strstr(args, "lowered");
    // (`bushes`: the bushes alone; `trees`: the trees.)
    const bool bushes = args && strstr(args, "bushes"), trees_only = args && strstr(args, "trees");
    xr_vector<std::pair<float, u32>> closest;
    for (u32 i = 0; i < P.instances.size(); ++i)
    {
        if (P.instances[i].bush ? trees_only : bushes)
            continue;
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
        closest.emplace_back(lowered ? -P.placements[P.instances[i].placement].sunk : d, i);
    }
    const size_t n = std::min<size_t>(closest.size(), 10);
    std::partial_sort(closest.begin(), closest.begin() + n, closest.end());
    for (size_t k = 0; k < n; ++k)
    {
        const Instance& I = P.instances[closest[k].second];
        const float d = std::max(I.bound.P.distance_to(cam) - 0.5f * I.bound.R, 0.f);
        float morph, z;
        const u32 level = P.mesh_level(I, d, morph, z);
        string32 at;
        if (d >= P.mesh_reach(I) && P.has_bb(closest[k].second))
            xr_strcpy(at, "billboard");
        else
            xr_sprintf(at, "level %u (morph %.2f)", level, morph);
        if (I.bush)
        {
            Msg("* [trees] probe %2u: bush %-10s at %5.1f m (%6.1f %5.1f %6.1f), %.1f m tall, lowered %.2f m, template %u (%s), %s, its bends %.1f levels deep%s",
                u32(k), g_data.species[I.species].name.c_str(), d, I.bound.P.x, I.box.vMin.y, I.bound.P.z, I.tree_h, P.placements[I.placement].sunk,
                I.tmpl, P.meshes[P.tmpl_mesh[I.tmpl]].name.c_str(), at, P.bend_detail(closest[k].second, d), I.dead ? ", dead" : "");
            continue;
        }
        Msg("* [trees] probe %2u: kind %016llx %-10s at %5.1f m (%6.1f %5.1f %6.1f), %.1f m tall, lowered %.2f m, youth %.2f, template %u (%s), %s%s%s",
            u32(k), (unsigned long long)P.placements[I.placement].kind, g_data.species[I.species].name.c_str(), d, I.bound.P.x, I.box.vMin.y,
            I.bound.P.z, I.tree_h, P.placements[I.placement].sunk, I.youth, I.tmpl, P.meshes[P.tmpl_mesh[I.tmpl]].name.c_str(), at, I.dead ? ", dead" : "",
            I.red ? ", red needles" : "");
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
        if (g_pWorld && I.tmpl < P.hulls.size() && P.hulls[I.tmpl].chains.size() >= 2)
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
                if (g_pWorld->ObjectSpace.RayPick(from, dir, rad + 4.f, collide::rqtStatic, R, nullptr) && R.element >= 0)
                {
                    const CDB::TRI& t = g_pWorld->ObjectSpace.GetStaticTris()[R.element];
                    const SGameMtl* m = GMLib.GetMaterialByIdx(u16(t.face.material));
                    xr_sprintf(one, " %.2f (%s)", R.range, m ? m->m_Name.c_str() : "?");
                }
                else
                    xr_strcpy(one, " miss");
                xr_strcat(hits, one);
            }
            Msg("* [trees] probe %2u: collision at %.1f m, bark radius %.2f m, rays from 2 m:%s", u32(k), c.y - y0, rad, hits);
        }
        if (ray)
            Msg("* [trees] probe %2u: scale %.2f, foliage z %.3f, R %.0f m", u32(k), I.scale, z, P.R);
    }
}

void da_trees_pin_species(pcstr name)
{
    Plants& P = trees();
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

void da_shrubs_pin_species(pcstr name)
{
    Plants& P = trees();
    const pcstr arg = name ? skip_space(name) : "";
    const bool on = *arg && xr_stricmp(arg, "off") && xr_stricmp(arg, "0") && xr_strlen(arg) < sizeof(P.bush_pin);
    xr_strcpy(P.bush_pin, on ? arg : "");
    Msg("* [shrubs] species pin: %s (from the next level load)", on ? arg : "off (the data decides)");
}

void da_trees_pin_kind(pcstr key)
{
    Plants& P = trees();
    const pcstr arg = key ? skip_space(key) : "";
    P.kind_pin = *arg && xr_stricmp(arg, "off") && xr_stricmp(arg, "0") ? u64(strtoull(arg, nullptr, 16)) : 0;
    if (P.kind_pin)
        Msg("* [trees] kind pin: only kind %016llx is upgraded (from the next level load)", (unsigned long long)P.kind_pin);
    else
        Msg("* [trees] kind pin: off (from the next level load)");
}

bool da_trees_bb_atlas(DaTreeBbAtlas& out)
{
    const Plants& P = trees();
    if (!P.bb_ready)
        return false;
    out.albedo = kBbAlbedo;
    out.normal = kBbNormal;
    out.material = kBbMaterial;
    out.width = P.bb_w;
    out.height = P.bb_h;
    out.cell = P.bb_cell;
    out.templates = u32(P.templates.size());
    out.gutter = P.bb_cell / 16;
    out.mips = P.bb_d && P.bb_d->pSurface ? P.bb_mips() : 1u;
    out.R = P.R;
    return true;
}

bool da_trees_bb_template(u32 tmpl, DaTreeBbTemplate& out)
{
    const Plants& P = trees();
    if (tmpl >= P.bb.size() || !P.bb[tmpl].placement)
        return false;
    const BbCell& B = P.bb[tmpl];
    out.tmpl = tmpl;
    out.species = P.templates[tmpl].species;
    for (u32 f = 0; f < 8; ++f)
    {
        out.view[f].rect = B.view[f].rect;
        for (u32 k = 0; k < 4; ++k)
        {
            out.view[f].corner[k] = B.view[f].corner[k];
            out.view[f].uv[k] = B.view[f].uv[k];
        }
        out.view[f].normal = B.view[f].normal;
    }
    out.dirty = B.dirty;
    out.filled = B.filled;
    out.youth = B.youth;
    out.hemi = B.hemi;
    out.dead = B.dead;
    out.red = B.red;
    out.bush = B.bush;
    return true;
}

bool da_trees_bb_mesh_draw(CBackend& cmd, const DaTreeBbTemplate& tb, u32 row, u32 part)
{
    Plants& P = trees();
    const bool leaf = part == 1;
    if (tb.tmpl >= P.tmpl_mesh.size() || !P.mesh_geom ||
        (leaf && (tb.dead || !(tb.red || leafy(tb.species)))))
        return false;
    // (The billboard's foliage is every leaf: the bake's items stand at z 0.)
    const Plants::Mesh& M = P.meshes[P.tmpl_mesh[tb.tmpl]];
    if (part == 2)
    {
        const Plants::IndexRun sites = tb.dead ? Plants::IndexRun{0, 0} : M.bloom_sites();
        if (!sites.count || !P.mesh_bloom_b.srv)
            return false;
        cmd.set_Resource(gvk::Stage::VS, 8, P.mesh_bloom_b.srv);
        M.bloom_constants(cmd, row);
        cmd.set_Geometry(P.mesh_geom);
        HW.get_context(cmd.context_id)->IASetIndexBuffer(P.mesh_ib, gvk::FORMAT_R32_UINT, 0);
        cmd.RenderInstanced(gvk::PT_TRIANGLELIST, 0, 0, (sites.first + sites.count) * 4, P.bloom_first + sites.first * 6, sites.count * 2, 1);
        return true;
    }
    const u32 level = leaf ? 0u : M.bb_level(), kind = leaf ? 1u : 0u;
    const Plants::MeshLevel& lv = M.lv[level];
    const Plants::IndexRun ir = leaf ? M.leaf_run(0, 0, true) : Plants::IndexRun{lv.ifirst, lv.icount};
    if (!ir.count)
        return false;
    cmd.set_Resource(gvk::Stage::VS, 7, leaf ? P.mesh_lv_b.srv : P.mesh_v_b.srv);
    cmd.set_Resource(gvk::Stage::VS, 8, P.mesh_leaf_b.srv);
    M.constants(cmd, level, kind, row);
    cmd.set_Geometry(P.mesh_geom);
    HW.get_context(cmd.context_id)->IASetIndexBuffer(P.mesh_ib, gvk::FORMAT_R32_UINT, 0);
    cmd.RenderInstanced(gvk::PT_TRIANGLELIST, 0, 0, lv.vcount[kind], ir.first, ir.count / 3, 1);
    return true;
}

void da_trees_rest_record(const DaTreeBbTemplate& tb, const float (&rows)[12], xr_vector<u32>& recs)
{
    u32 rec[kInstRec / 4]{};
    memcpy(rec, rows, sizeof(rows));
    const u32 flags = (tb.dead ? kInstDead : 0u) | (tb.bush ? 0u : kInstTree) | (tb.red ? kInstRed : 0u);
    // (A young tree's spring lead is a roll of its youth's share, Plants::grow: the mean of it.)
    const Fvector2& lead = g_tree_choice->young_spring;
    rec[12] = (tb.species & 0xFFu) | (flags << 8) | (u8f(tb.youth * (lead.x + 0.5f * lead.y)) << 24);
    rec[14] = u8f(1.f) | (u8f(1.f) << 8);
    rec[15] = f16(1.f) | (0x5bd1u << 16);
    rec[16] = rec[18] = h2(1.f, 0.f);
    rec[22] = h2(trees().templates[tb.tmpl].height, 0.f);
    rec[23] = u8f(tb.youth) << 24;
    // (No bends: a baked plant stands at rest.)
    rec[24] = ~0u;
    recs.insert(recs.end(), std::begin(rec), std::end(rec));
}

bool da_trees_stamps_due() { return trees().stamps_due && !trees().stamp_frame.empty(); }
void da_trees_stamps_bake(CBackend& cmd) { trees().stamps_bake(cmd); }
void da_trees_stamps_stale() { trees().stamps_made = false; }

void da_trees_bb_mark(u32 tmpl, bool dirty)
{
    Plants& P = trees();
    if (tmpl >= P.bb.size())
        return;
    BbCell& B = P.bb[tmpl];
    B.dirty = dirty;
    // (Cleared by the bake: its cells hold its picture now.)
    B.filled = B.filled || !dirty;
}
} // namespace xray::render

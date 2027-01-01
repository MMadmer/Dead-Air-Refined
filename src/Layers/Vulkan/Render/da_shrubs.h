// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The bushes' data (docs/dead-air/SHRUBS.md). The level's stock bushes are places: where one stands, a bush of a real
// ChEZ species grows instead - picked by the plants of the level's real place, the plant community of the spot and the
// stock model's class and size. The bushes themselves are SpeedTree models of the level's plants (da_trees.cpp), drawn
// as the trees are and bent axis by axis by the wind and by what brushes through them (r3\da_tree_mesh_bend.h).
#pragma once

#include "da_veg_internal.h"
#include "xrCore/Tuning.h"

namespace xray::render
{
namespace da_veg
{
// configs\engine\bushes.ltx
struct Bushes
{
    std::array<float, 4> max_top; // by the stock classes, the first after none
    float min_scale, spacing, dry_dead;
    Fvector2 grows, width;
    float vertex_light, stock_hemi;

    void Read(const Tuning::Section& in)
    {
        in(max_top, "max_top");
        in(min_scale, "min_scale");
        in(spacing, "spacing", 0.1f);
        in(dry_dead, "dry_dead");
        in(grows, "grows", 0.01f, 100.f);
        in(width, "width", 0.01f, 100.f);
        in(vertex_light, "vertex_light");
        in(stock_hemi, "stock_hemi");
    }
};
inline const Tuning::Table<Bushes> g_bushes{"engine_bushes"};

// Where a bush stands instead of a stock one: its stock FLOD (a group's or a thicket's gives several bushes), its root on
// the ground, its height and breadth (m), the static light of the spot, its species' row (-1: the stock bush stays).
struct BushSite
{
    u32 candidate{}; // the FLOD in the census
    FHierrarhyVisual* parent{};
    CRenderVisual* flod{};
    Fvector root{};
    float height{}, width{};
    float hemi{1.f}, sun{1.f};
    s32 species{-1};
    bool dead{}, dry{}, red{};
    u8 cls{};
};

// The species, communities and stock kinds of dead_air_x64_shrubs.ltx: the species' rows (kShrubSpecies of them) and the
// SpeedTree models each wears (`st_models`, files of meshes\da\shrubs) go to the caller's arrays, which stay put until
// shrubs_drop. False: no such file.
bool shrubs_read(Species* species, xr_vector<shared_str>* models);
void shrubs_drop();
// The bushes of the level with their species; a species' name pins them all (QA; null or empty: the data decides).
void shrubs_sites(xr_vector<BushSite>& out, pcstr pinned);

// The static lighting the stock tree shader gives a vertex at mid height.
struct StockLight
{
    float hemi, sun;
};
StockLight stock_light(const FTreeVisual& part);
} // namespace da_veg
} // namespace xray::render

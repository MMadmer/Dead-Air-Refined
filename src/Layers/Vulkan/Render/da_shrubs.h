// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The bushes' data (docs/dead-air/SHRUBS.md). The level's stock bushes are places: where one stands, a bush of a real
// ChEZ species grows instead - picked by the plants of the level's real place, the plant community of the spot and the
// stock model's class and size. The bushes themselves are SpeedTree models of the level's plants (da_trees.cpp), drawn
// as the trees are and bent axis by axis by the wind and by what brushes through them (r3\da_tree_mesh_bend.h).
#pragma once

#include "da_veg_internal.h"

namespace xray::render::RENDER_NAMESPACE
{
namespace da_veg
{
// Where a bush stands instead of a stock one: its stock FLOD (a group's or a thicket's gives several bushes), its root on
// the ground, its height and breadth (m), the static light of the spot, its species' row (-1: the stock bush stays).
struct BushSite
{
    u32 candidate{}; // the FLOD in the census
    FHierrarhyVisual* parent{};
    dxRender_Visual* flod{};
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
} // namespace da_veg
} // namespace xray::render::RENDER_NAMESPACE

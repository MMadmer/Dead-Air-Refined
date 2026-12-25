// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Reed beds (docs/dead-air/GRASS.md, reed beds). The level's stock reed and sedge models are placements: where one
// stands, the blade grass grows the reed bed's own species (common reed, cattail, reed canary grass, sedges) through
// the year, rooted on the bed under the water (da_grass_set_reed_beds). Past the blades' radius the stock model's
// billboard stands for the bed, its cells drawn for the day by the bake (da_trees_bake.cpp).
#pragma once

namespace xray::render
{
struct R_dsgraph_structure;

// A level's load after the plants' steps (their census of the stock models) and before the bake: the
// stock reed models leave their hierarchies and the blades grow their beds. level_Unload before the
// vegetation core's: they come back.
void da_reeds_level_load();
void da_reeds_level_unload();
// Top of CRender::Calculate, before any view walks the graph: a changed r__reeds (QA) takes the stock models out of
// their hierarchies or puts them back (the ray tracing scene rebuilt).
void da_reeds_apply_switch();
// CRender::Calculate, main thread, right after the main view's graph is built: the billboards of the replaced models
// past the blades' radius into its LOD list, fading in over the last part of it as the blades fade out.
void da_reeds_frame(R_dsgraph_structure& dsgraph);
// The beds for the ray tracing scene (da_rt_scene.cpp): clumps of the blades that grow there, 20 bytes a vertex -
// position, octahedral normal, what blade it is of (r3\rt\rt_geometry.hlsli rt_vertex) - and 32-bit indices, each
// model's from its first vertex on; the grass's tables, which colour them.
struct DaReedRays
{
    struct Model
    {
        u32 vertex{}, vertices{}, index{}, indices{};
    };
    struct Clump
    {
        Fmatrix world;
        u32 model{};
        float foot{}, sky{}; // the ground under it (world), the open share of the sky there
    };
    gvk::Buffer *vertices{}, *indices{}, *tables{};
    xr_vector<Model> models;
    xr_vector<Clump> clumps;
};
// False while no beds stand.
bool da_reeds_rays(DaReedRays& out);
} // namespace xray::render

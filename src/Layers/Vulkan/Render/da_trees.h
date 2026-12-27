// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The level's plants (docs/dead-air/TREES.md, SHRUBS.md). A stock level tree of a kind the data knows (its FLOD of tree
// parts, keyed by its content) stands where it stood, its exact placement kept, replaced by a SpeedTree model of a real
// ChEZ species (gamedata/meshes/da/trees/*.st9) fitted to its height: real leaves following the species' year day by day,
// a collision of its own. A stock bush gives way to bushes of real species the same way (gamedata/meshes/da/shrubs/*.st9,
// da_shrubs.h), each bending axis by axis. Far out a plant is its own billboard's eight views from the module's atlas. They
// are the population of the vegetation core (da_veg.h: the hooks of every pass, da_trees.cpp: the population).
#pragma once

namespace xray::render
{
class CBackend;
namespace da_veg
{
struct GpuBuffer;
}

// r__trees_stats (QA): the preset, the trees, bushes and templates, this frame's meshes per level and pass, the
// billboards, the plants per species.
void da_trees_stats();
// r__trees_species_pin <name|off> (QA): every tree grows that species (from the next level load).
void da_trees_pin_species(pcstr name);
// r__shrubs_species_pin <name|all|off> (QA): every bush grows that species, or every species in turn (from the next level load).
void da_shrubs_pin_species(pcstr name);
// r__trees_kind_pin <kind key|off> (QA): only the trees of that stock kind are upgraded, the others stand stock (from the
// next level load).
void da_trees_pin_kind(pcstr key);
// r__trees_probe [ray|lowered|templates] [bushes|trees] (QA): the plants nearest the camera - kind, species, distance, template, level,
// youth, how deep the tree went into the ground -, or with `ray` the ones the view's ray passes through, with `lowered`
// the ones that went the deepest; with `templates` every template.
void da_trees_probe(pcstr args);

// ---- The billboard bake's entry points (da_trees_bake.cpp) ----------------------------------------------------------
// The module's billboard atlas pair: render targets by these names (A8R8G8B8; albedo + alpha, and the normal in rgb with
// the hemisphere light in alpha, as the stock level_lods and level_lods_nm), `cell` pixels a view, eight views a cell
// set in one row - a set a template -, a view's uv inset by `gutter` pixels on every side of its cell; `mips` levels (1
// without the bake); this frame's billboard distance R (m). `material`: the name the trees' billboard shader (da_tree_lod.ps) samples the bake's foliage atlas by.
struct DaTreeBbAtlas
{
    pcstr albedo{}, normal{}, material{};
    u32 width{}, height{}, cell{};
    u32 templates{};
    u32 gutter{}, mips{};
    float R{};
};
// One view of a template's billboard: its rect in the atlas (uv edges u0 v0 u1 v1, the cell's gutter round it), its quad
// in the template's model space (the stock vertex order), each corner's uv in the atlas and the view's direction.
struct DaTreeBbView
{
    Fvector4 rect{};
    Fvector corner[4]{};
    Fvector2 uv[4]{};
    Fvector normal{};
};
// A template's billboard: the template and its species row (the vegetation tables'), its eight views, whether its cells are
// to be baked (set at load; the bake clears it) and hold a picture; the look the bake gives it - its trees' mean youth, its
// species' dead look, the Red Forest's red needles - and the mean over its trees of their records' hemisphere light over
// their billboards' vertex light.
struct DaTreeBbTemplate
{
    u32 tmpl{};
    u32 species{};
    DaTreeBbView view[8]{};
    bool dirty{}, filled{};
    float youth{}, hemi{1.f};
    bool dead{}, red{}, bush{};
};
// The atlas of this level's trees (false: no trees or no atlas); a template's billboard (false: none, e.g. past the
// atlas's room); its dirty flag set or cleared (cleared: its cells hold its picture).
bool da_trees_bb_atlas(DaTreeBbAtlas& out);
bool da_trees_bb_template(u32 tmpl, DaTreeBbTemplate& out);
void da_trees_bb_mark(u32 tmpl, bool dirty);
// A cell set's model: its billboard's level - the coarsest that still has every limb
// - drawn under the element the bake set (`part`: 0 the wood, 1 the foliage, 2 what it bears on the day), the instance record of row `row` through
// the item of the same row in vertex slot 9 (the bake's); the mesh's buffers in vertex slots 7 and 8. False: nothing
// drawn (a bare look's foliage, a level without it).
bool da_trees_bb_mesh_draw(CBackend& cmd, const DaTreeBbTemplate& tb, u32 row, u32 part);
// An instance record (r3\da_shrub_common.h shrub_inst) of a template at rest in its billboard's look, after the records in
// `recs`: the three rows of its transform, no wind and no bend, its hemisphere light and sun 1.
void da_trees_rest_record(const DaTreeBbTemplate& tb, const float (&rows)[12], xr_vector<u32>& recs);
// The pictures of the plants' shadows (docs/dead-air/TREES.md "Shadows as cards"): whether this frame's cascades wait for
// them, their bake on the immediate context before the cascades' lists run, and all of them out of date.
bool da_trees_stamps_due();
void da_trees_stamps_bake(CBackend& cmd);
void da_trees_stamps_stale();
} // namespace xray::render

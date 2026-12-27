// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include <initializer_list>
#include <span>

namespace xray::render
{
class CBackend;
class CResourceManager;
class light_Package;
namespace light_grid
{
struct Light;
}

// The world light grid (docs/dead-air/LIGHT_VOLUMES.md, section 8; shaders r3\da_light_grid.h): the lamps round the camera
// as one buffer of records, the strongest first, and two nested levels of cells round it, each cell a mask of the lamps
// that reach it. What lights a point of the world and is no G-buffer pixel takes its lamps from here: the particles, the
// rain, the glass and the water, and the hits of the traced rays.
struct DaLightGridFrame
{
    u32 count = 0; // lamps
    u32 air = 0; // of them, the seen ones that light the air (da_air_lamps.h)
    bool changed = false; // one of those is not as it was the frame before
    Fvector4 inner{}, outer{}; // the levels: the first corner, 1 / the cell's size
};
// This frame's grid; without one, levels that hold no point.
const DaLightGridFrame& da_light_grid_frame();
// Its lamps, as the shaders have them.
std::span<const light_grid::Light> da_light_grid_records();

// Gathers the lamps from the spatial database and bins them (immediate context, before the frame's lamps are lit).
// `seen`: what the main view lights.
void da_light_grid_build(CBackend& cmd_list, const light_Package& seen);
// The records and the masks for a pass that binds by slots; null while there are none.
gvk::ShaderResourceView* da_light_grid_lights();
gvk::ShaderResourceView* da_light_grid_cells();

void da_light_grid_register(CResourceManager& resources);
// A level load, a new render target: the buffers and the shader go, made again at the next build.
void da_light_grid_reset();
} // namespace xray::render

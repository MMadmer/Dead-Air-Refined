// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "da_ground_wet.h"
#include "ResourceManager.h"
#include "da_snow_gpu.h"
#include "xrEngine/env/EnvironmentFrame.h"

namespace xray::render
{
namespace
{
constexpr gvk::Format k_wet_format = gvk::FORMAT_R8G8B8A8_UNORM, k_map_format = gvk::FORMAT_R16_UNORM;

struct Shown
{
    da_snow_gpu::Texture wet, map;
    // What the textures hold: neither is written again once it is published, so another one is another object.
    xr_shared_ptr<const env::GroundCells> cells;
    xr_shared_ptr<const env::RainMap> rain;
    GroundShown shown;
};
Shown ground;

env::GroundWet by_preset(const env::GroundWet& wet)
{
    return ps_r__puddles ? wet : env::GroundWet{0.f, 0.f, 0.f, wet.rain};
}

// Whether the texture holds the cells.
bool upload_cells(gvk::Context* ctx, const env::GroundWetFrame& wet)
{
    if (ground.cells == wet.cells)
        return ground.wet.live();
    const u32 width = u32(wet.plan.width), depth = u32(wet.plan.depth);
    if ((ground.wet.width != width || ground.wet.height != depth) && !ground.wet.create(da_ground_wet_rt, width, depth, k_wet_format, false))
        ground.wet.placeholder(da_ground_wet_rt, k_wet_format);
    ground.cells = wet.cells;
    if (!ground.wet.live())
        return false;
    ctx->UpdateSubresource(ground.wet.surface, 0, nullptr, wet.cells->data(), width * u32(sizeof(u32)), 0);
    return true;
}

bool upload_map(gvk::Context* ctx, const xr_shared_ptr<const env::RainMap>& map)
{
    constexpr u32 side = env::RainMap::side;
    if (ground.rain == map)
        return ground.map.live();
    if (!ground.map.live() && !ground.map.create(da_rain_map_rt, side, side, k_map_format, false))
        ground.map.placeholder(da_rain_map_rt, k_map_format);
    ground.rain = map;
    if (!ground.map.live())
        return false;
    ctx->UpdateSubresource(ground.map.surface, 0, nullptr, map->cells.data(), side * u32(sizeof(u16)), 0);
    return true;
}
} // namespace

const GroundShown& da_ground_shown() { return ground.shown; }

env::GroundWet da_ground_wet_at(const Fvector& place) { return by_preset(env::frame().wet.At(place)); }

void da_ground_wet_level_load()
{
    ground.cells.reset();
    ground.rain.reset();
    ground.shown = {};
    ground.wet.placeholder(da_ground_wet_rt, k_wet_format);
    ground.map.placeholder(da_rain_map_rt, k_map_format);
}

void da_ground_wet_run(CBackend& cmd)
{
    const env::EnvironmentFrame& frame = env::frame();
    const env::GroundWetFrame& wet = frame.wet;
    gvk::Context* ctx = HW.get_context(cmd.context_id);

    GroundShown shown;
    shown.eye = da_ground_wet_at(Device.vCameraPosition);
    shown.most = by_preset(wet.most);
    if (ps_r__puddles && wet.cells && upload_cells(ctx, wet))
    {
        const env::GroundPlan& plan = wet.plan;
        shown.grid.set(plan.corner.x, plan.corner.y, 1.f / (float(plan.width) * plan.cell), 1.f / (float(plan.depth) * plan.cell));
    }
    shown.gaps = frame.rain.HasGaps() && wet.rain_map && upload_map(ctx, wet.rain_map);
    ground.shown = shown;

    // The hits of bullets go by the puddles that are drawn (env::WaterFrame::PuddleAt).
    env::feedback().puddle_size.store(ps_r__puddles ? ps_r__puddles_size : 0.f, std::memory_order_relaxed);
}

void da_ground_wet_destroy()
{
    ground.wet.destroy();
    ground.map.destroy();
    ground = {};
}
} // namespace xray::render

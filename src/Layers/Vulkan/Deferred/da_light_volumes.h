// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

namespace xray::render
{
class CBackend;
class light;

// The local lamps drawn as instanced volumes (docs/dead-air/LIGHT_VOLUMES.md, shaders r3\da_light_volumes.h). The stock
// accumulation drew every lamp's volume three times - two stencil passes and the lighting - each with its own pipeline:
// three hundred draws for a hundred lamps, the cost a Vulkan driver charges most for. Here an atlas
// batch's lamps are records in one buffer and its spots, point lamp faces and points are three instanced draws of the
// stock volume meshes, each lamp shaded by the one shader exactly as the stock ones did. A pixel pays for the lamps
// whose volumes cover it and nothing else.

// The records of one draw for the froxels of the air (r3\da_froxel_lamps.cs): `count` from `first`, none where no lamp of
// them lights the air, and the part of the view the ones that do reach: the depth and the slopes x / z and y / z.
struct DaLvAir
{
    u32 first = 0, count = 0;
    float z0 = 0.f, z1 = 0.f;
    float x0 = 0.f, x1 = 0.f, y0 = 0.f, y1 = 0.f;
};

// The batch's shadowed lamps whose maps were drawn (the others had no casters and light nothing, as before) and, with
// the last batch or alone, the visible unshadowed lamps: their lighting into the accumulator (bound by
// phase_accumulator). The spots among them have their shadow transforms (compute_xf_spot).
DaLvAir da_lv_draw(CBackend& cmd_list, const xr_vector<light*>& shadowed, const xr_vector<light*>* unshadowed);
// The last draw's records and projectors for a compute pass (r3\da_lv_lamp.h), bound before its dispatch and unbound after,
// and the constants of it, set with the pass's own.
void da_lv_bind_compute(CBackend& cmd_list, bool bound);
void da_lv_set_axes(CBackend& cmd_list);
// A level load, a new render target: the buffer and the shaders go, made again at the next draw.
void da_lv_reset();
} // namespace xray::render

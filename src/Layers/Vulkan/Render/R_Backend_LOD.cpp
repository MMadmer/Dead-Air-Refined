#include "stdafx.h"
#include "R_Backend_LOD.h"
#include "Layers/Vulkan/Render/da_temporal.h"

namespace xray::render
{
namespace
{
// configs\engine\subdivision.ltx.
struct Subdivision
{
    float steps, most;

    void Read(const Tuning::Section& in)
    {
        in(steps, "steps");
        in(most, "most", 1.f, 64.f);
    }
};
const Tuning::Table<Subdivision> g_subdivision{"engine_subdivision"};
} // namespace

R_LOD::R_LOD(CBackend& cmd_list_in) : cmd_list(cmd_list_in)
{
    unmap();
}

float R_LOD::parts(float lod)
{
    return clampr<float>(ceil(lod * lod * lod * lod * lod * g_subdivision->steps), 1.f, g_subdivision->most);
}

void R_LOD::set_LOD(R_constant* C)
{
    c_LOD = C;
    if (c_LOD)
        cmd_list.set_c(c_LOD, g_subdivision->most);
}

void R_LOD::set_LOD(float LOD)
{
    if (c_LOD)
        cmd_list.set_c(c_LOD, parts(LOD));
}

void R_LOD::set_fade(float cover, bool inverted)
{
    // y turns the dither's pattern every frame a temporal filter blends it into a partial coverage; z keeps the
    // other pixels.
    if (c_fade)
        cmd_list.set_c(c_fade, cover, float(da_dither_frame()), inverted ? 1.f : 0.f, 0.f);
}
} // namespace xray::render

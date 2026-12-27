// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// da_haze.h. One dispatch a frame, with nothing kept from the frame before: a group makes 8 by 8 columns of the volume.
#include "stdafx.h"
#include "da_haze.h"
#include "Blender.h"
#include "ResourceManager.h"
#include "da_ground_wet.h"
#include "da_snow_gpu.h"
#include "xrEngine/da_snow_field.h"
#include "xrEngine/env/EnvironmentFrame.h"

namespace xray::render
{
namespace
{
constexpr u32 kHazeGroup = 8;
static_assert(da_haze_size[0] % kHazeGroup == 0 && da_haze_size[1] % kHazeGroup == 0);

struct Haze
{
    ref_shader shader;
    gvk::Texture3D* texture{};
    gvk::UnorderedAccessView* view{};
    ref_texture named;
    da_snow_gpu::Texture curtain;
};
Haze g_haze;

class CBlender_da_haze : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: the haze of the frame"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        C.r_ComputePass("da_haze");
        // (One cube stands under both names of the sky, da_sky.h.)
        C.r_dx11Texture("s_sky0", r2_T_sky0);
        C.r_dx11Texture("s_tonemap", r2_RT_luminance_cur);
        C.r_dx11Texture("s_da_rain_map", da_rain_map_rt);
        C.r_dx11Sampler("smp_rtlinear");
        C.r_End();
    }
};

bool haze_make(Haze& h)
{
    gvk::Texture3DDesc desc{};
    desc.Width = da_haze_size[0];
    desc.Height = da_haze_size[1];
    desc.Depth = da_haze_size[2];
    desc.MipLevels = 1;
    desc.Format = gvk::FORMAT_R16G16B16A16_FLOAT;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE | gvk::BIND_UNORDERED_ACCESS;
    if (gvk::Failed(HW.pDevice->CreateTexture3D(&desc, nullptr, &h.texture)) ||
        gvk::Failed(HW.pDevice->CreateUnorderedAccessView(h.texture, nullptr, &h.view)))
        return false;
    h.named = RImplementation.Resources->_CreateTexture(da_haze_rt);
    h.named->surface_set(h.texture);
    return h.curtain.create(da_curtain_rt, da_haze_size[0], da_haze_size[1], gvk::FORMAT_R16G16B16A16_FLOAT, true);
}

// The rain of the places a ray goes through, by the numbers of env::RainFrame.
void set_showers(CBackend& cmd, const env::EnvironmentFrame& frame)
{
    const env::RainFrame& rain = frame.rain;
    const Fvector2& corner = frame.wet.rain_map->corner;
    // (What a fall takes from the light goes with its strength; the snow the wind has lifted is there besides.)
    float mmh, per_km;
    da_precip_rate(rain.asked, clampr(frame.precipitation.liquid, 0.f, 1.f), 0.f, mmh, per_km);
    const float whole = per_km * 0.001f / rain.asked;
    const float besides = std::max(frame.precipitation.extinction * 0.001f - whole * rain.here, 0.f);
    cmd.set_c("da_rain_map_at", corner.x + rain.drift.x, corner.y + rain.drift.y, 1.f / env::RainMap::extent, whole);
    cmd.set_c("da_rain_law", rain.dry, rain.top, rain.clouds, rain.asked);
    cmd.set_c("da_rain_eye", rain.here, besides, rain.front.way.x / env::FrontFrame::reach, rain.front.way.y / env::FrontFrame::reach);

    constexpr u32 rows = (env::FrontFrame::rain_places + 3) / 4;
    std::array<float, rows * 4> storm{};
    std::copy(rain.front.rain.begin(), rain.front.rain.end(), storm.begin());
    for (u32 i = 0; i < rows; ++i)
        cmd.set_ca("da_rain_storm", i, storm[4 * i], storm[4 * i + 1], storm[4 * i + 2], storm[4 * i + 3]);
}
} // namespace

void da_haze_level_load()
{
    static CBlender_da_haze blender;
    g_haze.shader.create(&blender, "r2" DELIMITER "da_haze");
    if (!g_haze.texture && !haze_make(g_haze))
    {
        Msg("! [haze] no room for the volume of the haze: the air is clear");
        da_haze_destroy();
    }
}

void da_haze_run(CBackend& cmd)
{
    if (!g_haze.view)
        return;
    cmd.set_Element(g_haze.shader->E[0]);
    cmd.set_c("m_haze_v2w", Device.mInvView);
    cmd.set_c("da_haze_sun", da_haze_sun(env::frame().weather,
        RImplementation.Target->cloud_sun_visibility * ps_r2_sun_lumscale, bool(da_snow_field())));
    if (da_ground_shown().gaps)
        set_showers(cmd, env::frame());

    gvk::Context* ctx = HW.get_context(cmd.context_id);
    gvk::UnorderedAccessView* views[]{g_haze.view, g_haze.curtain.uav};
    gvk::UnorderedAccessView* none[]{nullptr, nullptr};
    const u32 initial[]{~0u, ~0u};
    ctx->CSSetUnorderedAccessViews(0, 2, views, initial);
    cmd.Compute(da_haze_size[0] / kHazeGroup, da_haze_size[1] / kHazeGroup, 1);
    ctx->CSSetUnorderedAccessViews(0, 2, none, initial);
}

void da_haze_destroy()
{
    if (g_haze.named)
        g_haze.named->surface_set(nullptr);
    g_haze.curtain.destroy();
    _RELEASE(g_haze.view);
    _RELEASE(g_haze.texture);
    g_haze = {};
}
} // namespace xray::render

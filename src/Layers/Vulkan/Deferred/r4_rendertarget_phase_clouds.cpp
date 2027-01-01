// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrEngine/IGame_Persistent.h"
#include "xrCore/Tuning.h"

namespace xray::render
{
// Previous frame's camera basis (the same model the march builds its rays from - not the
// engine's full transform, whose conventions the reprojection must not have to match) and the
// frame counter for the temporal blend of the march.
static Fvector4 g_da_cloud_prev_r{}, g_da_cloud_prev_u{}, g_da_cloud_prev_d{};
static u32 g_da_cloud_frame = 0;

static int da_cloud_tier()
{
    return ps_r__clouds_quality_override >= 0 ? ps_r__clouds_quality_override : ps_r__clouds_quality;
}

// The camera for the full-screen passes: basis vectors and the half-angle tangents, so a
// pixel becomes a world ray without the projection matrix.
static void da_cloud_set_camera(CBackend& cmd_list)
{
    const float tan_y = tanf(deg2rad(Device.fFOV * 0.5f));
    // fASPECT is height / width in this engine (see the HUD decompression): divide, not multiply.
    const float tan_x = tan_y / Device.fASPECT;
    const Fvector& r = Device.vCameraRight;
    const Fvector& u = Device.vCameraTop;
    const Fvector& d = Device.vCameraDirection;
    cmd_list.set_c("da_cloud_cam_r", r.x, r.y, r.z, tan_x);
    cmd_list.set_c("da_cloud_cam_u", u.x, u.y, u.z, tan_y);
    cmd_list.set_c("da_cloud_cam_d", d.x, d.y, d.z, 0.f);
}

static void da_cloud_remember_camera()
{
    const float tan_y = tanf(deg2rad(Device.fFOV * 0.5f));
    // fASPECT is height / width in this engine (see the HUD decompression): divide, not multiply.
    const float tan_x = tan_y / Device.fASPECT;
    g_da_cloud_prev_r.set(Device.vCameraRight.x, Device.vCameraRight.y, Device.vCameraRight.z, tan_x);
    g_da_cloud_prev_u.set(Device.vCameraTop.x, Device.vCameraTop.y, Device.vCameraTop.z, tan_y);
    g_da_cloud_prev_d.set(Device.vCameraDirection.x, Device.vCameraDirection.y, Device.vCameraDirection.z, 0.f);
}

// One clip-space quad through the da_fullscreen vertex shader (see da_fullscreen.vs for the
// vertex layout it expects).
static void da_cloud_draw_quad(CBackend& cmd_list, ref_geom& g_combine)
{
    u32 Offset = 0;
    FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(-1.f, 1.f, 0.f, 1.f, 0u, 0.f, 0.f); pv++;
    pv->set(-1.f, -1.f, 0.f, 0.f, 0u, 0.f, 0.f); pv++;
    pv->set(1.f, 1.f, 1.f, 1.f, 0u, 0.f, 0.f); pv++;
    pv->set(1.f, -1.f, 1.f, 0.f, 0u, 0.f, 0.f); pv++;
    RImplementation.Vertex.Unlock(4, g_combine->vb_stride);
    cmd_list.set_Geometry(g_combine);
    cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
}

struct CloudDeck
{
    // By r__clouds_quality, the volumetric tier and the one over it: the temporal blend gives both the rest.
    std::array<float, 2> steps{};

    void Read(const Tuning::Section& in) { in(steps, "steps", 1.f, 256.f); }
};
static const Tuning::Table<CloudDeck> g_cloud_deck{"engine_cloud_deck"};

// The volumetric march's constants.
static void da_cloud_march_constants(CBackend& cmd_list, int tier, const ref_rt& target, bool history)
{
    da_cloud_set_camera(cmd_list);
    const float steps = g_cloud_deck->steps[tier >= 3 ? 1 : 0];
    const float blend = history ? ps_r__clouds_temporal : 0.f;
    cmd_list.set_c("da_cloud_temporal", blend, float(g_da_cloud_frame % 4096), history ? 1.f : 0.f, steps);
    cmd_list.set_c("da_cloud_prev_r", g_da_cloud_prev_r);
    cmd_list.set_c("da_cloud_prev_u", g_da_cloud_prev_u);
    cmd_list.set_c("da_cloud_prev_d", g_da_cloud_prev_d);
    const float tw = float(target->dwWidth), th = float(target->dwHeight);
    cmd_list.set_c("da_cloud_target", tw, th, 1.f / tw, 1.f / th);
}

static void da_cloud_history_advance(CBackend& cmd_list, const ref_rt& current, const ref_rt& history)
{
    HW.get_context(cmd_list.context_id)->CopyResource(history->pSurface, current->pSurface);
    da_cloud_remember_camera();
    ++g_da_cloud_frame;
}

// Binds nothing: the pixel march leaves no input behind (its scene depth is a depth target again
// right after it, and a cached binding the runtime dropped would never be bound again).
static STextureList g_da_cloud_no_textures;

// The volumetric march (da_clouds_march.ps) at half resolution, every direction, blended
// with the previous frame's result. Runs after the G-buffer and before the sun so the composite
// finds it ready: a texel whose whole footprint geometry covers is not marched, it holds a sentinel the
// history and the composite leave out (da_clouds_hist.h).
void CRenderTarget::phase_clouds_march()
{
    if (!s_clouds_march || !g_pGamePersistent)
        return;
    const int tier = da_cloud_tier();
    if (tier < 2)
    {
        for (ref_rt& target : rt_clouds)
            target.destroy();
        clouds_history = false;
        return;
    }
    if (!rt_clouds[0])
    {
        const u32 width = Device.dwRenderWidth / 2, height = Device.dwRenderHeight / 2;
        rt_clouds[0].create(r2_RT_clouds0, width, height, gvk::FMT_A16B16G16R16F, 1);
        rt_clouds[1].create(r2_RT_clouds1, width, height, gvk::FMT_A16B16G16R16F, 1);
        clouds_history = false;
    }

    CBackend& cmd_list = RCache;
    GPU_MARK_CTX(cmd_list, DA_phase_clouds_march);

    u_setrt(cmd_list, rt_clouds[0], nullptr, nullptr, (gvk::DepthStencilView*)nullptr);
    // u_setrt binds the target but leaves the viewport alone (the stock passes set their own);
    // without this the quad rasterizes at screen size and only its top-left lands in the target.
    cmd_list.SetViewport({ 0.f, 0.f, float(rt_clouds[0]->dwWidth), float(rt_clouds[0]->dwHeight), 0.f, 1.f });
    cmd_list.set_Stencil(FALSE);
    cmd_list.set_Z(FALSE);
    cmd_list.set_CullMode(CULL_NONE);
    cmd_list.set_ColorWriteEnable();

    cmd_list.set_Element(s_clouds_march->E[0]);
    da_cloud_march_constants(cmd_list, tier, rt_clouds[0], clouds_history);
    da_cloud_draw_quad(cmd_list, g_combine);
    cmd_list.set_Textures(&g_da_cloud_no_textures);

    da_cloud_history_advance(cmd_list, rt_clouds[0], rt_clouds[1]);
    clouds_history = true;

    u_setrt_scene_base(cmd_list);
}

// The deck over the sky (da_clouds.ps): the sky pixels are the ones the g-buffer never marked
// (geometry writes a stencil of 1 or more), so the quad is drawn where 1 > stencil.
void CRenderTarget::phase_clouds_composite()
{
    if (!s_clouds_composite || !g_pGamePersistent)
        return;

    GPU_MARK(DA_phase_clouds_composite);

    RCache.set_Stencil(TRUE, gvk::CMP_GREATER, 0x01, 0xff, 0x00);
    RCache.set_Z(FALSE);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_ColorWriteEnable();
    RCache.set_Element(s_clouds_composite->E[0]);
    da_cloud_set_camera(RCache);
    da_cloud_draw_quad(RCache, g_combine);
    RCache.set_Stencil(FALSE);
}
} // namespace xray::render

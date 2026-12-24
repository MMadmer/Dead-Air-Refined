// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The render-target side of ray tracing (docs/dead-air/render-features/raytracing.md 5): its targets behind
// CRenderTarget::m_da_rt, the mirror requests of the water and the puddles, and the debug view.

#include "stdafx.h"

#include "da_rt.h"
#include "da_rt_device.h"
#include "Layers/Vulkan/Render/FrameMemory.h"
#include "Layers/Vulkan/Render/r__dsgraph_types.h"

namespace xray::render
{
// Accumulated ground wetness, published by the rain_params binder (r2.cpp).
extern float g_da_rain_wetness;
// The forward water surfaces of this frame (r4_rendertarget_phase_sky_water_velocity.cpp).
bool da_water_forward_items_empty();
void da_water_forward_draw(CBackend& cmd_list, ShaderElement* element, ShaderElement* element_b);

namespace
{
// The da_fullscreen.vs quad: xy is the clip-space position, zw the texture coordinate.
void da_rt_fullscreen(CBackend& cmd_list, CRenderTarget& target)
{
    u32 offset = 0;
    ref_geom& quad = DaRtAccess::quad(target);
    FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, quad->vb_stride, offset);
    pv->set(-1.f, 1.f, 0.f, 1.f, 0u, 0.f, 0.f);
    pv++;
    pv->set(-1.f, -1.f, 0.f, 0.f, 0u, 0.f, 0.f);
    pv++;
    pv->set(1.f, 1.f, 1.f, 1.f, 0u, 0.f, 0.f);
    pv++;
    pv->set(1.f, -1.f, 1.f, 0.f, 0u, 0.f, 0.f);
    pv++;
    RImplementation.Vertex.Unlock(4, quad->vb_stride);
    cmd_list.set_Geometry(quad);
    cmd_list.Render(gvk::PT_TRIANGLELIST, offset, 0, 4, 0, 2);
}
} // namespace

DaRtTargets* da_rt_targets() { return RImplementation.Target ? RImplementation.Target->m_da_rt : nullptr; }

bool da_rt_targets_ready(RtEffect effect)
{
    const DaRtTargets* rt = da_rt_targets();
    if (!rt)
        return false;
    switch (effect)
    {
    case RtEffect::Shadows:
        return rt->sun && rt->sun->pUAView && rt->sun_raw && rt->sun_raw->pUAView && rt->sun_hist[0] &&
            rt->sun_hist[0]->pUAView && rt->sun_hist[1] && rt->sun_hist[1]->pUAView;
    case RtEffect::AO:
    {
        CRenderTarget& t = *RImplementation.Target;
        const ref_rt& gtao = DaRtAccess::gtao_target(t);
        return rt->ao_raw && rt->ao_raw->pUAView && rt->ao_hist[0] && rt->ao_hist[0]->pUAView && rt->ao_hist[1] &&
            rt->ao_hist[1]->pUAView && DaRtAccess::gtao(t) && gtao && gtao->pUAView && DaRtAccess::ao_target(t);
    }
    case RtEffect::Reflections:
        return rt->refl_req && rt->refl_req->pRT && rt->refl && rt->refl->pUAView && RImplementation.Target->rt_SSR;
    case RtEffect::GI:
        return rt->gi_raw && rt->gi_raw->pUAView && rt->gi_z && rt->gi_z->pUAView && rt->gi_hist[0] && rt->gi_hist[0]->pUAView &&
            rt->gi_hist[1] && rt->gi_hist[1]->pUAView && rt->gi_aux[0] && rt->gi_aux[0]->pUAView && rt->gi_aux[1] &&
            rt->gi_aux[1]->pUAView && rt->gi_tmp && rt->gi_tmp->pUAView && rt->gi && rt->gi->pUAView;
    default: return false;
    }
}

bool da_rt_reflection_requests(CBackend& cmd_list, CRenderTarget& target, DaRtTargets& rt)
{
    const bool puddles = ps_r__puddles && ps_r__puddles_refl && ps_r__puddles_refl_power > 0.f && g_da_rain_wetness >= 0.01f &&
        DaRtAccess::puddle_pass(target);
    const bool water = !da_water_forward_items_empty();
    if (!puddles && !water)
        return false;

    PIX_EVENT(DA_rt_reflection_requests);
    target.u_setrt(cmd_list, rt.refl_req, nullptr, nullptr, target.rt_Render_Depth);
    cmd_list.ClearRT(rt.refl_req, {});
    cmd_list.set_CullMode(CULL_NONE);
    cmd_list.set_Stencil(FALSE);
    cmd_list.set_ColorWriteEnable();

    // Puddles first: water drawn over them covers the ground under it.
    if (puddles)
    {
        if (!rt.s_puddle_req)
            rt.s_puddle_req.create("da_puddle_refl_req");
        if (rt.s_puddle_req)
        {
            cmd_list.set_Z(FALSE);
            cmd_list.set_Element(rt.s_puddle_req->E[0]);
            // The same gates as the puddle pass (phase_da_puddle_refl).
            cmd_list.set_c("da_puddle_refl", ps_r__puddles_refl_power, float(ps_r__puddles_refl), ps_r__puddles_facing,
                ps_r__puddles_sky);
            da_rt_fullscreen(cmd_list, target);
        }
    }
    if (water)
    {
        if (!rt.s_water_req)
            rt.s_water_req.create("da_water_rtreq");
        if (!rt.s_water_req_b)
            rt.s_water_req_b.create("da_water_green_rtreq");
        if (rt.s_water_req)
        {
            cmd_list.set_xform_world(Fidentity);
            da_water_forward_draw(cmd_list, rt.s_water_req->E[0]._get(), rt.s_water_req_b ? rt.s_water_req_b->E[0]._get() : nullptr);
        }
    }
    cmd_list.set_RT(nullptr, 0);
    return true;
}

void da_rt_debug_blit(CBackend& cmd_list, CRenderTarget& target, DaRtTargets& rt)
{
    if (!rt.debug)
        return;
    if (!rt.s_debug)
        rt.s_debug.create("da_rt_debug");
    if (!rt.s_debug)
        return;
    PIX_EVENT(DA_rt_debug);
    target.u_setrt(cmd_list, target.rt_Generic_0, nullptr, nullptr, target.rt_Render_Depth);
    cmd_list.set_CullMode(CULL_NONE);
    cmd_list.set_Stencil(FALSE);
    cmd_list.set_Z(FALSE);
    cmd_list.set_ColorWriteEnable();
    cmd_list.set_Element(rt.s_debug->E[0]);
    da_rt_fullscreen(cmd_list, target);
}

u32 da_rt_frame_options()
{
    if (!da_rt_available())
        return 0;
    const DaRtTier& tier = da_rt_tier_of(ps_r__rt_quality);
    u32 options = 0;
    if (ps_r__rt_shadows)
        options |= FrameRtShadows | (tier.lamps_max ? FrameRtLamps : 0u);
    if (ps_r__rtao)
        options |= FrameRtOcclusion | (tier.ao_half ? FrameRtOcclusionHalf : 0u);
    if (ps_r__rt_reflections)
        options |= FrameRtReflections | (tier.gloss ? FrameRtGloss : 0u);
    if (ps_r__rt_gi)
        options |= FrameRtGi;
    return options;
}

void da_rt_targets_create(CRenderTarget& target)
{
    da_rt_targets_destroy(target);
    const FrameMemory& memory = *target.frame_memory;
    const u32 options = memory.options();
    if (!(options & (FrameRtReflections | FrameRtShadows | FrameRtOcclusion | FrameRtGi)))
        return;
    // The first effect switched on on this device brings the pass pipelines.
    da_rt_passes_create();
    auto* rt = xr_new<DaRtTargets>();
    target.m_da_rt = rt;
    const u32 w = Device.dwRenderWidth, h = Device.dwRenderHeight;
    rt->width = w;
    rt->height = h;
    const Flags32 uav{CRT::CreateUAV};
    rt->guide.create(memory, FrameTarget::RtGuide);
    if (options & FrameRtShadows)
    {
        rt->sun_raw.create(memory, FrameTarget::RtSunRaw);
        rt->sun_hist[0].create(r2_RT_rt_sun_hist0, w, h, gvk::FMT_A16B16G16R16F, 1, uav);
        rt->sun_hist[1].create(r2_RT_rt_sun_hist1, w, h, gvk::FMT_A16B16G16R16F, 1, uav);
        rt->sun.create(memory, FrameTarget::RtSun);
    }
    if (options & FrameRtOcclusion)
    {
        // The trace resolution follows the quality the renderer started with.
        rt->ao_half = options & FrameRtOcclusionHalf;
        rt->ao_raw.create(memory, FrameTarget::RtOcclusionRaw);
        rt->ao_width = rt->ao_raw->dwWidth;
        rt->ao_height = rt->ao_raw->dwHeight;
        rt->ao_hist[0].create(r2_RT_rt_ao_hist0, rt->ao_width, rt->ao_height, gvk::FMT_A16B16G16R16F, 1, uav);
        rt->ao_hist[1].create(r2_RT_rt_ao_hist1, rt->ao_width, rt->ao_height, gvk::FMT_A16B16G16R16F, 1, uav);
    }
    if (options & FrameRtReflections)
    {
        rt->refl_req.create(memory, FrameTarget::RtReflectionsAsked);
        rt->refl.create(memory, FrameTarget::RtReflections);
        // The glossy surfaces' (raytracing.md 3.9), for the quality the renderer started with.
        if (options & FrameRtGloss)
        {
            rt->gloss_raw.create(memory, FrameTarget::RtGlossRaw);
            rt->gloss_dist.create(memory, FrameTarget::RtGlossDistance);
            rt->gloss_width = rt->gloss_raw->dwWidth;
            rt->gloss_height = rt->gloss_raw->dwHeight;
            rt->gloss_hist[0].create(r2_RT_rt_gloss_hist0, w, h, gvk::FMT_A16B16G16R16F, 1, uav);
            rt->gloss_hist[1].create(r2_RT_rt_gloss_hist1, w, h, gvk::FMT_A16B16G16R16F, 1, uav);
            rt->gloss.create(memory, FrameTarget::RtGloss);
            rt->gloss_scene.create(r2_RT_rt_gloss_scene, w, h, gvk::FMT_A16B16G16R16F, 1);
        }
    }
    if (options & FrameRtGi)
    {
        rt->gi_raw.create(memory, FrameTarget::RtGiRaw);
        rt->gi_z.create(memory, FrameTarget::RtGiDepth);
        rt->gi_width = rt->gi_raw->dwWidth;
        rt->gi_height = rt->gi_raw->dwHeight;
        rt->gi_hist[0].create(r2_RT_rt_gi_hist0, w, h, gvk::FMT_A16B16G16R16F, 1, uav);
        rt->gi_hist[1].create(r2_RT_rt_gi_hist1, w, h, gvk::FMT_A16B16G16R16F, 1, uav);
        rt->gi_aux[0].create(r2_RT_rt_gi_aux0, w, h, gvk::FMT_G16R16F, 1, uav);
        rt->gi_aux[1].create(r2_RT_rt_gi_aux1, w, h, gvk::FMT_G16R16F, 1, uav);
        rt->gi_tmp.create(memory, FrameTarget::RtGiTemp);
        rt->gi.create(memory, FrameTarget::RtGi);
        // The world cache of the traced light (raytracing.md 3.15), cleared by its first pass.
        if (da_rt_tier_of(ps_r__rt_quality).gi_cache)
            rt->gi_cache = da_rt_buffer_create(kRtGiCacheBytes, rt->gi_cache_uav);
        rt->gi_cache_clear = true;
    }
    // The clouds' shadow over the hits of the reflections and the global illumination.
    rt->t_clouds.create(r2_RT_cloud_map);
    // The lamps' traced visibility, for the quality the renderer started with.
    if (options & FrameRtLamps)
    {
        rt->lamp_slices = std::min((da_rt_tier_of(ps_r__rt_quality).lamps_max + 3) / 4, kRtLampMasks);
        rt->lamps.create(memory, FrameTarget::RtLamps);
    }
    rt->t_env0.create(r2_T_envs0);
    rt->t_env1.create(r2_T_envs1);
    rt->t_sky0.create(r2_T_sky0);
    rt->t_sky1.create(r2_T_sky1);
    rt->t_tonemap.create(r2_RT_luminance_cur);
}

void da_rt_targets_destroy(CRenderTarget& target)
{
    if (target.m_da_rt)
    {
        _RELEASE(target.m_da_rt->gi_cache_uav);
        da_rt_release(target.m_da_rt->gi_cache);
    }
    xr_delete(target.m_da_rt);
}
} // namespace xray::render

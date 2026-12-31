#include "stdafx.h"

#include "Layers/Vulkan/Render/FrameMemory.h"
#include "Layers/Vulkan/Render/blenders/blender_gtao.h"

namespace xray::render
{
// World-space radius -> screen-space radius, donor formula:
// height / (2 * tan(fov/2)) * 0.5. fFOV is the vertical FOV, like the
// pos_decompression binder assumes.
static float gtao_screen_scale()
{
    return float(Device.dwRenderHeight) / (tanf(deg2rad(Device.fFOV * 0.5f)) * 2.0f) * 0.5f;
}

// The slices of the preset's tier and the frame's turn of the noise (R2 sequence): the temporal pass gathers the turns.
static Fvector4 gtao_params(float scale)
{
    const float n = float(Device.dwFrame & 1023);
    const float a = n * 0.7548776662f, b = n * 0.5698402910f;
    return { scale, float(ps_r__gtao_slices), a - floorf(a), b - floorf(b) };
}

// The occlusion's targets and shader, for the screen's passes and for the ray traced one, which writes the raw and the
// final target from compute.
void CRenderTarget::ao_create()
{
    if (s_gtao)
        return;
    const u32 w = Device.dwRenderWidth, h = Device.dwRenderHeight;
    rt_ssao_temp.create(*frame_memory, FrameTarget::Occlusion);
    rt_gtao.create(*frame_memory, FrameTarget::GtaoRaw);
    rt_gtao_cur.create(*frame_memory, FrameTarget::GtaoFiltered);
    rt_gtao_hist[0].create(r2_RT_gtao_hist0, w, h, gvk::FMT_G16R16F);
    rt_gtao_hist[1].create(r2_RT_gtao_hist1, w, h, gvk::FMT_G16R16F);
    CBlender_gtao blender;
    s_gtao.create(&blender, "r2" DELIMITER "gtao");
}

// Ground-truth based ambient occlusion, ported from IX-Ray. Two fullscreen passes: the
// horizon integral writes (view-z, raw AO) into rt_gtao - for every other pixel of every
// other line into its corner with r__gtao_half -, the guided 8x8 filter turns that into
// rt_gtao_cur at full resolution, which the temporal pass accumulates into rt_ssao_temp;
// combine_1 reads it as s_occ.
// Runs at the head of phase_combine, i.e. after light accumulation and right before
// the ambient term is assembled - the donor runs it at the same spot.
void CRenderTarget::phase_gtao(CBackend& cmd_list)
{
    GPU_MARK_CTX(cmd_list, phase_gtao);

    const float p_scale = gtao_screen_scale();
    const u32 width = Device.dwRenderWidth, height = Device.dwRenderHeight;
    const u32 step = ps_r__gtao_half ? 2 : 1;
    const Fvector4 raw{float(step), float((width + step - 1) / step), float((height + step - 1) / step), 0.f};

    // Fullscreen quad in the da_fullscreen.vs layout: xy = clip pos, zw = texcoord.
    // Same vertices as phase_da_puddle_refl - a layout that does not match the VS is
    // dropped without a message.
    u32 Offset = 0;
    FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(-1.f, 1.f, 0.f, 1.f, 0u, 0.f, 0.f); pv++;
    pv->set(-1.f, -1.f, 0.f, 0.f, 0u, 0.f, 0.f); pv++;
    pv->set(1.f, 1.f, 1.f, 1.f, 0u, 0.f, 0.f); pv++;
    pv->set(1.f, -1.f, 1.f, 0.f, 0u, 0.f, 0.f); pv++;
    RImplementation.Vertex.Unlock(4, g_combine->vb_stride);

    {
        GPU_MARK_CTX(cmd_list, gtao_render);
        // No clear: the pass writes every pixel, sky included (the shader parks sky at
        // "far away, unoccluded" so the filter can reject it by depth).
        u_setrt(cmd_list, rt_gtao, nullptr, nullptr, static_cast<gvk::DepthStencilView*>(nullptr));
        cmd_list.SetViewport({ 0.f, 0.f, raw.y, raw.z, 0.f, 1.f });
        cmd_list.set_CullMode(CULL_NONE);
        cmd_list.set_Stencil(FALSE);

        cmd_list.set_Element(s_gtao->E[0]);
        cmd_list.set_Geometry(g_combine);
        cmd_list.set_c("gtao_parameters", gtao_params(p_scale));
        cmd_list.set_c("gtao_half", raw);
        cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }

    {
        GPU_MARK_CTX(cmd_list, gtao_filter);
        u_setrt(cmd_list, rt_gtao_cur, nullptr, nullptr, static_cast<gvk::DepthStencilView*>(nullptr));
        cmd_list.SetViewport({ 0.f, 0.f, float(width), float(height), 0.f, 1.f });
        cmd_list.set_CullMode(CULL_NONE);
        cmd_list.set_Stencil(FALSE);

        cmd_list.set_Element(s_gtao->E[1]);
        cmd_list.set_Geometry(g_combine);
        cmd_list.set_c("gtao_half", raw);
        cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }
}

// The temporal accumulation (gtao_temporal.ps): the filtered AO of the frame with last frame's reprojected into
// rt_ssao_temp, which combine_1 samples, and the history for the next frame - ping-pong between the pair. A cut (a
// load, a teleport, back from the menu) or a missed frame starts it over.
void CRenderTarget::phase_gtao_temporal(CBackend& cmd_list)
{
    if (!rt_gtao_cur || !rt_gtao_hist[0] || !rt_gtao_hist[1])
        return;
    GPU_MARK_CTX(cmd_list, gtao_temporal);
    const bool history = ps_r__gtao_temporal && m_gtao_frame + 1 == Device.dwFrame && !da_history_reset();
    const u32 read = m_gtao_hist;
    const u32 write = read ^ 1u;
    Fmatrix reproj;
    reproj.mul(m_gtao_prev_vp, Device.mInvView);

    u32 Offset = 0;
    FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(-1.f, 1.f, 0.f, 1.f, 0u, 0.f, 0.f); pv++;
    pv->set(-1.f, -1.f, 0.f, 0.f, 0u, 0.f, 0.f); pv++;
    pv->set(1.f, 1.f, 1.f, 1.f, 0u, 0.f, 0.f); pv++;
    pv->set(1.f, -1.f, 1.f, 0.f, 0u, 0.f, 0.f); pv++;
    RImplementation.Vertex.Unlock(4, g_combine->vb_stride);

    u_setrt(cmd_list, rt_ssao_temp, rt_gtao_hist[write], nullptr, static_cast<gvk::DepthStencilView*>(nullptr));
    cmd_list.SetViewport({ 0.f, 0.f, float(rt_ssao_temp->dwWidth), float(rt_ssao_temp->dwHeight), 0.f, 1.f });
    cmd_list.set_CullMode(CULL_NONE);
    cmd_list.set_Stencil(FALSE);
    cmd_list.set_Element(s_gtao->E[2 + read]);
    cmd_list.set_Geometry(g_combine);
    cmd_list.set_c("m_gtao_reproj", reproj);
    cmd_list.set_c("gtao_temporal", history ? 1.f : 0.f, ps_r__gtao_blend, 0.f, 0.f);
    cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);

    m_gtao_hist = write;
    m_gtao_frame = Device.dwFrame;
    m_gtao_prev_vp = Device.mFullTransform;
}

} // namespace xray::render

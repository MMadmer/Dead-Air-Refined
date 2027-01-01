// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Screen-space reflections of glossy surfaces, after DOOM Eternal's computessrtrace and its temporal upscale
// (shaders/r3/da_ssr.h): wet roads, puddle-free wet ground, car bodies and polished floors mirrored what the screen
// shows of the world, not only the sky's cube, wherever the ray traced glossy reflections do not run
// (ray tracing off). The trace reads the previous frame's linear colour, which combine_1 writes into a third
// target while this runs; the result takes the cube's place in combine_1's specular term, as the traced one does.

#include "stdafx.h"

#include "Layers/Vulkan/Render/FrameMemory.h"
#include "Layers/Vulkan/Render/blenders/blender_da_ssr.h"
#include "Layers/Vulkan/Render/da_hzb.h"
#include "Layers/Vulkan/Render/da_temporal.h"
#include "Layers/Vulkan/Deferred/da_reflection_look.h"
#include "Layers/Vulkan/Deferred/da_rt.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"

namespace xray::render
{
struct DaSsr
{
    ref_rt raw, dist, result; // a frame's
    ref_rt scene, hist[2]; // kept for the next one
    ref_shader shader;
    u32 w = 0, h = 0; // the render size the kept ones were made for
    bool ok = false; // all targets were made
    u32 scene_frame = 0; // the frame combine_1 last wrote the linear colour on
    Fmatrix scene_viewproj{}; // that frame's view-projection, unjittered
    u32 hist_frame = 0; // the frame the temporal pass last wrote a history on
    u32 hist_cur = 0; // the history it wrote
    u32 ran = 0; // the frame the result is of
    u32 phase = 0;
    u32 idle = 0; // frames in a row the traced reflections answered instead
};

namespace
{
struct ScreenReflections
{
    // The most looks of a ray into the depth and its pyramid (r3\da_march.h) by tier: Low, High.
    std::array<u32, 2> steps{};
    u32 kept{}; // frames in a row without a use before the targets go

    void Read(const Tuning::Section& in)
    {
        in(steps, "steps", 1u, 4096u);
        in(kept, "kept");
    }
};
const Tuning::Table<ScreenReflections> g_screen_reflections{"engine_screen_reflections"};

bool allocate(DaSsr& s)
{
    s.scene = nullptr;
    s.hist[0] = nullptr;
    s.hist[1] = nullptr;
    s.w = Device.dwRenderWidth;
    s.h = Device.dwRenderHeight;
    s.scene.create(da_ssr_scene_rt, s.w, s.h, gvk::FMT_A16B16G16R16F, 1);
    for (u32 i = 0; i < 2; ++i)
        s.hist[i].create(da_ssr_hist_rt[i], s.w, s.h, gvk::FMT_A16B16G16R16F, 1);
    s.scene_frame = s.hist_frame = s.ran = 0;
    s.ok = s.scene->pRT && s.raw->pRT && s.dist->pRT && s.hist[0]->pRT && s.hist[1]->pRT && s.result->pRT;
    if (!s.ok)
        Msg("! [ssr] the %ux%u targets could not be created: glossy surfaces keep the sky's cube", s.w, s.h);
    return s.ok;
}

// The kept targets go while the traced reflections answer instead (some 90 MB at 1440p); the next frame without them
// makes them again, and the frame after it reflects.
void release(DaSsr& s)
{
    s.scene = nullptr;
    s.hist[0] = nullptr;
    s.hist[1] = nullptr;
    s.ok = false;
    s.scene_frame = s.hist_frame = s.ran = 0;
}

// The targets exist for this render size (the kept ones made on first use: a preset without the reflections spends no
// memory on them).
bool ready(DaSsr& s)
{
    if (s.scene && s.w == Device.dwRenderWidth && s.h == Device.dwRenderHeight)
        return s.ok;
    return allocate(s);
}

bool wanted(const DaSsr& s) { return ps_r__ssr && s.shader; }
} // namespace

void CRenderTarget::ssr_create()
{
    ssr_destroy();
    m_ssr = xr_new<DaSsr>();
    m_ssr->raw.create(*frame_memory, FrameTarget::SsrRaw);
    m_ssr->dist.create(*frame_memory, FrameTarget::SsrDistance);
    m_ssr->result.create(*frame_memory, FrameTarget::Ssr);
    CBlender_da_ssr blender;
    m_ssr->shader.create(&blender, "r2" DELIMITER "da_ssr");
}

void CRenderTarget::ssr_destroy()
{
    if (m_ssr)
        xr_delete(m_ssr);
}

bool CRenderTarget::ssr_ran() const { return m_ssr && m_ssr->ran && m_ssr->ran == Device.dwFrame; }

const ref_rt* CRenderTarget::ssr_scene_target()
{
    if (!m_ssr || !wanted(*m_ssr) || !ready(*m_ssr))
        return nullptr;
    m_ssr->idle = 0;
    m_ssr->scene_frame = Device.dwFrame;
    m_ssr->scene_viewproj = Device.mFullTransform;
    return &m_ssr->scene;
}

void CRenderTarget::phase_ssr(CBackend& cmd_list)
{
    // The traced reflections answer instead when they ran; without last frame's colour there is nothing to show.
    // A cut (a load, a teleport, back from the menu) leaves last frame's colour showing another view.
    if (m_ssr && m_ssr->scene && m_ssr->scene_frame + 1 < Device.dwFrame && ++m_ssr->idle > g_screen_reflections->kept)
        release(*m_ssr);
    if (!m_ssr || !wanted(*m_ssr) || da_rt_constants().x > 1.5f || !ready(*m_ssr) ||
        m_ssr->scene_frame + 1 != Device.dwFrame || da_history_reset())
        return;
    DaSsr& s = *m_ssr;
    GPU_MARK_CTX(cmd_list, phase_ssr);
    CGpuTimerScope gpu(CGpuTimers::Ssr);
    if (!da_hzb_range(cmd_list))
        return;

    s.phase = (s.phase + 1) & 0xFFFFFFu;
    const bool history = s.hist_frame && s.hist_frame + 1 == Device.dwFrame && !da_history_reset();
    Fmatrix reproj;
    reproj.mul(s.scene_viewproj, Device.mInvView);
    const u32 tw = s.raw->dwWidth, th = s.raw->dwHeight;
    const auto constants = [&]
    {
        cmd_list.set_c("da_ssr_frame", float(s.phase), history ? 1.f : 0.f, float(tw), float(th));
        cmd_list.set_c("da_ssr_gloss", g_gloss_look->least, g_gloss_look->full, g_gloss_look->spread,
            float(g_screen_reflections->steps[ps_r__ssr > 1 ? 1 : 0]));
        cmd_list.set_c("m_ssr_reproj", reproj);
    };
    const auto pass = [&](const ref_rt& target, const ref_rt& second, u32 element)
    {
        u_setrt(cmd_list, target, second, nullptr, static_cast<gvk::DepthStencilView*>(nullptr));
        cmd_list.SetViewport({0.f, 0.f, float(target->dwWidth), float(target->dwHeight), 0.f, 1.f});
        cmd_list.set_Element(s.shader->E[element]);
        constants();
        u32 offset = 0;
        FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, g_combine->vb_stride, offset);
        pv->set(-1.f, 1.f, 0.f, 1.f, 0u, 0.f, 0.f); pv++;
        pv->set(-1.f, -1.f, 0.f, 0.f, 0u, 0.f, 0.f); pv++;
        pv->set(1.f, 1.f, 1.f, 1.f, 0u, 0.f, 0.f); pv++;
        pv->set(1.f, -1.f, 1.f, 0.f, 0u, 0.f, 0.f); pv++;
        RImplementation.Vertex.Unlock(4, g_combine->vb_stride);
        cmd_list.set_Geometry(g_combine);
        cmd_list.Render(gvk::PT_TRIANGLELIST, offset, 0, 4, 0, 2);
    };

    cmd_list.set_CullMode(CULL_NONE);
    cmd_list.set_Stencil(FALSE);
    pass(s.raw, s.dist, 0);
    // Element 1 writes history 0 and reads history 1, element 2 the other way round.
    s.hist_cur ^= 1u;
    pass(s.hist[s.hist_cur], s.result, 1 + s.hist_cur);

    // The passes after this one draw at the render size and do not set the viewport themselves.
    cmd_list.SetViewport({0.f, 0.f, float(Device.dwRenderWidth), float(Device.dwRenderHeight), 0.f, 1.f});
    s.hist_frame = Device.dwFrame;
    s.ran = Device.dwFrame;
}
} // namespace xray::render

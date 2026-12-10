// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The depth pyramid of the G-buffer stage (da_hzb.h).
#include "stdafx.h"
#include "da_hzb.h"
#include "Layers/Vulkan/Deferred/da_async.h"
#include "Layers/Vulkan/Core/vk_api.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"

namespace xray::render::RENDER_NAMESPACE
{
namespace
{
// Levels of the pyramid (r3\da_hzb.h da_hzb_lv): down to one texel for a depth of 16384 pixels.
constexpr u32 kLevels = 14;
// The depth attachment as the one-dispatch pass reads it.
constexpr pcstr kDepthName = "$user$da_hzb_depth";

// The pyramid in one dispatch (r3\da_hzb_spd.cs): the depth read where the G-buffer leaves it, no copy.
class CBlender_da_hzb_spd : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: depth pyramid, one dispatch"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        if (C.iElement > 0)
            return;
        C.r_ComputePass("da_hzb_spd");
        C.r_dx11Texture("s_depth_src", kDepthName);
        C.r_End();
    }
};

// Its pass (r3\da_hzb.cs): the first level reads the depth as the G-buffer left it, copied (CRenderTarget::copy_depth)
// since the depth stays bound for the draws.
class CBlender_da_hzb : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: depth pyramid"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        if (C.iElement > 0)
            return;
        C.r_ComputePass("da_hzb");
        C.r_dx11Texture("s_depth_copy", r2_RT_depth_copy);
        C.r_End();
    }
};

struct State
{
    ref_shader shader;
    bool shader_tried{};
    // The levels side by side in one R32F texture, for the depth of this size; its first level at half of it.
    gvk::Texture2D* tex{};
    gvk::ShaderResourceView* srv{};
    gvk::UnorderedAccessView* uav{};
    u32 w{}, h{}, levels{};
    Fvector4 lv[kLevels]{};
    // The frame of the last pyramid: a pass binding it later in another frame finds it stale and binds it off.
    u32 frame{u32(-1)};
    // The last frame's pyramid, a copy, and the camera it was built under.
    gvk::Texture2D* prev_tex{};
    gvk::ShaderResourceView* prev_srv{};
    u32 prev_frame{u32(-1)};
    u32 prev_w{}, prev_h{};
    Fmatrix prev_view{}, prev_project{};
    // The one-dispatch pass: its shader, the depth's view, the groups' counter (one texel, zero between dispatches).
    ref_shader spd;
    bool spd_tried{};
    ref_texture depth;
    gvk::Texture2D* count_tex{};
    gvk::UnorderedAccessView* count_uav{};
};
State g;

void release_texture()
{
    _RELEASE(g.srv);
    _RELEASE(g.uav);
    _RELEASE(g.tex);
    _RELEASE(g.prev_srv);
    _RELEASE(g.prev_tex);
    g.prev_frame = u32(-1);
    g.w = g.h = g.levels = 0;
}

// The constants of r3\da_hzb.h for a camera.
void bind_constants(CBackend& cmd, bool on, const Fmatrix& V, const Fmatrix& P)
{
    cmd.set_c("da_hzb", on ? 1.f : 0.f, float(g.levels), float(g.w), float(g.h));
    for (u32 k = 0; k < kLevels; ++k)
        cmd.set_ca("da_hzb_lv", k, g.lv[k]);
    // The camera's world to view rows and the projection's terms (TAA's jitter in _31, _32).
    cmd.set_ca("da_hzb_view", 0, V._11, V._21, V._31, V._41);
    cmd.set_ca("da_hzb_view", 1, V._12, V._22, V._32, V._42);
    cmd.set_ca("da_hzb_view", 2, V._13, V._23, V._33, V._43);
    cmd.set_c("da_hzb_proj", P._11, P._22, P._33, P._43);
    cmd.set_c("da_hzb_proj2", P._31, P._32, -P._43 / P._33, 0.f);
}

// Level 0 at half the render size, each next one half the last, rounded up, to one texel; the levels after the first
// stacked down a column to its right.
bool make_texture(u32 w, u32 h)
{
    release_texture();
    u32 lw = (w + 1) / 2, lh = (h + 1) / 2, column = 0;
    const u32 w0 = lw, h0 = lh;
    for (u32 k = 0; k < kLevels; ++k)
    {
        g.lv[k].set(k ? float(w0) : 0.f, k ? float(column) : 0.f, float(lw), float(lh));
        column += k ? lh : 0;
        ++g.levels;
        if (lw == 1 && lh == 1)
            break;
        lw = (lw + 1) / 2;
        lh = (lh + 1) / 2;
    }
    gvk::Texture2DDesc desc{};
    desc.Width = w0 + (w0 + 1) / 2;
    desc.Height = std::max(h0, column);
    desc.MipLevels = desc.ArraySize = 1;
    desc.Format = gvk::FORMAT_R32_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE | gvk::BIND_UNORDERED_ACCESS;
    if (FAILED(HW.pDevice->CreateTexture2D(&desc, nullptr, &g.tex)) ||
        FAILED(HW.pDevice->CreateShaderResourceView(g.tex, nullptr, &g.srv)) ||
        FAILED(HW.pDevice->CreateUnorderedAccessView(g.tex, nullptr, &g.uav)))
    {
        release_texture();
        return false;
    }
    g.w = w;
    g.h = h;
    return true;
}

void release_spd()
{
    _RELEASE(g.count_uav);
    _RELEASE(g.count_tex);
    if (g.depth)
        g.depth->surface_set(nullptr);
    ref_texture().swap(g.depth);
    g.spd.destroy();
    g.spd_tried = false;
}

// The pyramid of the texture made for w x h: the same levels as the pass per level, from the depth
// attachment in one dispatch. False, with nothing recorded, where the per-level pass would run instead; it runs where the
// depth copy could be made (it exists without MSAA, r2_rendertarget.cpp), so the pyramid exists on the same frames.
bool build_single(CBackend& cmd, u32 w, u32 h)
{
    CRenderTarget* T = RImplementation.Target;
    if (RImplementation.o.msaa || !T->rt_Render_Depth || !T->rt_Render_Depth->pSurface)
        return false;
    if (!g.spd_tried)
    {
        g.spd_tried = true;
        if (!da_async_shader_exists("da_hzb_spd.cs"))
            return false;
        gvk::Texture2DDesc desc{};
        desc.Width = desc.Height = desc.MipLevels = desc.ArraySize = 1;
        desc.Format = gvk::FORMAT_R32_UINT;
        desc.SampleDesc.Count = 1;
        desc.Usage = gvk::USAGE_DEFAULT;
        desc.BindFlags = gvk::BIND_UNORDERED_ACCESS;
        const u32 zero = 0;
        gvk::SubresourceData data{};
        data.pSysMem = &zero;
        data.SysMemPitch = sizeof(zero);
        if (FAILED(HW.pDevice->CreateTexture2D(&desc, &data, &g.count_tex)) ||
            FAILED(HW.pDevice->CreateUnorderedAccessView(g.count_tex, nullptr, &g.count_uav)))
        {
            _RELEASE(g.count_uav);
            _RELEASE(g.count_tex);
            return false;
        }
        g.depth.create(kDepthName);
        g.depth->surface_set(T->rt_Render_Depth->pSurface);
        static CBlender_da_hzb_spd blender;
        g.spd.create(&blender, "r2" DELIMITER "da_hzb_spd");
    }
    SPass* pass = g.spd && g.spd->E[0] && !g.spd->E[0]->passes.empty() ? &*g.spd->E[0]->passes[0] : nullptr;
    if (!pass || !pass->cs || !pass->cs->sh || !g.count_uav)
        return false;
    // The depth is read where it is, so it leaves the output merger first: an input aliasing a bound output binds as
    // null. Every caller sets the G-buffer's targets again after its compute work.
    cmd.set_ZB(nullptr);
    // (The same surface again is no change: the view stands.)
    g.depth->surface_set(T->rt_Render_Depth->pSurface);
    const u32 gx = (u32(g.lv[0].z) + 63) / 64, gy = (u32(g.lv[0].w) + 63) / 64;
    gvk::Context* ctx = HW.get_context(cmd.context_id);
    const UINT initial[2] = {~0u, ~0u};
    gvk::UnorderedAccessView* none[2]{};
    cmd.set_States(pass->state);
    cmd.set_CS(pass->cs);
    cmd.set_Constants(pass->constants);
    if (pass->T)
        cmd.set_Textures(pass->T);
    cmd.set_c("da_hzb_spd", float(g.levels), float(gx * gy), float(w), float(h));
    for (u32 k = 0; k < kLevels; ++k)
        cmd.set_ca("da_hzb_spd_lv", k, g.lv[k]);
    gvk::UnorderedAccessView* uavs[2] = {g.uav, g.count_uav};
    ctx->CSSetUnorderedAccessViews(0, 2, uavs, initial);
    cmd.Compute(gx, gy, 1);
    ctx->CSSetUnorderedAccessViews(0, 2, none, initial);
    cmd.clear_CS_resources();
    cmd.SRVSManager.Apply(cmd.context_id);
    return true;
}
} // namespace

bool da_hzb_build(CBackend& cmd)
{
    // (The timer's brackets are the immediate context's: a build recorded on another list is not timed.)
    CGpuTimerScope gpu(CGpuTimers::HzbBuild, cmd.context_id == HW.IMM_CTX_ID);
    {
        const u32 w = std::max(Device.dwRenderWidth ? Device.dwRenderWidth : Device.dwWidth, 1u);
        const u32 h = std::max(Device.dwRenderHeight ? Device.dwRenderHeight : Device.dwHeight, 1u);
        if (((g.tex && g.w == w && g.h == h) || make_texture(w, h)) && build_single(cmd, w, h))
        {
            g.frame = Device.dwFrame;
            return true;
        }
    }
    if (!g.shader_tried)
    {
        g.shader_tried = true;
        // (An install with older shaders has no pass: compiling a missing file is fatal.)
        if (!da_async_shader_exists("da_hzb.cs"))
            return false;
        static CBlender_da_hzb blender;
        g.shader.create(&blender, "r2" DELIMITER "da_hzb");
    }
    SPass* pass = g.shader && g.shader->E[0] && !g.shader->E[0]->passes.empty() ? &*g.shader->E[0]->passes[0] : nullptr;
    if (!pass || !pass->cs || !pass->cs->sh)
        return false;
    const u32 w = std::max(Device.dwRenderWidth ? Device.dwRenderWidth : Device.dwWidth, 1u);
    const u32 h = std::max(Device.dwRenderHeight ? Device.dwRenderHeight : Device.dwHeight, 1u);
    if ((!g.tex || g.w != w || g.h != h) && !make_texture(w, h))
        return false;
    if (!RImplementation.Target->copy_depth(cmd))
        return false;
    gvk::Context* ctx = HW.get_context(cmd.context_id);
    const UINT initial = ~0u;
    gvk::UnorderedAccessView* none = nullptr;
    for (u32 k = 0; k < g.levels; ++k)
    {
        const Fvector4& dst = g.lv[k];
        const Fvector4 src = k ? g.lv[k - 1] : Fvector4{-1.f, 0.f, float(w), float(h)};
        // Each level reads the one before from the same texture.
        if (k)
            gvk::UavBarrier(ctx, nullptr);
        cmd.set_States(pass->state);
        cmd.set_CS(pass->cs);
        cmd.set_Constants(pass->constants);
        if (pass->T)
            cmd.set_Textures(pass->T);
        cmd.set_c("da_hzb_src", src);
        cmd.set_c("da_hzb_dst", dst);
        ctx->CSSetUnorderedAccessViews(0, 1, &g.uav, &initial);
        cmd.Compute((u32(dst.z) + 7) / 8, (u32(dst.w) + 7) / 8, 1);
        ctx->CSSetUnorderedAccessViews(0, 1, &none, &initial);
        cmd.clear_CS_resources();
        cmd.SRVSManager.Apply(cmd.context_id);
    }
    g.frame = Device.dwFrame;
    return true;
}

// The vegetation stage's pyramid: its cuts and the grass generation hide by one build of the frame - the stage's
// first, or the clusters' second pass's - where each built its own over the plants drawn before it. An older pyramid
// hides less, never more: the picture is the same.
bool da_hzb_build_stage(CBackend& cmd)
{
    if (g.srv && g.frame == Device.dwFrame)
        return true;
    return da_hzb_build(cmd);
}

void da_hzb_bind(CBackend& cmd, u32 slot, bool on)
{
    on = on && g.srv && g.frame == Device.dwFrame;
    bind_constants(cmd, on, Device.mView, Device.mProject);
    cmd.SRVSManager.SetCSResource(slot, on ? g.srv : nullptr);
}

void da_hzb_keep_previous(CBackend& cmd)
{
    if (!g.tex || g.frame != Device.dwFrame)
        return;
    if (!g.prev_tex)
    {
        gvk::Texture2DDesc desc;
        g.tex->GetDesc(&desc);
        desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
        if (FAILED(HW.pDevice->CreateTexture2D(&desc, nullptr, &g.prev_tex)) ||
            FAILED(HW.pDevice->CreateShaderResourceView(g.prev_tex, nullptr, &g.prev_srv)))
        {
            _RELEASE(g.prev_srv);
            _RELEASE(g.prev_tex);
            return;
        }
    }
    HW.get_context(cmd.context_id)->CopyResource(g.prev_tex, g.tex);
    g.prev_frame = Device.dwFrame;
    g.prev_w = g.w;
    g.prev_h = g.h;
    g.prev_view = Device.mView;
    g.prev_project = Device.mProject;
}

bool da_hzb_bind_previous_ready()
{
    const u32 w = std::max(Device.dwRenderWidth ? Device.dwRenderWidth : Device.dwWidth, 1u);
    const u32 h = std::max(Device.dwRenderHeight ? Device.dwRenderHeight : Device.dwHeight, 1u);
    return g.prev_srv && g.prev_frame + 1 == Device.dwFrame && g.prev_w == w && g.prev_h == h && g.w == w && g.h == h;
}

void da_hzb_bind_previous(CBackend& cmd, u32 slot)
{
    const bool on = da_hzb_bind_previous_ready();
    bind_constants(cmd, on, g.prev_view, g.prev_project);
    cmd.SRVSManager.SetCSResource(slot, on ? g.prev_srv : nullptr);
}

void da_hzb_unbind(CBackend& cmd, u32 slot)
{
    cmd.SRVSManager.SetCSResource(slot, nullptr);
    cmd.SRVSManager.Apply(cmd.context_id);
}

void da_hzb_destroy()
{
    release_texture();
    release_spd();
    g.shader.destroy();
    g.shader_tried = false;
    g.frame = u32(-1);
}
} // namespace xray::render::RENDER_NAMESPACE

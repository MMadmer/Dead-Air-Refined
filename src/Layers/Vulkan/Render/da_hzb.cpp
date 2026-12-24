// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The depth's pyramids (da_hzb.h).
#include "stdafx.h"
#include "da_hzb.h"
#include "ResourceManager.h"
#include "Layers/Vulkan/Core/vk_api.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"

namespace xray::render
{
namespace
{
// Levels of the culling pyramid (r3\da_hzb.h da_hzb_lv): down to one texel for a depth of 16384 pixels.
constexpr u32 kLevels = 14;
// Levels of the marches' pyramid, the last of cells of 2 << 6 pixels (r3\da_march.h DA_MARCH_LEVELS).
constexpr u32 kRangeLevels = 7;
// The depth attachment as the pass reads it.
constexpr pcstr kDepthName = "$user$da_hzb_depth";

// A pyramid in one dispatch (r3\da_hzb_spd.cs): the depth read where it was drawn, no copy.
class CBlender_da_hzb : public IBlender
{
    pcstr m_cs;

public:
    explicit CBlender_da_hzb(pcstr cs) : m_cs(cs) {}
    LPCSTR getComment() override { return "INTERNAL: depth pyramid"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        if (C.iElement > 0)
            return;
        C.r_ComputePass(m_cs);
        C.r_dx11Texture("s_depth_src", kDepthName);
        C.r_End();
    }
};

struct Pyramid
{
    // The levels side by side in one texture, for a depth of this size; the first level at half of it.
    gvk::Texture2D* tex{};
    gvk::ShaderResourceView* srv{};
    gvk::UnorderedAccessView* uav{};
    u32 w{}, h{}, levels{};
    Fvector4 lv[kLevels]{};
    // The frame it was built on: a pass binding it in another frame finds it stale and binds it off.
    u32 frame{u32(-1)};
    ref_shader shader;
};

struct State
{
    Pyramid cull; // the farthest depth of what is drawn so far
    Pyramid range; // the nearest and the farthest of the finished depth
    ref_texture range_alias; // its texture under da_hzb_range_name
    // The last frame's culling pyramid, a copy, and the camera it was built under.
    gvk::Texture2D* prev_tex{};
    gvk::ShaderResourceView* prev_srv{};
    u32 prev_frame{u32(-1)};
    u32 prev_w{}, prev_h{};
    Fmatrix prev_view{}, prev_project{};
    // What the passes share: the depth's view and the groups' counter (one texel, zero between dispatches).
    ref_texture depth;
    gvk::Texture2D* count_tex{};
    gvk::UnorderedAccessView* count_uav{};
};
State g;

void release_texture(Pyramid& p)
{
    _RELEASE(p.srv);
    _RELEASE(p.uav);
    _RELEASE(p.tex);
    p.w = p.h = p.levels = 0;
    p.frame = u32(-1);
}

void release_previous()
{
    _RELEASE(g.prev_srv);
    _RELEASE(g.prev_tex);
    g.prev_frame = u32(-1);
}

// The constants of r3\da_hzb.h for a camera.
void bind_constants(CBackend& cmd, bool on, const Fmatrix& V, const Fmatrix& P)
{
    cmd.set_c("da_hzb", on ? 1.f : 0.f, float(g.cull.levels), float(g.cull.w), float(g.cull.h));
    for (u32 k = 0; k < kLevels; ++k)
        cmd.set_ca("da_hzb_lv", k, g.cull.lv[k]);
    // The camera's world to view rows and the projection's terms (TAA's jitter in _31, _32).
    cmd.set_ca("da_hzb_view", 0, V._11, V._21, V._31, V._41);
    cmd.set_ca("da_hzb_view", 1, V._12, V._22, V._32, V._42);
    cmd.set_ca("da_hzb_view", 2, V._13, V._23, V._33, V._43);
    cmd.set_c("da_hzb_proj", P._11, P._22, P._33, P._43);
    cmd.set_c("da_hzb_proj2", P._31, P._32, -P._43 / P._33, 0.f);
}

// The levels of a w x h area: level 0 at half of it, each next one half the last, rounded up, down to one texel or `most`
// levels; the levels after the first stacked down a column to its right.
bool make_texture(Pyramid& p, u32 w, u32 h, u32 most, gvk::Format format)
{
    release_texture(p);
    u32 lw = (w + 1) / 2, lh = (h + 1) / 2, column = 0;
    const u32 w0 = lw, h0 = lh;
    for (u32 k = 0; k < most; ++k)
    {
        p.lv[k].set(k ? float(w0) : 0.f, k ? float(column) : 0.f, float(lw), float(lh));
        column += k ? lh : 0;
        ++p.levels;
        if (lw == 1 && lh == 1)
            break;
        lw = (lw + 1) / 2;
        lh = (lh + 1) / 2;
    }
    gvk::Texture2DDesc desc{};
    desc.Width = w0 + (w0 + 1) / 2;
    desc.Height = std::max(h0, column);
    desc.MipLevels = desc.ArraySize = 1;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE | gvk::BIND_UNORDERED_ACCESS;
    if (FAILED(HW.pDevice->CreateTexture2D(&desc, nullptr, &p.tex)) ||
        FAILED(HW.pDevice->CreateShaderResourceView(p.tex, nullptr, &p.srv)) ||
        FAILED(HW.pDevice->CreateUnorderedAccessView(p.tex, nullptr, &p.uav)))
    {
        release_texture(p);
        return false;
    }
    return true;
}

bool make_shared()
{
    if (g.count_uav)
        return true;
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
        _RELEASE(g.count_tex);
        return false;
    }
    g.depth.create(kDepthName);
    return true;
}

u32 render_width() { return std::max(Device.dwRenderWidth ? Device.dwRenderWidth : Device.dwWidth, 1u); }
u32 render_height() { return std::max(Device.dwRenderHeight ? Device.dwRenderHeight : Device.dwHeight, 1u); }

// The pyramid of the depth as it stands, by the compute shader `cs`. The texture is made for the render size.
bool build(CBackend& cmd, Pyramid& p, pcstr cs)
{
    // (The timer's brackets are the immediate context's: a build recorded on another list is not timed.)
    CGpuTimerScope gpu(CGpuTimers::HzbBuild, cmd.context_id == HW.IMM_CTX_ID);
    const ref_rt& depth = RImplementation.Target->rt_Render_Depth;
    if (!p.tex || !depth || !depth->pSurface || !make_shared())
        return false;
    // The depth is read where it is, so it leaves the output merger first: an input aliasing a bound output binds as
    // null. Every caller sets its targets again after its compute work.
    cmd.set_ZB(nullptr);
    // (The same surface again is no change: the view stands.)
    g.depth->surface_set(depth->pSurface);
    if (!p.shader)
    {
        CBlender_da_hzb blender(cs);
        string128 name;
        xr_sprintf(name, "r2" DELIMITER "%s", cs);
        p.shader.create(&blender, name);
    }
    SPass& pass = *p.shader->E[0]->passes[0];
    const u32 gx = (u32(p.lv[0].z) + 63) / 64, gy = (u32(p.lv[0].w) + 63) / 64;
    gvk::Context* ctx = HW.get_context(cmd.context_id);
    const UINT initial[2] = {~0u, ~0u};
    gvk::UnorderedAccessView* none[2]{};
    cmd.set_States(pass.state);
    cmd.set_CS(pass.cs);
    cmd.set_Constants(pass.constants);
    cmd.set_Textures(pass.T);
    cmd.set_c("da_hzb_spd", float(p.levels), float(gx * gy), float(p.w), float(p.h));
    for (u32 k = 0; k < kLevels; ++k)
        cmd.set_ca("da_hzb_spd_lv", k, p.lv[k]);
    gvk::UnorderedAccessView* uavs[2] = {p.uav, g.count_uav};
    ctx->CSSetUnorderedAccessViews(0, 2, uavs, initial);
    cmd.Compute(gx, gy, 1);
    ctx->CSSetUnorderedAccessViews(0, 2, none, initial);
    cmd.clear_CS_resources();
    cmd.SRVSManager.Apply(cmd.context_id);
    p.frame = Device.dwFrame;
    return true;
}
} // namespace

bool da_hzb_build(CBackend& cmd)
{
    const u32 w = render_width(), h = render_height();
    if (!g.cull.tex || g.cull.w != w || g.cull.h != h)
    {
        release_previous();
        make_texture(g.cull, w, h, kLevels, gvk::FORMAT_R32_FLOAT);
        g.cull.w = w;
        g.cull.h = h;
    }
    return build(cmd, g.cull, "da_hzb_spd");
}

gvk::ShaderResourceView* da_hzb_range(CBackend& cmd)
{
    if (g.range.frame == Device.dwFrame)
        return g.range.srv;
    const u32 w = render_width(), h = render_height();
    if (!g.range.tex || g.range.w != w || g.range.h != h)
    {
        // Whole cells of the last level, so that a reader works out where a level stands (r3\da_march.h da_march_range).
        constexpr u32 cell = 2u << (kRangeLevels - 1);
        g.range_alias.create(da_hzb_range_name);
        g.range_alias->surface_set(nullptr);
        make_texture(g.range, (w + cell - 1) / cell * cell, (h + cell - 1) / cell * cell, kRangeLevels, gvk::FORMAT_R32G32_FLOAT);
        g.range.w = w;
        g.range.h = h;
        g.range_alias->surface_set(g.range.tex);
    }
    return build(cmd, g.range, "da_hzb_range") ? g.range.srv : nullptr;
}

// One build of the frame for the vegetation stage's cuts, the grass generation and the lamps' test: the first of them
// builds it, or the clusters' second pass has. An older pyramid hides less, never more: the picture is the same.
bool da_hzb_build_stage(CBackend& cmd)
{
    return g.cull.frame == Device.dwFrame || da_hzb_build(cmd);
}

void da_hzb_bind(CBackend& cmd, u32 slot, bool on)
{
    on = on && g.cull.frame == Device.dwFrame;
    bind_constants(cmd, on, Device.mView, Device.mProject);
    cmd.SRVSManager.SetCSResource(slot, on ? g.cull.srv : nullptr);
}

void da_hzb_keep_previous(CBackend& cmd)
{
    if (g.cull.frame != Device.dwFrame)
        return;
    if (!g.prev_tex)
    {
        gvk::Texture2DDesc desc;
        g.cull.tex->GetDesc(&desc);
        desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
        if (FAILED(HW.pDevice->CreateTexture2D(&desc, nullptr, &g.prev_tex)) ||
            FAILED(HW.pDevice->CreateShaderResourceView(g.prev_tex, nullptr, &g.prev_srv)))
        {
            release_previous();
            return;
        }
    }
    HW.get_context(cmd.context_id)->CopyResource(g.prev_tex, g.cull.tex);
    g.prev_frame = Device.dwFrame;
    g.prev_w = g.cull.w;
    g.prev_h = g.cull.h;
    g.prev_view = Device.mView;
    g.prev_project = Device.mProject;
}

bool da_hzb_bind_previous_ready()
{
    const u32 w = render_width(), h = render_height();
    return g.prev_srv && g.prev_frame + 1 == Device.dwFrame && g.prev_w == w && g.prev_h == h && g.cull.w == w &&
        g.cull.h == h;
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
    release_previous();
    for (Pyramid* p : {&g.cull, &g.range})
    {
        release_texture(*p);
        p->shader.destroy();
    }
    for (ref_texture* alias : {&g.range_alias, &g.depth})
    {
        if (*alias)
            (*alias)->surface_set(nullptr);
        ref_texture().swap(*alias);
    }
    _RELEASE(g.count_uav);
    _RELEASE(g.count_tex);
}
} // namespace xray::render

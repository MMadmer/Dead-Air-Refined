// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The interface drawn into a picture for the loading screen's own presenter (xrEngine/da_loading_presenter.h):
// what the game draws of a layer goes into a target of the screen's size twice, over black and over white, and
// the two give back each pixel's colour and alpha - whatever blending the interface used.

#include "stdafx.h"
#include "da_ui_picture.h"
#include "PictureRows.h"
#include "UIRender.h"
#include "xrCore/Tuning.h"

namespace xray::render
{
namespace
{
struct PictureTargets
{
    gvk::Texture2D* target{};
    gvk::RenderTargetView* view{};
    u32 width{}, height{};
    gvk::Texture2D* staging[2]{};
    u32 stagingWidth{}, stagingHeight{};

    void release_target()
    {
        _RELEASE(view);
        _RELEASE(target);
        width = height = 0;
    }
    void release_staging()
    {
        _RELEASE(staging[0]);
        _RELEASE(staging[1]);
        stagingWidth = stagingHeight = 0;
    }
};

PictureTargets targets;
u32 idle_frames{}; // since a picture was drawn

struct KeptPictures
{
    u32 after;

    void Read(const Tuning::Section& in) { in(after, "after"); }
};
const Tuning::Table<KeptPictures> g_kept_pictures{"engine_kept_pictures"};

bool make(u32 w, u32 h, bool stage, gvk::Texture2D*& out)
{
    gvk::Texture2DDesc desc{};
    desc.Width = w;
    desc.Height = h;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = gvk::FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = stage ? gvk::USAGE_STAGING : gvk::USAGE_DEFAULT;
    desc.BindFlags = stage ? 0 : gvk::BIND_RENDER_TARGET;
    desc.CPUAccessFlags = stage ? gvk::CPU_ACCESS_READ : 0;
    return gvk::Succeeded(HW.pDevice->CreateTexture2D(&desc, nullptr, &out));
}
} // namespace

void da_ui_picture_destroy()
{
    targets.release_staging();
    targets.release_target();
}

void da_ui_picture_frame()
{
    if (targets.target && ++idle_frames > g_kept_pictures->after)
        da_ui_picture_destroy();
}

bool CRender::RenderUIPicture(const Irect& rect, const std::function<void()>& draw, xr_vector<u32>& rgba)
{
    const u32 w = Device.dwWidth, h = Device.dwHeight;
    const int left = std::max(rect.lt.x, 0), top = std::max(rect.lt.y, 0);
    const int right = std::min(rect.rb.x, int(w)), bottom = std::min(rect.rb.y, int(h));
    if (right <= left || bottom <= top)
        return false;
    const u32 pw = u32(right - left), ph = u32(bottom - top);
    idle_frames = 0;

    if (targets.width != w || targets.height != h)
    {
        targets.release_target();
        if (!make(w, h, false, targets.target) || gvk::Failed(HW.pDevice->CreateRenderTargetView(targets.target, nullptr, &targets.view)))
        {
            targets.release_target();
            return false;
        }
        targets.width = w;
        targets.height = h;
    }
    if (targets.stagingWidth < pw || targets.stagingHeight < ph)
    {
        targets.release_staging();
        const u32 sw = std::max(pw, w / 2), sh = std::max(ph, h / 2);
        if (!make(sw, sh, true, targets.staging[0]) || !make(sw, sh, true, targets.staging[1]))
        {
            targets.release_staging();
            return false;
        }
        targets.stagingWidth = sw;
        targets.stagingHeight = sh;
    }

    UIRenderImpl.Flush();
    auto* context = HW.get_context(CHW::IMM_CTX_ID);
    const gvk::Box box{ u32(left), u32(top), 0, u32(right), u32(bottom), 1 };
    for (u32 pass = 0; pass < 2; ++pass)
    {
        const float c = pass ? 1.f : 0.f;
        Target->u_setrt(RCache, w, h, targets.view, nullptr, nullptr, nullptr);
        RCache.ClearRT(targets.view, Fcolor(c, c, c, 0.f));
        draw();
        UIRenderImpl.Flush();
        context->CopySubresourceRegion(targets.staging[pass], 0, 0, 0, 0, targets.target, 0, &box);
    }
    Target->u_setrt(RCache, w, h, Target->get_base_rt(), nullptr, nullptr, Target->get_base_zb());

    gvk::MappedSubresource over[2]{};
    const bool mapped0 = gvk::Succeeded(context->Map(targets.staging[0], 0, gvk::MAP_READ, 0, &over[0]));
    const bool mapped1 = mapped0 && gvk::Succeeded(context->Map(targets.staging[1], 0, gvk::MAP_READ, 0, &over[1]));
    if (mapped1)
    {
        rgba.resize(size_t(pw) * ph);
        const auto row = [&](u32 pass, u32 y) {
            return reinterpret_cast<const u32*>(static_cast<const u8*>(over[pass].pData) + size_t(y) * over[pass].RowPitch);
        };
        for (u32 y = 0; y < ph; ++y)
            simd::pictures->part(row(0, y), row(1, y), &rgba[size_t(y) * pw], pw);
    }
    if (mapped1)
        context->Unmap(targets.staging[1], 0);
    if (mapped0)
        context->Unmap(targets.staging[0], 0);
    return mapped1;
}
} // namespace xray::render

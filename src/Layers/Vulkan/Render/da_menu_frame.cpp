// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "da_menu_frame.h"

namespace xray::render
{
namespace
{
bool requested = false;
ref_texture frame;
gvk::Texture2D* surface = nullptr;

// The frame halved down to a 32nd: a wide blur reads a small level with few samples (da_game_frame.ps).
constexpr u32 Levels = 6;
} // namespace

void da_menu_frame_request() { requested = true; }

void da_menu_frame_capture()
{
    if (!requested)
        return;
    requested = false;

    gvk::Resource* resource = nullptr;
    RImplementation.Target->get_base_rt()->GetResource(&resource);
    if (!resource)
        return;
    gvk::Texture2D* source = static_cast<gvk::Texture2D*>(resource);
    gvk::Texture2DDesc desc;
    source->GetDesc(&desc);

    // A surface of the frame's own size and format, made again when the screen changed.
    gvk::Texture2DDesc have{};
    if (surface)
        surface->GetDesc(&have);
    if (!surface || have.Width != desc.Width || have.Height != desc.Height || have.Format != desc.Format)
    {
        gvk::Texture2DDesc copy = desc;
        copy.MipLevels = Levels;
        copy.ArraySize = 1;
        copy.SampleDesc.Count = 1;
        copy.SampleDesc.Quality = 0;
        copy.Usage = gvk::USAGE_DEFAULT;
        copy.BindFlags = gvk::BIND_SHADER_RESOURCE;
        copy.CPUAccessFlags = 0;
        copy.MiscFlags = 0;
        gvk::Texture2D* made = nullptr;
        if (gvk::Failed(HW.pDevice->CreateTexture2D(&copy, nullptr, &made)))
        {
            Msg("! [menu] no copy of the game's frame (format %u)", u32(desc.Format));
            _RELEASE(resource);
            return;
        }
        _RELEASE(surface);
        surface = made;
        if (!frame)
            frame.create("$user$game_frame");
        frame->surface_set(surface);
    }
    auto* context = HW.get_context(CHW::IMM_CTX_ID);
    context->CopySubresourceRegion(surface, 0, 0, 0, 0, source, 0, nullptr);
    context->GenerateMips(surface);
    _RELEASE(resource);
}

void da_menu_frame_destroy()
{
    requested = false;
    frame.destroy();
    _RELEASE(surface);
}
} // namespace xray::render

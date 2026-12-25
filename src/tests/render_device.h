// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The renderer's device without the renderer and without a window, on the first adapter that runs it: HW holds it, null
// when none does.
#pragma once

#include "Layers/Vulkan/Core/gvk_commands.h"
#include "Layers/Vulkan/Core/gvk_system.h"
#include "Layers/Vulkan/Core/vk_api.h"

#include <SDL3/SDL.h>

namespace tests
{
struct RenderDevice
{
    gvk::Context*& context = xray::render::HW.d3d_contexts_pool[xray::render::CHW::IMM_CTX_ID];

    explicit RenderDevice(void (*const with)(gvk::DeviceCreateInfo& info) = nullptr)
    {
        // The layer asks the window system what a surface needs.
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
        CHECK(SDL_InitSubSystem(SDL_INIT_VIDEO), "%s", SDL_GetError());
        for (const gvk::AdapterDesc& adapter : gvk::Adapters())
        {
            gvk::DeviceCreateInfo info;
            info.adapter = adapter.Id;
            info.log = [](const char* line) { printf("    %s\n", line); };
            info.presentQueues = 2;
            if (with)
                with(info);
            if (gvk::Succeeded(gvk::CreateDevice(info, &xray::render::HW.pDevice, &context, &xray::render::HW.FeatureLevel)))
            {
                printf("    on %s\n", adapter.Description);
                return;
            }
        }
    }
    ~RenderDevice()
    {
        if (context)
            gvk::Flush(context, true);
        _RELEASE(context);
        _RELEASE(xray::render::HW.pDevice);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
    RenderDevice(const RenderDevice&) = delete;
    RenderDevice& operator=(const RenderDevice&) = delete;
};
} // namespace tests

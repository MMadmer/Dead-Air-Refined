// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The libraries of the AMD FSR SDK (da_ffx_vk.h).

#include "stdafx.h"

#include "Layers/Vulkan/Core/gvk_interop.h"
#include "Layers/Vulkan/Platform/da_ffx_vk.h"
#include "Layers/Vulkan/Deferred/da_streamline.h"
#include "xrCore/Platform/Library.h"
#include "xrCore/Platform/System.h"

namespace xray::render
{
namespace
{
// The loader, loaded once and never unloaded (contexts and their threads may outlive any owner). Null when it is
// missing or incomplete: FSR is off then.
const ffxFunctions* load_runtime()
{
    static ffxFunctions functions{};
    static const ffxFunctions* loaded = []() -> const ffxFunctions* {
        const Platform::Library runtime = Platform::Library::beside_program("amd_fidelityfx_loader_vk.dll");
        if (!runtime)
        {
            Msg("~ [FFX] amd_fidelityfx_loader_vk.dll cannot be loaded (%s): AMD FSR is off on Vulkan",
                Platform::error_text(Platform::last_error()).c_str());
            return nullptr;
        }
        runtime.stay_loaded();
        functions.CreateContext = runtime.find<PfnFfxCreateContext>("ffxCreateContext");
        functions.DestroyContext = runtime.find<PfnFfxDestroyContext>("ffxDestroyContext");
        functions.Configure = runtime.find<PfnFfxConfigure>("ffxConfigure");
        functions.Query = runtime.find<PfnFfxQuery>("ffxQuery");
        functions.Dispatch = runtime.find<PfnFfxDispatch>("ffxDispatch");
        if (!functions.CreateContext || !functions.DestroyContext || !functions.Query || !functions.Dispatch)
        {
            Msg("! [FFX] amd_fidelityfx_loader_vk.dll lacks ffx-api entry points: AMD FSR is off on Vulkan");
            return nullptr;
        }
        Msg("* [FFX] AMD FSR SDK Vulkan loader ready");
        return &functions;
    }();
    return loaded;
}
} // namespace

const ffxFunctions* da_ffx_vk() { return load_runtime(); }

void da_ffx_vk_route_swapchain()
{
    static bool routed = false;
    if (routed || !load_runtime())
        return;
    routed = true;
    // The loader loads the same file by the same name later and gets this library.
    const Platform::Library frames = Platform::Library::beside_program("amd_fidelityfx_framegeneration_vk.dll");
    if (!frames)
        return;
    frames.stay_loaded();
    constexpr pcstr vulkan = "vulkan-1.dll";
    const u32 waits = frames.redirect_calls(vulkan, [](pcstr name) { return gvk::SdkWaitFunction(HW.pDevice, name); });
    // Its presenter thread's presents and chains wait their turn with every other of the process
    const u32 calls = frames.redirect_calls(vulkan, [](pcstr name) -> void* {
        static constexpr pcstr names[] = {"vkCreateSwapchainKHR", "vkDestroySwapchainKHR", "vkGetSwapchainImagesKHR",
            "vkAcquireNextImageKHR", "vkQueuePresentKHR"};
        if (std::ranges::none_of(names, [&](pcstr known) { return !xr_strcmp(known, name); }))
            return nullptr;
        void* const gated = gvk::SwapChainGateFunction(HW.pDevice, name);
        return gated ? gated : da_streamline_vk_device_proc(name);
    });
    if (calls)
        Msg("* [FFX] the runtime's swap chain calls go through the layer's gate or Streamline (%u)", calls);
    if (waits)
        Msg("* [FFX] the runtime's idle waits are the layer's (%u)", waits);
}
} // namespace xray::render

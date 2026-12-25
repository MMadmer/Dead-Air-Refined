// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ffx-api runtime of the Vulkan module (da_ffx_vk.h).

#include "stdafx.h"

#include "da_ffx_vk.h"
#include "Layers/Vulkan/Core/gvk_interop.h"
#include "da_streamline.h"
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

PFN_vkGetDeviceProcAddr s_device_proc{};

void VKAPI_PTR fsr_no_label(VkCommandBuffer, const VkDebugUtilsLabelEXT*) {}
void VKAPI_PTR fsr_no_label_end(VkCommandBuffer) {}

// ffx-api asks for extension aliases of core entry points (vkGetBufferMemoryRequirements2KHR) and for debug labels;
// a Vulkan 1.3 device without those extensions enabled answers null, which ffx-api calls through. The core name
// is tried next, and labels fall back to no-ops.
PFN_vkVoidFunction VKAPI_PTR fsr_device_proc(VkDevice device, const char* name)
{
    // Its idle waits are the layer's: no lock held while they wait (gvk::SdkWaitFunction). Its presents and swap
    // chain changes go behind the process's gate (gvk::SwapChainGateFunction), however it asks for them.
    if (void* wait = gvk::SdkWaitFunction(HW.pDevice, name))
        return reinterpret_cast<PFN_vkVoidFunction>(wait);
    if (void* gated = gvk::SwapChainGateFunction(HW.pDevice, name))
        return reinterpret_cast<PFN_vkVoidFunction>(gated);
    if (const PFN_vkVoidFunction f = s_device_proc(device, name))
        return f;
    const size_t length = xr_strlen(name);
    string128 core;
    if (length > 3 && length < sizeof(core) && (!xr_strcmp(name + length - 3, "KHR") || !xr_strcmp(name + length - 3, "EXT")))
    {
        xr_strcpy(core, name);
        core[length - 3] = 0;
        if (const PFN_vkVoidFunction f = s_device_proc(device, core))
            return f;
    }
    if (!xr_strcmp(name, "vkCmdBeginDebugUtilsLabelEXT") || !xr_strcmp(name, "vkCmdInsertDebugUtilsLabelEXT"))
        return reinterpret_cast<PFN_vkVoidFunction>(&fsr_no_label);
    if (!xr_strcmp(name, "vkCmdEndDebugUtilsLabelEXT"))
        return reinterpret_cast<PFN_vkVoidFunction>(&fsr_no_label_end);
    // AMD-only entry points (buffer markers) are optional to ffx-api.
    if (length <= 3 || xr_strcmp(name + length - 3, "AMD"))
        Msg("~ [FSR] %s is not available on the device", name);
    return nullptr;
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

PFN_vkGetDeviceProcAddr da_ffx_vk_device_proc()
{
    if (!s_device_proc)
    {
        gvk::NativeDeviceInfo device;
        void* proc = nullptr;
        if (!HW.pDevice || !gvk::GetNativeDevice(HW.pDevice, device, &proc) || !proc)
            return nullptr;
        s_device_proc = reinterpret_cast<PFN_vkGetDeviceProcAddr>(proc);
    }
    return &fsr_device_proc;
}
} // namespace xray::render

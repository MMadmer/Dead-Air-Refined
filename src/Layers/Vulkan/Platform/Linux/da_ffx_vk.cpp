// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The AMD FSR SDK built into the program (da_ffx_vk.h): AMD has no library of it for Linux.

#include "stdafx.h"

#include "Layers/Vulkan/Deferred/da_ffx_vk.h"
#include "Layers/Vulkan/Deferred/da_streamline.h"
#include "Layers/Vulkan/Platform/Surface.h"
#include "xrCore/Platform/Library.h"

#include <ffx_vulkan.h>

namespace xray::render
{
namespace
{
// The sources call Vulkan by its names, the swap chain of the frame generation among them: they get the layer's gate and
// waits by the same function as a context does.
bool give_vulkan_calls()
{
    const Platform::Library vulkan(Platform::vulkan_library());
    const auto instanceProc = vulkan.find<PFN_vkGetInstanceProcAddr>("vkGetInstanceProcAddr");
    const PFN_vkGetDeviceProcAddr deviceProc = da_ffx_vk_device_proc();
    gvk::NativeDeviceInfo device;
    if (!instanceProc || !deviceProc || !gvk::GetNativeDevice(HW.pDevice, device, nullptr))
        return false;
    pcstr missing = nullptr;
    if (ffxSetVulkanCalls(static_cast<VkInstance>(device.instance), instanceProc, static_cast<VkDevice>(device.device), deviceProc, missing))
        return true;
    Msg("! [FFX] the device has no %s: AMD FSR is off", missing);
    return false;
}
} // namespace

const ffxFunctions* da_ffx_vk()
{
    static constexpr ffxFunctions functions{
        &ffxCreateContext, &ffxDestroyContext, &ffxConfigure, &ffxQuery, &ffxDispatch };
    if (!HW.pDevice)
        return &functions;
    static const bool ready = give_vulkan_calls();
    return ready ? &functions : nullptr;
}

void da_ffx_vk_route_swapchain() {}
} // namespace xray::render

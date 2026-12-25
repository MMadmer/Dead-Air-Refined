// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the ffx-api of either system is given (da_ffx_vk.h).

#include "stdafx.h"

#include "da_ffx_vk.h"
#include "da_streamline.h"
#include "xrCore/Platform/WideText.h"

namespace xray::render
{
namespace
{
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

void da_ffx_vk_message(pcstr feature, u32 type, const wchar_t* message)
{
    Msg("%s [%s] %s", type == FFX_API_MESSAGE_TYPE_ERROR ? "!" : "~", feature, Platform::Narrow(message).c_str());
}
} // namespace xray::render

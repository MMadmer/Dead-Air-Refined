// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "vulkan_calls.h"

#include "include/ffx_vulkan.h"

#define FFX_DEFINE_CALL(name) PFN_##name name;
FFX_INSTANCE_CALLS(FFX_DEFINE_CALL)
FFX_DEVICE_CALLS(FFX_DEFINE_CALL)
#undef FFX_DEFINE_CALL

bool ffxSetVulkanCalls(const VkInstance instance, const PFN_vkGetInstanceProcAddr instanceCalls, const VkDevice device,
    const PFN_vkGetDeviceProcAddr deviceCalls, const char*& missing)
{
    missing = nullptr;
#define FFX_SET_INSTANCE_CALL(name) \
    if (name = reinterpret_cast<PFN_##name>(instanceCalls(instance, #name)); !name) \
        missing = #name;
    FFX_INSTANCE_CALLS(FFX_SET_INSTANCE_CALL)
#undef FFX_SET_INSTANCE_CALL
#define FFX_SET_DEVICE_CALL(name) \
    if (name = reinterpret_cast<PFN_##name>(deviceCalls(device, #name)); !name) \
        missing = #name;
    FFX_DEVICE_CALLS(FFX_SET_DEVICE_CALL)
#undef FFX_SET_DEVICE_CALL
    return !missing;
}

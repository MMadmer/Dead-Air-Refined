// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What this build of the FSR SDK asks of the program beside the ffx-api.
#pragma once

#include <vulkan/vulkan.h>

// Gives the sources the functions of Vulkan they call by name, before the first call of the ffx-api. False: one of them
// is not there, and `missing` is its name.
bool ffxSetVulkanCalls(VkInstance instance, PFN_vkGetInstanceProcAddr instanceCalls, VkDevice device,
    PFN_vkGetDeviceProcAddr deviceCalls, const char*& missing);

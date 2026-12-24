// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Intel XeSS Super Resolution's runtime (Externals/xess/README.md): libxess.dll, loaded by the absolute path next to the
// executable. The entry points are taken by name, so a missing DLL only leaves XeSS out.
#pragma once

#include "Layers/Vulkan/Platform/da_xess_vk.h"

#include <xess/xess.h>
#include <vulkan/vulkan.h>
#include <xess/xess_vk.h>

namespace xray::render
{
struct DaXess
{
    decltype(&xessGetVersion) GetVersion{};
    decltype(&xessDestroyContext) DestroyContext{};
    decltype(&xessSetVelocityScale) SetVelocityScale{};
    decltype(&xessSetJitterScale) SetJitterScale{};
    decltype(&xessSetLoggingCallback) SetLoggingCallback{};
    decltype(&xessIsOptimalDriver) IsOptimalDriver{};
    decltype(&xessVKCreateContext) CreateContext{};
    decltype(&xessVKInit) Init{};
    decltype(&xessVKExecute) Execute{};
    decltype(&xessVKGetRequiredInstanceExtensions) RequiredInstanceExtensions{};
    decltype(&xessVKGetRequiredDeviceExtensions) RequiredDeviceExtensions{};
    decltype(&xessVKGetRequiredDeviceFeatures) RequiredDeviceFeatures{};
    xess_version_t version{};
};

// The module's runtime, loaded when asked for; null when its DLL is missing or incomplete.
const DaXess* da_xess();
// What r__xess's token value asks for: 1 native AA, 2 ultra quality plus, 3 ultra quality, 4 quality, 5 balanced,
// 6 performance, 7 ultra performance.
xess_quality_settings_t da_xess_quality(int quality);
} // namespace xray::render

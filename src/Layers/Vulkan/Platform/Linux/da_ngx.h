// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// NVIDIA NGX, what DLSS is called through where there is no Streamline (da_nvidia.cpp, da_upscaler_dlss_ngx.cpp). Its
// calls are made one at a time, under da_streamline_serial().
#pragma once

#include "Layers/Vulkan/Platform/Surface.h"

#include <nvsdk_ngx_helpers.h>
#include <nvsdk_ngx_helpers_vk.h>

namespace xray::render
{
// What the driver answered of its abilities, and what a feature is made and run with; null while DLSS is not offered.
NVSDK_NGX_Parameter* da_ngx_parameters();
VkDevice da_ngx_device();
// Says in the log what NGX answered to a call.
void da_ngx_report(pcstr what, NVSDK_NGX_Result result);
} // namespace xray::render

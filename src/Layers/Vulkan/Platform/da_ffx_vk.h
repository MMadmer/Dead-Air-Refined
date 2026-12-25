// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ffx-api of the AMD FSR SDK 2.4 (Externals/fidelityfx-sdk/README.md), shared by FSR upscaling
// (da_upscaler_fsr_vk.cpp) and FSR frame generation (da_framegen_fsr_vk.cpp). On Windows it is AMD's signed libraries,
// whose loader picks FSR 4.1 on RX 6000 and newer and FSR 3.1.6 elsewhere (Platform/Windows/da_ffx_vk.cpp); on Linux
// it is built into the program out of AMD's sources, FSR 3.1 alone (Platform/Linux/da_ffx_vk.cpp).
#pragma once

#include <vulkan/vulkan.h>
#include <ffx_api.h>
#include <ffx_api_loader.h>

namespace xray::render
{
// The entry points, null where the system has none of them: FSR is off then.
const ffxFunctions* da_ffx_vk();

// The frame generation makes, presents and destroys its swap chains by calls of Vulkan's own names. They are led to
// the layer's: its gate of the presents and its idle waits (gvk::SwapChainGateFunction, gvk::SdkWaitFunction), and on
// Windows to Streamline's interposer where that runs. Asked for before the first swap chain.
void da_ffx_vk_route_swapchain();

// The vkGetDeviceProcAddr an ffx-api backend gets: the layer's, with the core names of extension aliases.
// Null without a Vulkan device.
PFN_vkGetDeviceProcAddr da_ffx_vk_device_proc();

// A message of the SDK into the log, under the name of the feature it speaks of.
void da_ffx_vk_message(pcstr feature, u32 type, const wchar_t* message);
} // namespace xray::render

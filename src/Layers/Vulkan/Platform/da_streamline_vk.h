// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What NVIDIA Streamline needs of the device the renderer makes, and what the device takes of it: the core of the
// renderer's use of it is Deferred/da_streamline.h, its code Platform/Windows/da_streamline.cpp. Elsewhere it asks for
// nothing and is not there.
#pragma once

#include "Layers/Vulkan/Core/gvk_interop.h"

namespace xray::render
{
// Begins to verify and load sl.interposer.dll next to the executable and to run slInit for this adapter, on a thread
// of its own. Before the device exists. -no_streamline skips it.
void da_streamline_init(const gvk::AdapterDesc& desc);
// gvk::DeviceCreateInfo hooks (manual hooking): what DLSS needs the instance and the device to have, asked
// before either exists (known from an earlier start with the same driver, else slInit is waited for), then
// slSetVulkanInfo on the native objects, now or once slInit is over.
void da_streamline_vk_requirements(gvk::ExternalRequirements& out);
// What NVIDIA's SDK asks of the device once the card is chosen: all of it, or DLSS is left out (gvk::DeviceCreateInfo).
void da_streamline_vk_device_extensions(void* instance, void* physical_device, std::vector<const char*>& out);
void da_streamline_vk_instance_created(); // slInit makes an instance of its own: not beside the game's
void da_streamline_vk_device_created(const gvk::NativeDeviceInfo& device);
// Streamline's entry points (the interposer's exports) for the calls it has to see: the swap chain's
// (every present) and image creation (the formats of the images it is handed). Null without Streamline.
void* da_streamline_vk_device_proc(const char* name);
// slShutdown: before the swap chain and the device are released.
void da_streamline_shutdown();
// The window procedure of the game window: PC latency pings arrive as a window message.
void da_streamline_window_message(u32 message);
} // namespace xray::render

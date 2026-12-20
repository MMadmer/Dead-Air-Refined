// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// NVIDIA Streamline 2.14.16 (docs/dead-air/DX12_RENDERER.md, 1): the core both renderer modules
// share - loading the signed interposer, slInit in manual-hooking mode, the device and swap chain
// hand-over, one frame token per frame, the Reflex/PCL latency markers, and what the adapter runs
// (DLSS, DLSS frame generation, Reflex). Everything is optional: a missing or unsigned DLL, a
// non-NVIDIA adapter or a failed slInit leave Streamline off and the game runs without it.
// The SDK-typed part for the DLSS backends is da_streamline_sl.h.
#pragma once

#include "xrEngine/Render.h"

#include "Layers/Vulkan/Core/vk_api.h"

#include <mutex>

namespace xray::render::RENDER_NAMESPACE
{
// ---- device lifetime (HW.cpp, global CHW only) ---------------------------------------------

// Verifies and loads sl.interposer.dll next to the executable and runs slInit for this adapter.
// Before the device exists. -no_streamline skips it.
void da_streamline_init(const gvk::AdapterDesc& desc);
// gvk::DeviceCreateInfo hooks (manual hooking): what DLSS needs the instance and the device to have, asked
// before either exists, then slSetVulkanInfo on the native objects.
void da_streamline_vk_requirements(gvk::ExternalRequirements& out);
void da_streamline_vk_device_created(const gvk::NativeDeviceInfo& device);
// Streamline's entry points (the interposer's exports) for the calls it has to see: the swap chain's
// (every present) and image creation (the formats of the images it is handed). Null without Streamline.
void* da_streamline_vk_device_proc(const char* name);
// slShutdown: before the swap chain and the device are released.
void da_streamline_shutdown();
// After they are released (the Direct3D 12 device proxy goes last).
void da_streamline_device_released();
// The window procedure of the game window: PC latency pings arrive as a window message.
void da_streamline_window_message(UINT message);

// ---- the frame loop ------------------------------------------------------------------------

void da_streamline_frame_marker(IRender::FrameMarker marker);
// true = Reflex applies the frame limit (frame generation runs) and the engine's limiter must not.
bool da_streamline_frame_limit(u32 fpsLimit);

// ---- what the adapter runs (after the device exists) ----------------------------------------

bool da_streamline_active();   // slSetVulkanInfo succeeded
// Streamline's calls it does not state thread safe (a feature's options and optimal settings, its evaluate, its
// release) are made one at a time, under this: the evaluate runs on the thread that records the immediate context
// while the game thread is free to ask the others.
std::mutex& da_streamline_serial();
bool da_streamline_dlss();     // DLSS Super Resolution / DLAA
bool da_streamline_dlssg();    // DLSS frame generation
bool da_streamline_dlssg_next_start(); // it runs once the game is started with it chosen
u32 da_streamline_dlssg_max(); // frames it can generate per rendered frame (1 = 2x, 5 = 6x), 0 = none
bool da_streamline_hags();     // hardware-accelerated GPU scheduling is on for the adapter

// ---- frame generation (da_framegen_dlss_vk.cpp) -----------------------------------------------

// The DLSS frame generation plugin in or out of Streamline. Only between two swap chains: it takes over the ones
// made while it is loaded. False: it could not be done.
bool da_streamline_dlssg_load(bool loaded);
// Reflex low-latency mode and its frame limiter: on while DLSS frame generation runs. `refreshRate`: what vsync, when
// the player has it on, limits the frames to meanwhile (0: nothing).
void da_streamline_low_latency(bool on, u32 refreshRate = 0);
} // namespace xray::render::RENDER_NAMESPACE

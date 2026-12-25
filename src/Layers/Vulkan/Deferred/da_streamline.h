// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// NVIDIA's side of the renderer. On Linux there is no Streamline, and Platform/Linux/da_nvidia.cpp answers with NGX and
// the driver's own low latency extension; the rest of this account is of Windows.
//
// NVIDIA Streamline 2.14.16: the core of the renderer's use of it - loading the signed interposer, slInit in
// manual-hooking mode, the device and swap chain hand-over, one frame token per frame, the Reflex/PCL latency markers,
// and what the adapter runs (DLSS, DLSS frame generation, Reflex). Everything is optional: a missing or unsigned DLL,
// a non-NVIDIA adapter or a failed slInit leave Streamline off and the game runs without it.
// slInit takes seconds: it runs beside the start of the game and is waited for by the first who needs its answer.
// The SDK-typed part for the DLSS backends is da_streamline_sl.h.
#pragma once

#include "xrEngine/Render.h"

#include "Layers/Vulkan/Core/vk_api.h"

#include <mutex>

namespace xray::render
{
// Identifies the game to NVIDIA's services (OTA model updates, driver profiles). Never change it.
constexpr pcstr da_nvidia_project_id = "5b0c3f7e-8a21-4d6b-9e44-2f7d1c9a6e38";

// ---- device lifetime (HW.cpp, global CHW only) ---------------------------------------------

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

// ---- the frame loop ------------------------------------------------------------------------

void da_streamline_frame_marker(IRender::FrameMarker marker);
// The display's refresh rate while DLSS frame generation runs and the player has vsync on: the plugin takes no vsync
// on Vulkan. 0: nothing to hold.
u32 da_streamline_vsync_limit();

// ---- what the adapter runs (after the device exists) ----------------------------------------

bool da_streamline_active();   // slSetVulkanInfo succeeded
// Streamline's calls it does not state thread safe (a feature's options and optimal settings, its evaluate, its
// release) are made one at a time, under this: the evaluate runs on the thread that records the immediate context
// while the game thread is free to ask the others.
std::mutex& da_streamline_serial();
bool da_streamline_starting(); // slInit is still running: what needs its answer waits for it
bool da_streamline_dlss();     // DLSS Super Resolution / DLAA
bool da_streamline_rtx_20_or_30(); // the GPU is a GeForce RTX 20 or 30
// The same without waiting: while slInit runs, what the last start with this driver answered.
bool da_streamline_dlss_expected();
// The render size DLSS chose for this display and quality in the last start; only while slInit runs.
bool da_streamline_dlss_size(int quality, u32 displayW, u32 displayH, u32& renderW, u32& renderH);
void da_streamline_dlss_keep_size(int quality, u32 displayW, u32 displayH, u32 renderW, u32 renderH);
bool da_streamline_dlssg();    // DLSS frame generation
bool da_streamline_dlssg_next_start(); // it runs once the game is started with it chosen
u32 da_streamline_dlssg_max(); // frames it can generate per rendered frame (1 = 2x, 5 = 6x), 0 = none
bool da_streamline_hags();     // hardware-accelerated GPU scheduling is on for the adapter
bool da_streamline_reflex();   // Reflex: the low latency mode, with boost

// ---- frame generation (da_framegen_dlss_vk.cpp) -----------------------------------------------

// The DLSS frame generation plugin in or out of Streamline. Only between two swap chains: it takes over the ones
// made while it is loaded. False: it could not be done.
bool da_streamline_dlssg_load(bool loaded);
// While DLSS frame generation runs it needs Reflex's low latency mode, whatever the player chose. `refreshRate`: of
// the display (da_streamline_vsync_limit; 0: unknown).
void da_streamline_dlssg_pacing(bool on, u32 refreshRate = 0);

// ---- the low latency mode (da_low_latency.cpp) -------------------------------------------------

// The player's choice for Reflex, taken over as the next frame starts. Switching it touches neither the swap chain
// nor the device: the plugin and what the device needs for it are there from the start of the game.
void da_streamline_low_latency(bool on, bool boost);
} // namespace xray::render

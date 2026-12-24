// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// NVIDIA Streamline (DLSS, Reflex) and Intel XeSS come for Windows alone, and AMD's FSR for Vulkan as well: here they ask
// for nothing and nothing of them is offered.
#include "stdafx.h"

#include "Layers/Vulkan/Deferred/da_streamline.h"
#include "Layers/Vulkan/Platform/da_xess_vk.h"

namespace xray::render
{
void da_streamline_init(const gvk::AdapterDesc&) {}
void da_streamline_vk_requirements(gvk::ExternalRequirements&) {}
void da_streamline_vk_instance_created() {}
void da_streamline_vk_device_created(const gvk::NativeDeviceInfo&) {}
void* da_streamline_vk_device_proc(const char*) { return nullptr; }
void da_streamline_shutdown() {}
void da_streamline_window_message(u32) {}

void da_streamline_frame_marker(IRender::FrameMarker) {}
u32 da_streamline_vsync_limit() { return 0; }

bool da_streamline_active() { return false; }
std::mutex& da_streamline_serial()
{
    static std::mutex serial;
    return serial;
}
bool da_streamline_starting() { return false; }
bool da_streamline_dlss() { return false; }
bool da_streamline_rtx_20_or_30() { return false; }
bool da_streamline_dlss_expected() { return false; }
bool da_streamline_dlss_size(int, u32, u32, u32&, u32&) { return false; }
void da_streamline_dlss_keep_size(int, u32, u32, u32, u32) {}
bool da_streamline_dlssg() { return false; }
bool da_streamline_dlssg_next_start() { return false; }
u32 da_streamline_dlssg_max() { return 0; }
bool da_streamline_hags() { return false; }
bool da_streamline_reflex() { return false; }

bool da_streamline_dlssg_load(bool loaded) { return !loaded; }
void da_streamline_dlssg_pacing(bool, u32) {}
void da_streamline_low_latency(bool, bool) {}

void da_xess_vk_instance_extensions(std::vector<const char*>&) {}
void da_xess_vk_device_extensions(void*, void*, std::vector<const char*>&) {}
void* da_xess_vk_device_features(void*, void*, void* features2) { return features2; }
bool da_xess_vk_device_ready() { return false; }
void da_xess_unload() {}
} // namespace xray::render

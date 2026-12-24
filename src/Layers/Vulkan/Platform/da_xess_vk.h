// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What Intel XeSS needs of the device the renderer makes. Its runtime comes for Windows alone
// (Platform/Windows/da_xess.cpp); elsewhere it asks for nothing and is not offered.
#pragma once

#include <vector>

namespace xray::render
{
// The instance extensions XeSS needs (before the instance exists) and the device extensions and features (between
// the physical device's choice and vkCreateDevice), merged into the layer's own: HW.cpp hands these to
// gvk::CreateDevice next to Streamline's.
void da_xess_vk_instance_extensions(std::vector<const char*>& out);
void da_xess_vk_device_extensions(void* instance, void* physicalDevice, std::vector<const char*>& out);
// Writes XeSS's features into the chain; the chain's head (null: XeSS cannot run on this device).
void* da_xess_vk_device_features(void* instance, void* physicalDevice, void* features2);
// Whether this device was made with what XeSS asked for (else it cannot run on it).
bool da_xess_vk_device_ready();
// Unloads the runtime (it takes over seventy megabytes): for when no context is alive and XeSS is not the chosen upscaler.
void da_xess_unload();
} // namespace xray::render

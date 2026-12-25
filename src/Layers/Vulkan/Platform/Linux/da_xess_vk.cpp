// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Intel XeSS comes for Windows alone: here it asks for nothing and is not offered.
#include "stdafx.h"

#include "Layers/Vulkan/Platform/da_xess_vk.h"

namespace xray::render
{
void da_xess_vk_instance_extensions(std::vector<const char*>&) {}
void da_xess_vk_device_extensions(void*, void*, std::vector<const char*>&) {}
void* da_xess_vk_device_features(void*, void*, void* features2) { return features2; }
bool da_xess_vk_device_ready() { return false; }
void da_xess_unload() {}
} // namespace xray::render

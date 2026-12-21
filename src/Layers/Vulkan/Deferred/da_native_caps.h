// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The device's capabilities beyond the base feature set: CHW::native after the device exists and the
// keys they give r__caps. The -vk_no_* switches (Backend/HW.cpp) take a capability away from the device.
#pragma once

namespace xray::render::RENDER_NAMESPACE
{
// Fills HW.native once the device exists (CHW::CreateDevice).
void da_native_caps_on_device(gvk::Device* device);
} // namespace xray::render::RENDER_NAMESPACE

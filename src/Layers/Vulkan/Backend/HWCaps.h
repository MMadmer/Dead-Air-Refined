#pragma once

namespace xray::render
{
// What differs between the devices the renderer runs on; the rest is Vulkan 1.3's floor.
struct CHWCaps
{
    u32 id_vendor{};
    u32 id_device{};

    gvk::LegacyFormat fTarget{};
    gvk::LegacyFormat fDepth{};
};

// The constant registers a shader of the engine addresses.
inline constexpr u32 VertexConstantRegisters = 256;
} // namespace xray::render

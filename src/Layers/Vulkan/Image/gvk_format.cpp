// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Format table of the image library: names, classes, bits per pixel, pitches. The layout rules are the ones
// DirectXTex's ComputePitch applies (byte-aligned rows, whole 4x4 blocks), which the engine's texture loader
// relied on.
#include "gvk_image.h"

#include <algorithm>

namespace gvk::image
{
namespace
{
constexpr uint32_t raw(Format format) noexcept
{
    return static_cast<uint32_t>(format);
}
}  // namespace

const char* format_name(Format format) noexcept
{
    switch (format)
    {
    case Format::Unknown: return "Unknown";
#define GVK_IMAGE_FORMAT_CASE(name, value) \
    case Format::name: return #name;
        GVK_IMAGE_FORMATS(GVK_IMAGE_FORMAT_CASE)
#undef GVK_IMAGE_FORMAT_CASE
    }
    return "Unknown";
}

bool is_valid(Format format) noexcept
{
    switch (format)
    {
    case Format::Unknown: return false;
#define GVK_IMAGE_FORMAT_VALID(name, value) \
    case Format::name: return true;
        GVK_IMAGE_FORMATS(GVK_IMAGE_FORMAT_VALID)
#undef GVK_IMAGE_FORMAT_VALID
    }
    return false;
}

bool is_compressed(Format format) noexcept
{
    const uint32_t value = raw(format);
    return (value >= 70 && value <= 84) || (value >= 94 && value <= 99);
}

bool is_packed(Format format) noexcept
{
    switch (format)
    {
    case Format::R8G8_B8G8_Unorm:
    case Format::G8R8_G8B8_Unorm:
    case Format::YUY2:
    case Format::Y210:
    case Format::Y216: return true;
    default: return false;
    }
}

bool is_planar_or_video(Format format) noexcept
{
    const uint32_t value = raw(format);
    return value >= 100 && value <= 114 && format != Format::YUY2;
}

bool is_typeless(Format format) noexcept
{
    switch (format)
    {
    case Format::R32G32B32A32_Typeless:
    case Format::R32G32B32_Typeless:
    case Format::R16G16B16A16_Typeless:
    case Format::R32G32_Typeless:
    case Format::R32G8X24_Typeless:
    case Format::R10G10B10A2_Typeless:
    case Format::R8G8B8A8_Typeless:
    case Format::R16G16_Typeless:
    case Format::R32_Typeless:
    case Format::R24G8_Typeless:
    case Format::R8G8_Typeless:
    case Format::R16_Typeless:
    case Format::R8_Typeless:
    case Format::BC1_Typeless:
    case Format::BC2_Typeless:
    case Format::BC3_Typeless:
    case Format::BC4_Typeless:
    case Format::BC5_Typeless:
    case Format::B8G8R8A8_Typeless:
    case Format::B8G8R8X8_Typeless:
    case Format::BC6H_Typeless:
    case Format::BC7_Typeless: return true;
    default: return false;
    }
}

bool is_srgb(Format format) noexcept
{
    switch (format)
    {
    case Format::R8G8B8A8_Unorm_Srgb:
    case Format::BC1_Unorm_Srgb:
    case Format::BC2_Unorm_Srgb:
    case Format::BC3_Unorm_Srgb:
    case Format::B8G8R8A8_Unorm_Srgb:
    case Format::B8G8R8X8_Unorm_Srgb:
    case Format::BC7_Unorm_Srgb: return true;
    default: return false;
    }
}

Format make_srgb(Format format) noexcept
{
    switch (format)
    {
    case Format::R8G8B8A8_Unorm: return Format::R8G8B8A8_Unorm_Srgb;
    case Format::BC1_Unorm: return Format::BC1_Unorm_Srgb;
    case Format::BC2_Unorm: return Format::BC2_Unorm_Srgb;
    case Format::BC3_Unorm: return Format::BC3_Unorm_Srgb;
    case Format::B8G8R8A8_Unorm: return Format::B8G8R8A8_Unorm_Srgb;
    case Format::B8G8R8X8_Unorm: return Format::B8G8R8X8_Unorm_Srgb;
    case Format::BC7_Unorm: return Format::BC7_Unorm_Srgb;
    default: return format;
    }
}

Format make_linear(Format format) noexcept
{
    switch (format)
    {
    case Format::R8G8B8A8_Unorm_Srgb: return Format::R8G8B8A8_Unorm;
    case Format::BC1_Unorm_Srgb: return Format::BC1_Unorm;
    case Format::BC2_Unorm_Srgb: return Format::BC2_Unorm;
    case Format::BC3_Unorm_Srgb: return Format::BC3_Unorm;
    case Format::B8G8R8A8_Unorm_Srgb: return Format::B8G8R8A8_Unorm;
    case Format::B8G8R8X8_Unorm_Srgb: return Format::B8G8R8X8_Unorm;
    case Format::BC7_Unorm_Srgb: return Format::BC7_Unorm;
    default: return format;
    }
}

uint32_t bits_per_pixel(Format format) noexcept
{
    switch (format)
    {
    case Format::R32G32B32A32_Typeless:
    case Format::R32G32B32A32_Float:
    case Format::R32G32B32A32_Uint:
    case Format::R32G32B32A32_Sint: return 128;

    case Format::R32G32B32_Typeless:
    case Format::R32G32B32_Float:
    case Format::R32G32B32_Uint:
    case Format::R32G32B32_Sint: return 96;

    case Format::R16G16B16A16_Typeless:
    case Format::R16G16B16A16_Float:
    case Format::R16G16B16A16_Unorm:
    case Format::R16G16B16A16_Uint:
    case Format::R16G16B16A16_Snorm:
    case Format::R16G16B16A16_Sint:
    case Format::R32G32_Typeless:
    case Format::R32G32_Float:
    case Format::R32G32_Uint:
    case Format::R32G32_Sint:
    case Format::R32G8X24_Typeless:
    case Format::D32_Float_S8X24_Uint:
    case Format::R32_Float_X8X24_Typeless:
    case Format::X32_Typeless_G8X24_Uint:
    case Format::Y416:
    case Format::Y210:
    case Format::Y216: return 64;

    case Format::R10G10B10A2_Typeless:
    case Format::R10G10B10A2_Unorm:
    case Format::R10G10B10A2_Uint:
    case Format::R11G11B10_Float:
    case Format::R8G8B8A8_Typeless:
    case Format::R8G8B8A8_Unorm:
    case Format::R8G8B8A8_Unorm_Srgb:
    case Format::R8G8B8A8_Uint:
    case Format::R8G8B8A8_Snorm:
    case Format::R8G8B8A8_Sint:
    case Format::R16G16_Typeless:
    case Format::R16G16_Float:
    case Format::R16G16_Unorm:
    case Format::R16G16_Uint:
    case Format::R16G16_Snorm:
    case Format::R16G16_Sint:
    case Format::R32_Typeless:
    case Format::D32_Float:
    case Format::R32_Float:
    case Format::R32_Uint:
    case Format::R32_Sint:
    case Format::R24G8_Typeless:
    case Format::D24_Unorm_S8_Uint:
    case Format::R24_Unorm_X8_Typeless:
    case Format::X24_Typeless_G8_Uint:
    case Format::R9G9B9E5_Sharedexp:
    case Format::R8G8_B8G8_Unorm:
    case Format::G8R8_G8B8_Unorm:
    case Format::B8G8R8A8_Unorm:
    case Format::B8G8R8X8_Unorm:
    case Format::R10G10B10_Xr_Bias_A2_Unorm:
    case Format::B8G8R8A8_Typeless:
    case Format::B8G8R8A8_Unorm_Srgb:
    case Format::B8G8R8X8_Typeless:
    case Format::B8G8R8X8_Unorm_Srgb:
    case Format::AYUV:
    case Format::Y410:
    case Format::YUY2: return 32;

    case Format::P010:
    case Format::P016: return 24;

    case Format::R8G8_Typeless:
    case Format::R8G8_Unorm:
    case Format::R8G8_Uint:
    case Format::R8G8_Snorm:
    case Format::R8G8_Sint:
    case Format::R16_Typeless:
    case Format::R16_Float:
    case Format::D16_Unorm:
    case Format::R16_Unorm:
    case Format::R16_Uint:
    case Format::R16_Snorm:
    case Format::R16_Sint:
    case Format::B5G6R5_Unorm:
    case Format::B5G5R5A1_Unorm:
    case Format::A8P8:
    case Format::B4G4R4A4_Unorm:
    case Format::A4B4G4R4_Unorm: return 16;

    case Format::NV12:
    case Format::Opaque420:
    case Format::NV11: return 12;

    case Format::R8_Typeless:
    case Format::R8_Unorm:
    case Format::R8_Uint:
    case Format::R8_Snorm:
    case Format::R8_Sint:
    case Format::A8_Unorm:
    case Format::BC2_Typeless:
    case Format::BC2_Unorm:
    case Format::BC2_Unorm_Srgb:
    case Format::BC3_Typeless:
    case Format::BC3_Unorm:
    case Format::BC3_Unorm_Srgb:
    case Format::BC5_Typeless:
    case Format::BC5_Unorm:
    case Format::BC5_Snorm:
    case Format::BC6H_Typeless:
    case Format::BC6H_Uf16:
    case Format::BC6H_Sf16:
    case Format::BC7_Typeless:
    case Format::BC7_Unorm:
    case Format::BC7_Unorm_Srgb:
    case Format::AI44:
    case Format::IA44:
    case Format::P8: return 8;

    case Format::R1_Unorm: return 1;

    case Format::BC1_Typeless:
    case Format::BC1_Unorm:
    case Format::BC1_Unorm_Srgb:
    case Format::BC4_Typeless:
    case Format::BC4_Unorm:
    case Format::BC4_Snorm: return 4;

    case Format::Unknown: return 0;
    }
    return 0;
}

bool compute_pitch(Format format, uint32_t width, uint32_t height, size_t& row_pitch, size_t& slice_pitch) noexcept
{
    row_pitch = 0;
    slice_pitch = 0;
    if (!is_valid(format) || format == Format::Unknown || width == 0 || height == 0)
        return false;

    uint64_t pitch = 0;
    uint64_t slice = 0;
    if (is_compressed(format))
    {
        const uint64_t block_bytes = bits_per_pixel(format) == 4 ? 8 : 16;
        const uint64_t blocks_wide = std::max<uint64_t>(1, (uint64_t(width) + 3) / 4);
        const uint64_t blocks_high = std::max<uint64_t>(1, (uint64_t(height) + 3) / 4);
        pitch = blocks_wide * block_bytes;
        slice = pitch * blocks_high;
    }
    else if (format == Format::R8G8_B8G8_Unorm || format == Format::G8R8_G8B8_Unorm || format == Format::YUY2)
    {
        pitch = ((uint64_t(width) + 1) >> 1) * 4;
        slice = pitch * height;
    }
    else if (format == Format::Y210 || format == Format::Y216)
    {
        pitch = ((uint64_t(width) + 1) >> 1) * 8;
        slice = pitch * height;
    }
    else if (is_planar_or_video(format))
    {
        return false;
    }
    else
    {
        const uint64_t bits = bits_per_pixel(format);
        if (!bits)
            return false;
        pitch = (uint64_t(width) * bits + 7) / 8;
        slice = pitch * height;
    }

    if (pitch > UINT32_MAX || slice > SIZE_MAX)
        return false;
    row_pitch = static_cast<size_t>(pitch);
    slice_pitch = static_cast<size_t>(slice);
    return true;
}

}  // namespace gvk::image

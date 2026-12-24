// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Internal declarations of the image library: scanline loads and stores through float RGBA, the legacy
// DDS pixel conversions, a few shared helpers. Not part of the interface.
#pragma once

#include "gvk_image.h"

#include <cstring>

namespace gvk::image::detail
{
// A float RGBA row stored as a destination format. False for a format the library does not store.
bool store_scanline(Format format, void* destination, size_t destination_bytes, const float* rgba, uint32_t count) noexcept;

// True for the formats load_scanline / store_scanline read and write.
bool can_load(Format format) noexcept;
bool can_store(Format format) noexcept;

float half_to_float(uint16_t half) noexcept;

// Four letters as a DDS file writes them.
constexpr uint32_t fourcc(char a, char b, char c, char d) noexcept
{
    return uint32_t(uint8_t(a)) | (uint32_t(uint8_t(b)) << 8) | (uint32_t(uint8_t(c)) << 16) | (uint32_t(uint8_t(d)) << 24);
}

float srgb_to_linear(float value) noexcept;
float linear_to_srgb(float value) noexcept;

// The kinds of source pixels of a DDS file that are not what the output format says: the plan of decode_dds.
enum class SourceKind : uint32_t
{
    None = 0,         // the file's pixels are the output's (a copy, with the alpha forced opaque at most)
    Rgb24,            // D3DFMT_R8G8B8: three bytes, B first -> R8G8B8A8
    R3G3B2,           // -> B5G6R5 or R8G8B8A8
    A8R3G3B2,         // -> R8G8B8A8
    Pal8,             // -> R8G8B8A8 through the 256 entry palette that follows the header
    A8Pal8,           // -> R8G8B8A8
    A4L4,             // -> B4G4R4A4 or R8G8B8A8
    B4G4R4A4,         // 16-bit expansion to R8G8B8A8 (no_16bpp)
    B5G6R5,           // 16-bit expansion to R8G8B8A8 (no_16bpp)
    B5G5R5A1,         // 16-bit expansion to R8G8B8A8 (no_16bpp)
    A4B4G4R4,         // 16-bit expansion to R8G8B8A8 (no_16bpp)
    L6V5U5,           // -> R8G8B8A8
    X8L8V8U8,         // -> R8G8B8A8
    A2W10V10U10,      // -> R10G10B10A2_Unorm
    Swizzle8888,      // red and blue swapped (force_rgb)
    SwizzleRgb10,     // D3DFMT_A2R10G10B10: red and blue swapped
    SwizzleUyvy,      // UYVY -> YUY2
};

// Converts one row of a legacy source (kind) into the output format of the plan. `set_alpha` forces opaque
// alpha. False when the pair of formats has no conversion.
bool legacy_scanline(SourceKind kind, Format out_format, void* destination, size_t destination_bytes,
    const void* source, size_t source_bytes, const uint32_t* palette, bool set_alpha) noexcept;

// Bytes per pixel of a legacy source that is expanded, 0 for the kinds that keep the output's size.
uint32_t source_bits(SourceKind kind) noexcept;

}  // namespace gvk::image::detail

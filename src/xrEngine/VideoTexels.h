// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The texels of a frame of a video: its planes of brightness and colour, with the brightness of a second video as the
// alpha. The rows are written in order, each texel once and never read back: the target may be mapped memory of the card.
#pragma once

#include "xrCore/xrCore.h"

namespace VideoTexels
{
// No surface is wider or higher: a film that is larger is refused before room is made for its pictures.
constexpr u32 LARGEST = 16384;

struct Plane
{
    const u8* samples{};
    u32 width{}, height{};
    ptrdiff_t stride{}; // bytes from a row to the next
};

struct Frame
{
    Plane brightness;
    Plane u, v; // of one size: as large as the brightness, or half of it along a side
};

enum class Kind : u8
{
    Yuv, // alpha, brightness, U, V from the highest byte: a shader makes the colour
    Colour, // alpha, red, green, blue
};

// Writes width by height texels from the upper left corner of the frame, `row` texels from a row to the next. No alpha is
// an opaque frame; past the edges of an alpha the frame is transparent.
void write(u32* to, u32 row, u32 width, u32 height, const Frame& frame, const Plane* alpha, Kind kind);
} // namespace VideoTexels

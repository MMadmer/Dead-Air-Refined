// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCommon/xr_vector.h"
#include "xrCore/xr_types.h"

#include <span>

// The frames of a GIF, each as the file has it: a rectangle of the picture's screen with a palette of its own or the
// file's. Whoever plays it lays them over each other.
class GifFile
{
public:
    enum class Disposal : u8 // what a frame leaves behind it
    {
        Undefined,
        Keep,
        Background,
        Previous,
    };

    struct Frame
    {
        u32 left, top, width, height;
        u32 delay; // ms, as the file says
        Disposal disposal;
        bool interlaced;
        s16 transparent; // the index of the palette that leaves the screen as it is, or -1
        u8 code_size;
        std::span<const u8> palette; // three bytes a colour
        size_t data;                 // where the blocks of its pixels begin
    };

    // The bytes stay where they are for as long as this does. False: no GIF, or no frame in it that is whole.
    [[nodiscard]] bool Open(std::span<const u8> bytes);

    [[nodiscard]] u32 Width() const { return m_width; }
    [[nodiscard]] u32 Height() const { return m_height; }
    [[nodiscard]] const xr_vector<Frame>& Frames() const { return m_frames; }

    // The frame's pixels over the screen, `screen` of Width() x Height() with R in the lowest byte: the transparent ones and
    // those outside of it change nothing. What a damaged frame lacks stays as it was.
    void Draw(const Frame& frame, std::span<u32> screen);

private:
    std::span<const u8> m_bytes;
    u32 m_width{}, m_height{};
    xr_vector<Frame> m_frames;
    xr_vector<u8> m_indices;
};

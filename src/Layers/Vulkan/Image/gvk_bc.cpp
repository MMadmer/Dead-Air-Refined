// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Block compression: BC1 over the vendored stb_dxt encoder.
#include "gvk_image.h"

#include <algorithm>
#include <cstring>

#define STB_DXT_IMPLEMENTATION
#include <stb_dxt.h>

namespace gvk::image
{
Result compress_bc1(const ImageView& source, Image& out)
{
    out = Image{};
    if (!source.pixels || !source.width || !source.height)
        return { Status::InvalidArgument, "the source picture is not valid" };

    // The encoder reads R8G8B8A8; a source of another format is converted first.
    Image converted;
    ImageView rgba = source;
    if (source.format != Format::R8G8B8A8_Unorm)
    {
        if (const Result done = convert_image(source, Format::R8G8B8A8_Unorm, converted); !done)
            return done;
        rgba = converted.view();
    }

    Image result;
    const uint32_t blocks_wide = (source.width + 3) / 4;
    const uint32_t blocks_high = (source.height + 3) / 4;
    result.format = Format::BC1_Unorm;
    result.width = source.width;
    result.height = source.height;
    result.row_pitch = size_t(blocks_wide) * 8;
    try
    {
        result.pixels.assign(result.row_pitch * blocks_high, 0);
    }
    catch (...)
    {
        return { Status::OutOfMemory, "out of memory" };
    }

    for (uint32_t by = 0; by < blocks_high; ++by)
    {
        for (uint32_t bx = 0; bx < blocks_wide; ++bx)
        {
            // The pixels past the picture's edge repeat the edge, so the block's colours are the picture's.
            uint8_t block[16 * 4];
            for (uint32_t y = 0; y < 4; ++y)
            {
                const uint32_t sy = std::min(by * 4 + y, source.height - 1);
                const uint8_t* row = rgba.pixels + size_t(sy) * rgba.row_pitch;
                for (uint32_t x = 0; x < 4; ++x)
                {
                    const uint32_t sx = std::min(bx * 4 + x, source.width - 1);
                    std::memcpy(block + (y * 4 + x) * 4, row + size_t(sx) * 4, 4);
                    block[(y * 4 + x) * 4 + 3] = 255;
                }
            }
            stb_compress_dxt_block(result.pixels.data() + by * result.row_pitch + size_t(bx) * 8, block, 0, STB_DXT_HIGHQUAL);
        }
    }
    out = std::move(result);
    return {};
}

}  // namespace gvk::image

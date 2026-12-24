// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The texels of a video's frame (xrEngine/VideoTexels.h): each is made of the samples over it, and nothing past the picture
// is written or read.
#include "xrEngine/VideoTexels.h"

#include "check.h"

namespace
{
using VideoTexels::Frame;
using VideoTexels::Kind;
using VideoTexels::Plane;

// Samples of a plane with rows longer than the plane.
struct Samples
{
    static constexpr u32 margin = 3;
    u32 width, height;
    xr_vector<u8> bytes;

    template <typename Value>
    Samples(u32 width, u32 height, Value value) : width(width), height(height), bytes((width + margin) * height, u8(0xEE))
    {
        for (u32 y = 0; y < height; ++y)
            for (u32 x = 0; x < width; ++x)
                bytes[y * (width + margin) + x] = u8(value(x, y));
    }
    Plane plane() const { return {bytes.data(), width, height, ptrdiff_t(width + margin)}; }
};

constexpr u32 untouched = 0x12345678;

// The texels of a picture in rows of `row`; an empty list when a texel past the picture was written.
xr_vector<u32> written(u32 row, u32 width, u32 height, const Frame& frame, const Plane* alpha, Kind kind)
{
    xr_vector<u32> texels(size_t(row) * height + 1, untouched), picture;
    VideoTexels::write(texels.data(), row, width, height, frame, alpha, kind);
    for (u32 i = 0; i < texels.size(); ++i)
    {
        const bool inside = i / row < height && i % row < width;
        if (inside)
            picture.push_back(texels[i]);
        else if (texels[i] != untouched)
            return {};
    }
    return picture;
}
} // namespace

TEST(video, a_texel_is_made_of_the_samples_over_it)
{
    const Samples brightness(16, 16, [](u32 x, u32 y) { return y * 16 + x; });
    const Samples mask(16, 16, [](u32 x, u32 y) { return x == y ? 235 : 16; });
    const Plane alpha = mask.plane();
    for (const u32 share : {1u, 2u}) // how many texels of a row share a sample of colour
    {
        const Samples u(16 / share, 8, [](u32 x, u32 y) { return y * 16 + x; });
        const Samples v(16 / share, 8, [](u32 x, u32 y) { return 255 - y * 16 - x; });
        const Frame frame{brightness.plane(), u.plane(), v.plane()};
        for (const u32 row : {15u, 20u})
        {
            const xr_vector<u32> opaque = written(row, 15, 13, frame, nullptr, Kind::Yuv);
            const xr_vector<u32> masked = written(row, 15, 13, frame, &alpha, Kind::Yuv);
            CHECK(opaque.size() == 15 * 13 && masked.size() == 15 * 13);
            u32 wrong = 0;
            for (u32 i = 0; i < opaque.size() && i < masked.size(); ++i)
            {
                const u32 x = i % 15, y = i / 15, chroma = y / 2 * 16 + x / share;
                const u32 yuv = (y * 16 + x) << 16 | chroma << 8 | (255 - chroma);
                wrong += opaque[i] != (0xFF000000 | yuv);
                wrong += masked[i] != ((x == y ? 0xFF000000 : 0) | yuv);
            }
            CHECK(!wrong, "%u texels, rows of %u, %u to a sample", wrong, row, share);
        }
    }
}

TEST(video, brightness_past_its_range_is_wholly_clear_or_opaque)
{
    const Samples brightness(256, 1, [](u32 x, u32) { return x; }), colour(128, 1, [](u32, u32) { return 128; });
    const Frame frame{brightness.plane(), colour.plane(), colour.plane()};
    const Plane alpha = brightness.plane();
    const xr_vector<u32> texels = written(256, 256, 1, frame, &alpha, Kind::Colour);
    CHECK(texels.size() == 256);
    if (texels.size() != 256)
        return;
    CHECK(texels[0] == 0 && texels[16] == 0);
    CHECK(texels[235] == 0xFFFFFFFF && texels[255] == 0xFFFFFFFF);
    for (u32 y = 1; y < 256; ++y)
        CHECK(texels[y] >= texels[y - 1], "brightness %u", y);
}

TEST(video, an_alpha_smaller_than_its_picture_leaves_the_rest_clear)
{
    const Samples brightness(16, 16, [](u32, u32) { return 100; }), colour(8, 8, [](u32, u32) { return 128; });
    const Samples mask(4, 2, [](u32, u32) { return 235; });
    const Plane alpha = mask.plane();
    const xr_vector<u32> texels =
        written(16, 16, 16, {brightness.plane(), colour.plane(), colour.plane()}, &alpha, Kind::Yuv);
    CHECK(texels.size() == 256);
    for (u32 i = 0; i < texels.size(); ++i)
        CHECK(texels[i] >> 24 == (i % 16 < 4 && i / 16 < 2 ? 255u : 0u), "texel %u", i);
}

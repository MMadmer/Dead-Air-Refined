// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "VideoTexels.h"

#include <algorithm>
#include <array>

namespace
{
// A video holds brightness as 16..235; what lies outside is black and white.
constexpr std::array<u8, 256> opacity_of_brightness = []
{
    constexpr float scale = 0.256788f + 0.504129f + 0.097906f;
    std::array<u8, 256> table{};
    for (int y = 0; y < 256; ++y)
        table[y] = u8(std::clamp(int(float(y - 16) / scale), 0, 255));
    return table;
}();

constexpr auto yuv_texel = [](u32 y, u32 u, u32 v) { return y << 16 | u << 8 | v; };

constexpr auto colour_texel = [](int y, int u, int v)
{
    const int c = 298 * (y - 16) + 128, d = u - 128, e = v - 128;
    const int red = std::clamp((c + 409 * e) >> 8, 0, 255);
    const int green = std::clamp((c - 100 * d - 208 * e) >> 8, 0, 255);
    const int blue = std::clamp((c + 516 * d) >> 8, 0, 255);
    return u32(red << 16 | green << 8 | blue);
};

template <typename Texel>
void write_video_rows(u32* to, u32 row, u32 width, u32 height, const VideoTexels::Frame& frame,
    const VideoTexels::Plane* alpha, Texel texel)
{
    const auto& [brightness, u_plane, v_plane] = frame;
    width = std::min(width, brightness.width);
    height = std::min(height, brightness.height);
    const u32 across = u_plane.width < brightness.width, down = u_plane.height < brightness.height;

    for (u32 line = 0; line < height; ++line, to += row)
    {
        const u8* y = brightness.samples + brightness.stride * line;
        const u8* u = u_plane.samples + u_plane.stride * (line >> down);
        const u8* v = v_plane.samples + v_plane.stride * (line >> down);
        u32 x = 0;
        const auto write_to = [&](u32 end, auto opacity)
        {
            for (; x < end; ++x)
                to[x] = u32(opacity(x)) << 24 | texel(y[x], u[x >> across], v[x >> across]);
        };
        if (!alpha)
        {
            write_to(width, [](u32) { return 255; });
            continue;
        }
        if (line < alpha->height)
        {
            const u8* a = alpha->samples + alpha->stride * line;
            write_to(std::min(width, alpha->width), [a](u32 at) { return opacity_of_brightness[a[at]]; });
        }
        write_to(width, [](u32) { return 0; });
    }
}
} // namespace

namespace VideoTexels
{
void write(u32* to, u32 row, u32 width, u32 height, const Frame& frame, const Plane* alpha, Kind kind)
{
    if (kind == Kind::Yuv)
        write_video_rows(to, row, width, height, frame, alpha, yuv_texel);
    else
        write_video_rows(to, row, width, height, frame, alpha, colour_texel);
}
} // namespace VideoTexels

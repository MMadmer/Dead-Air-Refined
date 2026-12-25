// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "PictureRows.h"
#include "xrCore/Simd/Lanes.h"

namespace simd::XR_LEVEL
{
using namespace xray::render;

XR_LANES I channel(I pixels, int shift) { return both(right(pixels, shift), all(255)); }

// The quotients of numbers under 2^16 by those up to 255, cut to whole ones: a quotient that is not whole is further from
// the next one than a float's rounding.
XR_LANES I unmixed(I mixed, I alpha, F divisor)
{
    const I scaled = plus(minus(left(mixed, 8), mixed), right(alpha, 1));
    return to_int(smaller(to_float(scaled) / divisor, all(255.f)));
}

XR_LANES void part_lanes(const std::uint32_t* black, const std::uint32_t* white, std::uint32_t* out)
{
    const I over_black = load(black), over_white = load(white);
    const I red = channel(over_black, 0), green = channel(over_black, 8), blue = channel(over_black, 16);
    const I gap = minus(plus(plus(channel(over_white, 0), channel(over_white, 8)), channel(over_white, 16)),
        plus(plus(red, green), blue));
    // A third over the exact one: a multiple of three stays whole when it is cut.
    const F third = all(0.333333343f);
    const F clear = to_float(to_int(to_float(plus(gap, all(1))) * third));
    const F alpha = larger(all(0.f), smaller(all(255.f), all(255.f) - clear));
    const M nothing = equal(alpha, all(0.f));
    constexpr std::uint32_t ALL = (1u << LANES) - 1;
    if (bits(nothing) == ALL)
    {
        store(out, all(0));
        return;
    }
    const I share = to_int(alpha);
    if (bits(equal(share, all(255))) == ALL)
    {
        store(out, either(over_black, all(std::int32_t(0xff000000u))));
        return;
    }
    const F divisor = choose(nothing, all(1.f), alpha);
    const I colour = either(either(unmixed(red, share, divisor), left(unmixed(green, share, divisor), 8)),
        either(left(unmixed(blue, share, divisor), 16), left(share, 24)));
    store(out, choose(nothing, all(0), colour));
}

static void part(const std::uint32_t* black, const std::uint32_t* white, std::uint32_t* out, const std::uint32_t count)
{
    std::uint32_t at = 0;
    for (; at + LANES <= count; at += LANES)
        part_lanes(black + at, white + at, out + at);
    if (at == count)
        return;
    std::uint32_t rest[3][LANES]{};
    for (std::uint32_t i = at; i < count; ++i)
    {
        rest[0][i - at] = black[i];
        rest[1][i - at] = white[i];
    }
    part_lanes(rest[0], rest[1], rest[2]);
    for (std::uint32_t i = at; i < count; ++i)
        out[i] = rest[2][i - at];
}

const PictureKernels pictures{ part };
} // namespace simd::XR_LEVEL

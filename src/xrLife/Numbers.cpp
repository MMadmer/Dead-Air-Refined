// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Numbers.h"

#include <array>
#include <bit>

namespace life
{
namespace
{
// What is left after k/64 of a half-life, of 65,536: 65536 * 2^(-k/64), rounded.
constexpr std::array<u32, 65> halving = [] {
    std::array<u32, 65> table{};
    // 2^(-1/64) in 1/2^32, multiplied step by step with rounding: exact to the last unit of the table.
    constexpr u64 step = 4248701965ull; // of 2^32
    u64 left = u64(1) << 32;
    for (size_t k = 0; k < table.size(); ++k)
    {
        table[k] = u32((left + (1 << 15)) >> 16);
        left = (left * step + (u64(1) << 31)) >> 32;
    }
    return table;
}();
} // namespace

s32 fallen(const s32 value, const Time elapsed, const Time half)
{
    if (!half || !value)
        return half ? value : 0;
    const u32 halves = elapsed / half;
    if (halves >= 31)
        return 0;
    const u64 rest = u64(elapsed % half) * 64 * 256 / half; // a 256th of the table's step
    const u32 k = u32(rest / 256), part_of = u32(rest % 256);
    const s64 left = s64(halving[k]) * (256 - part_of) + s64(halving[k + 1 > 64 ? 64 : k + 1]) * part_of;
    return s32((s64(value) * left) / (s64(1) << (24 + halves)));
}

u32 root(const u64 value)
{
    if (value < 2)
        return u32(value);
    u64 x = u64(1) << ((std::bit_width(value) + 1) / 2);
    for (;;)
    {
        const u64 next = (x + value / x) / 2;
        if (next >= x)
            return u32(x);
        x = next;
    }
}

s32 Curve::operator()(const s64 at_thousandths) const
{
    if (!count)
        return whole;
    if (at_thousandths <= s64(points[0].at) * whole)
        return points[0].value;
    for (u32 i = 1; i < count; ++i)
    {
        const s64 a = s64(points[i - 1].at) * whole, b = s64(points[i].at) * whole;
        if (at_thousandths < b)
            return points[i - 1].value + s32((points[i].value - points[i - 1].value) * (at_thousandths - a) / (b - a));
    }
    return points[count - 1].value;
}

Dice::Dice(const u64 seed, const u32 who, const u32 count) : m_state(0), m_stream(0)
{
    // Three words into a state and a stream that differ in every bit (the finisher of SplitMix64).
    const auto mix = [](u64 x) {
        x ^= x >> 30, x *= 0xbf58476d1ce4e5b9ull;
        x ^= x >> 27, x *= 0x94d049bb133111ebull;
        return x ^ (x >> 31);
    };
    m_state = mix(seed + 0x9e3779b97f4a7c15ull * (u64(who) + 1));
    m_stream = mix(m_state ^ (u64(count) + 0x632be59bd9b4e019ull)) | 1;
    m_state = mix(m_state + m_stream);
}

u32 Dice::next()
{
    // PCG-XSH-RR, the generator of the engine (xrCore/_random.h), with the stream as its increment.
    const u64 old = m_state;
    m_state = old * 6364136223846793005ull + m_stream;
    return std::rotr(u32(((old >> 18) ^ old) >> 27), int(old >> 59));
}

u32 Dice::below(const u32 count)
{
    if (count < 2)
        return 0;
    // Without the unevenness of a remainder, and without a loop that may not end: the product's upper half.
    return u32((u64(next()) * count) >> 32);
}

s32 Dice::between(const s32 least, const s32 most)
{
    return most > least ? least + s32(below(u32(most - least) + 1)) : least;
}

u32 Dice::among(const std::span<const s32> weights)
{
    u64 sum = 0;
    for (const s32 w : weights)
        sum += u32(std::max(w, 0));
    if (!sum)
        return u32(weights.size());
    u64 at = ((u64(next()) << 32) | next()) % sum;
    for (u32 i = 0; i < weights.size(); ++i)
    {
        const u32 w = u32(std::max(weights[i], 0));
        if (at < w)
            return i;
        at -= w;
    }
    return u32(weights.size());
}
} // namespace life

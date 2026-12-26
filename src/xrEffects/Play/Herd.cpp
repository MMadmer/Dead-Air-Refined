// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Troupe.h"

#include "xrCore/Memory/Scratch.h"
#include "xrCore/Threading/ParallelFor.hpp"

#include <algorithm>

namespace effects
{
namespace
{
// Ten bits with two free ones behind each.
u32 spread_out(u32 x)
{
    x = (x | x << 16) & 0x030000ff;
    x = (x | x << 8) & 0x0300f00f;
    x = (x | x << 4) & 0x030c30c3;
    return (x | x << 2) & 0x09249249;
}
} // namespace

void Herd::sort(Crowd& crowd, const Layout& particle, const std::array<Kept, 3>& place, const u32 lanes, const u32 numbers)
{
    Pages& pages = crowd.pages;
    const u32 count = crowd.living;
    Box box;
    for (u32 i = 0; i < pages.size(); ++i)
        simd::effects_columns->widen(pages[i].numbers.get() + place[0].slot * lanes, pages[i].numbers.get() + place[1].slot * lanes,
            pages[i].numbers.get() + place[2].slot * lanes, pages[i].lanes, &box.least.x);
    const Fvector size = Fvector().sub(box.greatest, box.least);
    const float steps = 1023 / std::max({size.x, size.y, size.z, 0.01f});

    const ScratchScope scratch;
    u64* keys = static_cast<u64*>(scratch.take(count * sizeof(u64), 64));
    u64* spare = static_cast<u64*>(scratch.take(count * sizeof(u64), 64));
    for (u32 i = 0; i < pages.size(); ++i)
        for (u32 lane = 0; lane < pages[i].lanes; ++lane)
        {
            u32 key = 0;
            for (u32 axis = 0; axis < 3; ++axis)
                key |= spread_out(u32(std::clamp((pages[i].numbers[place[axis].slot * lanes + lane] - box.least[axis]) * steps, 0.f, 1023.f))) << axis;
            keys[i * lanes + lane] = u64(key) << 32 | (i * lanes + lane);
        }
    constexpr u32 bits = 10, rooms = 1u << bits;
    for (const u32 shift : {32u, 32u + bits, 32u + bits * 2})
    {
        u32 begins[rooms]{};
        for (u32 i = 0; i < count; ++i)
            ++begins[keys[i] >> shift & (rooms - 1)];
        for (u32 room = 0, sum = 0; room < rooms; ++room)
            sum += std::exchange(begins[room], sum);
        for (u32 i = 0; i < count; ++i)
            spare[begins[keys[i] >> shift & (rooms - 1)]++] = keys[i];
        std::swap(keys, spare);
    }

    Pages sorted;
    for (u32 i = 0; i < pages.size(); ++i)
    {
        sorted.add(numbers);
        sorted[i].lanes = pages[i].lanes;
    }
    xr_parallel_for("Effects: sort a crowd", TaskRange<u32>(0, pages.size(), 16), [&](const TaskRange<u32>& range) {
        for (u32 i = range.begin(); i < range.end(); ++i)
        {
            Page& to = sorted[i];
            const u64* const from = keys + size_t(i) * lanes;
            for (u32 slot = 0; slot < particle.slots; ++slot)
            {
                float* const column = to.numbers.get() + slot * lanes;
                for (u32 lane = 0; lane < to.lanes; ++lane)
                {
                    const u32 which = u32(from[lane]);
                    column[lane] = pages[which / lanes].numbers[slot * lanes + which % lanes];
                }
            }
        }
    });
    // A signal waits for its answer wherever who has it has come to.
    const bool called = std::ranges::any_of(crowd.herd->looks, &Look::called);
    crowd.herd->looks.assign(pages.size(), Look{.called = called});
    pages = std::move(sorted);
}
} // namespace effects

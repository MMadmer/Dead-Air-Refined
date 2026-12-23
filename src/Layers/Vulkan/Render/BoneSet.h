// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include <array>
#include <bit>

#include "xrCore/xr_types.h"

namespace xray::render
{
// The bones of a skeleton that are shown. A bone past the capacity is always shown.
class BoneSet
{
public:
    static constexpr u32 capacity = 256;

    bool test(u32 bone) const { return bone >= capacity || m_words[bone / 64] >> bone % 64 & 1; }

    void set(u32 bone, bool on)
    {
        if (bone >= capacity)
            return;
        const u64 bit = u64(1) << bone % 64;
        u64& word = m_words[bone / 64];
        word = on ? word | bit : word & ~bit;
    }

    // How many of the first `bones` bones are shown.
    u32 count(u32 bones) const
    {
        u32 shown = bones > capacity ? bones - capacity : 0;
        for (u32 i = 0; i < m_words.size() && i * 64 < bones; ++i)
        {
            const u32 left = bones - i * 64;
            shown += u32(std::popcount(left >= 64 ? m_words[i] : m_words[i] & ((u64(1) << left) - 1)));
        }
        return shown;
    }

    // The first 64 bones: what a save and a script keep.
    u64 low() const { return m_words[0]; }

    void clear() { m_words = {}; }
    bool operator==(const BoneSet&) const = default;

private:
    std::array<u64, capacity / 64> m_words{};
};
} // namespace xray::render

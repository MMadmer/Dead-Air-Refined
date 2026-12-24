// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Animation/Blends.h"
#include "xrCore/Animation/BoneSet.h"
#include "xrCore/xrCore.h"

#include <array>
#include <bit>
#include <concepts>

// What a pose is made of as one number. Two poses of one skeleton with the same number are the same pose, so the second
// need not be made. The values are told in the same order every time.
namespace poses
{
class PoseStamp
{
public:
    template <std::integral T>
    void add(const T value)
    {
        m_value = (m_value ^ u64(value)) * 0x9E3779B97F4A7C15;
        m_value ^= m_value >> 32;
    }

    void add(const float value) { add(std::bit_cast<u32>(value)); }

    void add(const Fmatrix& place)
    {
        for (const u64 word : std::bit_cast<std::array<u64, sizeof(Fmatrix) / sizeof(u64)>>(place))
            add(word);
    }

    void add(const BoneSet& bones)
    {
        for (u32 i = 0; i < BoneSet::capacity / 64; ++i)
            add(bones.word(i));
    }

    void add(const BlendRef& motion)
    {
        const auto [place, life] = motion.number();
        add(std::bit_cast<uintptr_t>(place));
        add(life);
    }

    // Never zero.
    u64 value() const { return m_value | 1; }

private:
    u64 m_value{0x243F6A8885A308D3};
};
} // namespace poses

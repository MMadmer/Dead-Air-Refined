// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/xr_types.h"

#include <bit>
#include <concepts>
#include <string_view>
#include <vector>

namespace xray::render
{
// The name of a constant as a number. A literal becomes one while the program is compiled: a frame asks for a constant
// without its text.
class ConstantName
{
    u64 m_key{};

    static constexpr u64 key_of(std::string_view text)
    {
        u64 key = 0xcbf29ce484222325ull;
        for (const char c : text)
            key = (key ^ u8(c)) * 0x100000001b3ull;
        return key ^ key >> 32;
    }

public:
    constexpr ConstantName() = default; // no name
    template <size_t N>
    consteval ConstantName(const char (&text)[N]) : m_key(key_of({text, N - 1}))
    {
    }
    // The name of a text known only while shaders load.
    static constexpr ConstantName of(std::string_view text)
    {
        ConstantName name;
        name.m_key = key_of(text);
        return name;
    }

    constexpr explicit operator bool() const { return m_key != 0; }
    constexpr bool operator==(const ConstantName&) const = default;
    constexpr u64 key() const { return m_key; }
};

// Where the constants of a table stand by their names; the table keeps the names. At least half of the places are
// free: a name the table lacks, the usual answer, costs one read.
class ConstantNames
{
    std::vector<u16> m_places; // a constant's index + 1; 0: free

public:
    static constexpr u32 kNone = u32(-1);

    // name(i) of `count` constants. clash(i, j): two of them have one number; the first of them is kept.
    template <std::invocable<u32> Name, std::invocable<u32, u32> Clash>
    void build(u32 count, Name&& name, Clash&& clash)
    {
        VERIFY(count < 0x8000);
        m_places.assign(count ? std::bit_ceil(count * 2) : 0, 0);
        const u32 mask = u32(m_places.size()) - 1;
        for (u32 i = 0; i < count; ++i)
        {
            const ConstantName wanted = name(i);
            u32 at = u32(wanted.key()) & mask;
            while (m_places[at] && name(m_places[at] - 1u) != wanted)
                at = (at + 1) & mask;
            if (m_places[at])
                clash(m_places[at] - 1u, i);
            else
                m_places[at] = u16(i + 1);
        }
    }

    // The index of the constant, or kNone.
    template <std::invocable<u32> Name>
    u32 find(ConstantName wanted, Name&& name) const
    {
        if (m_places.empty())
            return kNone;
        const u32 mask = u32(m_places.size()) - 1;
        for (u32 at = u32(wanted.key()) & mask; m_places[at]; at = (at + 1) & mask)
        {
            if (name(m_places[at] - 1u) == wanted)
                return m_places[at] - 1u;
        }
        return kNone;
    }
};
} // namespace xray::render

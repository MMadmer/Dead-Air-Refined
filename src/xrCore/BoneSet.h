// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include <array>
#include <bit>

#include "xrCore/xr_types.h"

// Some bones of a skeleton, by their numbers.
class BoneSet
{
public:
    // As many bones as a skeleton may have.
    static constexpr u32 capacity = 256;

    static BoneSet all()
    {
        BoneSet every;
        every.m_words.fill(~u64(0));
        return every;
    }

    bool test(u32 bone) const { return bone < capacity && m_words[bone / 64] >> bone % 64 & 1; }

    void set(u32 bone, bool on = true)
    {
        if (bone >= capacity)
            return;
        const u64 bit = u64(1) << bone % 64;
        u64& word = m_words[bone / 64];
        word = on ? word | bit : word & ~bit;
    }

    u32 count() const
    {
        u32 bones = 0;
        for (const u64 word : m_words)
            bones += u32(std::popcount(word));
        return bones;
    }

    bool empty() const { return *this == BoneSet(); }

    // Every bone of the set, the lesser number first.
    template <typename Visit>
    void for_each(const Visit& visit) const
    {
        for (u32 i = 0; i < m_words.size(); ++i)
        {
            for (u64 word = m_words[i]; word; word &= word - 1)
                visit(u16(i * 64 + u32(std::countr_zero(word))));
        }
    }

    BoneSet& operator|=(const BoneSet& other)
    {
        for (u32 i = 0; i < m_words.size(); ++i)
            m_words[i] |= other.m_words[i];
        return *this;
    }

    friend BoneSet operator|(BoneSet a, const BoneSet& b) { return a |= b; }

    // What both have.
    friend BoneSet operator&(BoneSet a, const BoneSet& b)
    {
        for (u32 i = 0; i < a.m_words.size(); ++i)
            a.m_words[i] &= b.m_words[i];
        return a;
    }

    // What only the first has.
    friend BoneSet operator-(BoneSet a, const BoneSet& b)
    {
        for (u32 i = 0; i < a.m_words.size(); ++i)
            a.m_words[i] &= ~b.m_words[i];
        return a;
    }

    // Sixty-four bones to a word, the first ones first: a save keeps them so.
    u64 word(u32 i) const { return m_words[i]; }
    void set_word(u32 i, u64 bones) { m_words[i] = bones; }

    void clear() { m_words = {}; }
    bool operator==(const BoneSet&) const = default;

private:
    std::array<u64, capacity / 64> m_words{};
};

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCommon/xr_array.h"

#include <atomic>
#include <bit>

// A mark for every id below Count. Any thread marks and unmarks; the owner takes all the marks at once, in the order of
// the ids whichever threads made them. A mark made while they are taken is in this taking or in the next one.
template <size_t Count>
class IdMarks
{
    static constexpr size_t Bits = 64;
    xr_array<std::atomic<u64>, (Count + Bits - 1) / Bits> m_words{};

public:
    void mark(const size_t id)
    {
        std::atomic<u64>& word = m_words[id / Bits];
        const u64 bit = u64(1) << (id % Bits);
        // most marks are made again by every pass that draws the object: these only read
        if (!(word.load(std::memory_order_relaxed) & bit))
            word.fetch_or(bit, std::memory_order_relaxed);
    }

    void unmark(const size_t id) { m_words[id / Bits].fetch_and(~(u64(1) << (id % Bits)), std::memory_order_relaxed); }

    // The marks as they are: one made or taken back meanwhile is seen or not.
    template <typename Function>
    void each(Function&& function) const
    {
        for (size_t i = 0; i < m_words.size(); ++i)
            for (u64 word = m_words[i].load(std::memory_order_relaxed); word; word &= word - 1)
                function(i * Bits + size_t(std::countr_zero(word)));
    }

    // The marks that follow an id, round and round the ids: `count` of them, none of them twice. Answers the last one
    // met, where the next walk goes on.
    template <typename Function>
    [[nodiscard]] size_t follow(size_t last, size_t count, Function&& function) const
    {
        const size_t first = last / Bits;
        const u64 behind = ~u64(0) << (last % Bits) << 1;
        // the word the walk begins in is met again at its end, for what is not behind the id
        for (size_t i = 0; i <= m_words.size() && count; ++i)
        {
            const size_t place = (first + i) % m_words.size();
            u64 word = m_words[place].load(std::memory_order_relaxed);
            if (!i)
                word &= behind;
            else if (i == m_words.size())
                word &= ~behind;
            for (; word && count; word &= word - 1, --count)
            {
                last = place * Bits + size_t(std::countr_zero(word));
                function(last);
            }
        }
        return last;
    }

    template <typename Function>
    void take(Function&& each)
    {
        for (size_t i = 0; i < m_words.size(); ++i)
        {
            if (!m_words[i].load(std::memory_order_relaxed))
                continue;
            for (u64 word = m_words[i].exchange(0, std::memory_order_relaxed); word; word &= word - 1)
                each(i * Bits + size_t(std::countr_zero(word)));
        }
    }
};

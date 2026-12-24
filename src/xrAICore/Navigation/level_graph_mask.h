// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The nodes of a level a search may go over, a bit for each. Whoever closes some for a search opens them after it.
#pragma once

#include "xrAICore/Navigation/ground_cuts.h"

#include <bit>

namespace LevelGraph
{
class CNodeMask
{
    xr_vector<u64> m_open;
    const CBorder* m_border{}; // closed as a whole

    static constexpr u64 bit(u32 id) { return u64(1) << (id % 64); }

    template <typename Closed, typename F>
    void for_closed(const Closed& closed_of, const F& found) const
    {
        for (size_t i = 0; i < m_open.size(); ++i)
            for (u64 closed = closed_of(u32(i)); closed; closed &= closed - 1)
                found(u32(i * 64) + u32(std::countr_zero(closed)));
    }

public:
    bool empty() const { return m_open.empty(); }
    void open_all(u32 count) { m_open.assign(count / 64 + 1, ~u64(0)); }

    bool operator[](u32 id) const { return m_open[id / 64] & bit(id); }
    void open(u32 id) { m_open[id / 64] |= bit(id); }
    void close(u32 id) { m_open[id / 64] &= ~bit(id); }
    void open(const CNodeSet& nodes)
    {
        nodes.for_words([this](u32 word, u64 bits) { m_open[word] |= bits; });
    }
    void close(const CNodeSet& nodes)
    {
        nodes.for_words([this](u32 word, u64 bits) { m_open[word] &= ~bits; });
    }
    // One at a time; it stays closed until it is opened.
    void close(const CBorder& border)
    {
        VERIFY(!m_border);
        close(border.nodes());
        m_border = &border;
    }
    void open(const CBorder& border)
    {
        VERIFY(m_border == &border);
        open(border.nodes());
        m_border = nullptr;
    }
    const CBorder* border() const { return m_border; }

    // Calls `found` with every closed node, in the order of their ids.
    template <typename F>
    void for_closed(const F& found) const
    {
        for_closed([this](u32 word) { return ~m_open[word]; }, found);
    }
    // With those that are closed besides the border.
    template <typename F>
    void for_closed_alone(const F& found) const
    {
        for_closed([this](u32 word) { return ~m_open[word] & ~(m_border ? m_border->nodes().word(word) : 0); }, found);
    }
};
} // namespace LevelGraph

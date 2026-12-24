// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The nodes of a level a search may go over, a bit for each. Whoever closes some for a search opens them after it.
#pragma once

#include "xrAICore/Navigation/level_graph_node_set.h"

#include <bit>

namespace LevelGraph
{
class CNodeMask
{
    xr_vector<u64> m_open;

    static constexpr u64 bit(u32 id) { return u64(1) << (id % 64); }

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

    // Calls `found` with every closed node, in the order of their ids.
    template <typename F>
    void for_closed(const F& found) const
    {
        for (size_t i = 0; i < m_open.size(); ++i)
            for (u64 closed = ~m_open[i]; closed; closed &= closed - 1)
                found(u32(i * 64) + u32(std::countr_zero(closed)));
    }
};
} // namespace LevelGraph

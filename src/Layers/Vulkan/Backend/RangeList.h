// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The free parts of a buffer that many hold places in, in elements, sorted by their place; two that touch are one.
#pragma once

#include <algorithm>

#include "xrCore/xrCore.h"

namespace xray::render
{
class RangeList
{
    struct Part
    {
        u32 at, count;
    };
    xr_vector<Part> m_free;

public:
    static constexpr u32 none = u32(-1);

    void clear() { m_free.clear(); }
    // The first part with room for `count` elements gives its beginning away; `none` when no part has it.
    u32 take(u32 count)
    {
        const auto it = std::find_if(m_free.begin(), m_free.end(), [count](const Part& p) { return p.count >= count; });
        if (it == m_free.end())
            return none;
        const u32 at = it->at;
        it->at += count;
        it->count -= count;
        if (!it->count)
            m_free.erase(it);
        return at;
    }
    void give(u32 at, u32 count)
    {
        if (!count)
            return;
        auto next = std::lower_bound(m_free.begin(), m_free.end(), at, [](const Part& p, u32 v) { return p.at < v; });
        const bool joins_next = next != m_free.end() && at + count == next->at;
        if (next != m_free.begin() && (next - 1)->at + (next - 1)->count == at)
        {
            (next - 1)->count += count + (joins_next ? next->count : 0);
            if (joins_next)
                m_free.erase(next);
        }
        else if (joins_next)
        {
            next->at = at;
            next->count += count;
        }
        else
            m_free.insert(next, {at, count});
    }
    u32 parts() const { return u32(m_free.size()); }
};
} // namespace xray::render

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "ui_draw_list.h"

namespace xray::render
{
namespace
{
// Rectangles compared for one primitive before it gives up looking for a run: a screen of the interface has a few
// dozen runs, and the search ends at the first thing that lies under the primitive anyway.
constexpr u32 kCompared = 256;
} // namespace

UIDrawList::Cut UIDrawList::Clip(const Bounds& bounds, const Irect& scissor)
{
    if (bounds.x2 <= float(scissor.x1) || bounds.x1 >= float(scissor.x2) || bounds.y2 <= float(scissor.y1) ||
        bounds.y1 >= float(scissor.y2))
        return Cut::Nothing;
    if (bounds.x1 >= float(scissor.x1) && bounds.x2 <= float(scissor.x2) && bounds.y1 >= float(scissor.y1) &&
        bounds.y2 <= float(scissor.y2))
        return Cut::Whole;
    return Cut::Part;
}

u32 UIDrawList::Add(const Key& key, const Bounds& bounds, u32 first, u32 count)
{
    const u32 primitive = u32(m_primitives.size());
    m_primitives.push_back({bounds, first, count, End});

    u32 compared = 0;
    for (u32 r = u32(m_runs.size()); r-- > 0 && compared < kCompared;)
    {
        Run& run = m_runs[r];
        if (run.key == key)
        {
            m_primitives[run.last].next = primitive;
            run.last = primitive;
            run.count += count;
            run.bounds.add(bounds.x1, bounds.y1, bounds.x2, bounds.y2);
            return r;
        }
        ++compared;
        if (!run.bounds.overlaps(bounds))
            continue;
        bool covered = false;
        for (u32 p = run.first; p != End && !covered; p = m_primitives[p].next)
            covered = ++compared > kCompared || m_primitives[p].bounds.overlaps(bounds);
        if (covered)
            break;
    }

    m_runs.push_back({key, bounds, primitive, primitive, count});
    return u32(m_runs.size() - 1);
}
} // namespace xray::render

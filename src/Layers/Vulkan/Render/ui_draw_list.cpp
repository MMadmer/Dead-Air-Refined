// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "ui_draw_list.h"

namespace xray::render
{
namespace
{
// Runs looked at for one of the same key.
constexpr u32 kLooked = 256;
// A thing over more tiles stands in a list of its own.
constexpr u32 kWide = 64;
} // namespace

UIDrawList::Cut UIDrawList::Clip(const Bounds& bounds, const Irect& scissor)
{
    if (bounds.x2 <= float(scissor.lt.x) || bounds.x1 >= float(scissor.rb.x) || bounds.y2 <= float(scissor.lt.y) ||
        bounds.y1 >= float(scissor.rb.y))
        return Cut::Nothing;
    if (bounds.x1 >= float(scissor.lt.x) && bounds.x2 <= float(scissor.rb.x) && bounds.y1 >= float(scissor.lt.y) &&
        bounds.y2 <= float(scissor.rb.y))
        return Cut::Whole;
    return Cut::Part;
}

UIDrawList::Tiles UIDrawList::TilesOf(const Bounds& bounds)
{
    const auto tile = [](float at, u32 count)
    {
        return at > 0.f ? (at < float(count * TilePixels) ? u32(at) / TilePixels : count - 1) : 0;
    };
    return {tile(bounds.x1, TilesAcross), tile(bounds.y1, TilesDown), tile(bounds.x2, TilesAcross),
        tile(bounds.y2, TilesDown)};
}

bool UIDrawList::CoveredAfter(u32 run, const Bounds& bounds, const Tiles& tiles) const
{
    if (run + 1 == m_runs.size())
        return false;

    if (tiles.count() > kWide)
    {
        for (u32 p = u32(m_primitives.size()); p-- > 0;)
            if (Covers(p, run, bounds))
                return true;
        return false;
    }

    for (const u32 p : m_wide)
        if (Covers(p, run, bounds))
            return true;
    for (u32 y = tiles.y1; y <= tiles.y2; ++y)
        for (u32 x = tiles.x1; x <= tiles.x2; ++x)
            for (u32 t = m_tiles[y * TilesAcross + x]; t != End; t = m_touches[t].next)
                if (Covers(m_touches[t].primitive, run, bounds))
                    return true;
    return false;
}

u32 UIDrawList::Add(const Key& key, const Bounds& bounds, u32 first, u32 count)
{
    if (m_tiles.empty())
        m_tiles.assign(TilesAcross * TilesDown, End);

    const Tiles tiles = TilesOf(bounds);
    const u32 primitive = u32(m_primitives.size());

    u32 run = u32(m_runs.size());
    for (u32 r = key.alone ? 0 : run, looked = 0; r-- > 0 && looked < kLooked; ++looked)
    {
        if (!(m_runs[r].key == key))
            continue;
        if (!CoveredAfter(r, bounds, tiles))
            run = r;
        break;
    }

    m_primitives.push_back({bounds, first, count, run, End});
    if (run == m_runs.size())
        m_runs.push_back({key, primitive, primitive, count});
    else
    {
        Run& joined = m_runs[run];
        m_primitives[joined.last].next = primitive;
        joined.last = primitive;
        joined.count += count;
    }

    if (tiles.count() > kWide)
        m_wide.push_back(primitive);
    else
        for (u32 y = tiles.y1; y <= tiles.y2; ++y)
            for (u32 x = tiles.x1; x <= tiles.x2; ++x)
            {
                u32& last = m_tiles[y * TilesAcross + x];
                m_touches.push_back({primitive, last});
                last = u32(m_touches.size() - 1);
            }
    return run;
}

void UIDrawList::Clear()
{
    m_runs.clear();
    m_primitives.clear();
    m_touches.clear();
    m_wide.clear();
    m_tiles.clear();
}
} // namespace xray::render

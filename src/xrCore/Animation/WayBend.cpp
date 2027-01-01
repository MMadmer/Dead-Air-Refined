// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrCore/Animation/WayBend.h"
#include "xrCore/Tuning.h"

#include <algorithm>

namespace
{
// configs\engine\motion_way.ltx
struct BendRules
{
    float most_apart, least_cosine;
    float stands, least_moved;

    void Read(const Tuning::Section& in)
    {
        in(most_apart, "most_apart");
        in(least_cosine, "least_cosine");
        in(stands, "stands");
        in(least_moved, "least_moved", EPS_L);
    }
};
const Tuning::Table<BendRules> g_bend{"engine_bent_way"};
} // namespace

bool WayBend::reaches(const Fmatrix& ends, const Fmatrix& mark)
{
    const float cosine = (ends.i.dotproduct(mark.i) + ends.j.dotproduct(mark.j) + ends.k.dotproduct(mark.k) - 1.f) * 0.5f;
    return ends.c.distance_to(mark.c) <= g_bend->most_apart && cosine >= g_bend->least_cosine;
}

bool WayBend::set(const float begins, const float ends, const std::span<const float> speeds)
{
    VERIFY(speeds.size() <= most_pieces);
    m_begins = begins;
    m_ends = ends;
    m_count = u32(speeds.size());
    if (!m_count || ends <= begins)
        return false;

    const float piece = (ends - begins) / float(m_count);
    float moved = 0.f;
    for (u32 i = 0; i < m_count; ++i)
    {
        moved += std::max(speeds[i] - g_bend->stands, 0.f) * piece;
        m_closed[i] = moved;
    }
    if (moved < g_bend->least_moved)
        return false;
    for (u32 i = 0; i < m_count; ++i)
        m_closed[i] /= moved;
    return true;
}

float WayBend::closed(const float seconds) const
{
    if (seconds >= m_ends)
        return 1.f;
    if (seconds <= m_begins)
        return 0.f;
    const float at = (seconds - m_begins) / (m_ends - m_begins) * float(m_count);
    const u32 piece = std::min(u32(at), m_count - 1);
    const float before = piece ? m_closed[piece - 1] : 0.f;
    return before + (m_closed[piece] - before) * std::min(at - float(piece), 1.f);
}

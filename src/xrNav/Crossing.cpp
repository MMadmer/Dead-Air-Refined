// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "Crossing.h"

#include "xrCore/Tuning.h"
#include "xrXms/xms_level_things.h"

namespace Nav
{
using XMS::ELevelLink;

namespace
{
// configs\engine\level_links.ltx.
struct LinkPace
{
    float ladder_speed, ledge_speed, slowest, shortest;

    void Read(const Tuning::Section& in)
    {
        in(ladder_speed, "ladder_speed", .01f);
        in(ledge_speed, "ledge_speed", .01f);
        in(slowest, "slowest", .01f);
        in(shortest, "shortest", .01f);
    }
};
const Tuning::Table<LinkPace> g_link_pace{"engine_level_links"};
} // namespace

Crossing::Crossing(const ELevelLink kind, const Fvector& from, const Fvector& to, const float speed, const float gravity)
    : m_kind(kind), m_from(from), m_to(to), m_gravity(gravity)
{
    const float pace = std::max(speed, g_link_pace->slowest);
    const float away = from.distance_to_xz(to), rise = _abs(to.y - from.y);
    switch (kind)
    {
    case ELevelLink::Jump:
    case ELevelLink::Drop:
        // Time enough to come down on the place it leads to, be it above or below.
        m_duration = std::max(away / pace, _sqrt(2.f * rise / gravity));
        break;
    case ELevelLink::Ladder:
    case ELevelLink::Climb:
    {
        const LinkPace& rules = *g_link_pace;
        const float climb = rise / (kind == ELevelLink::Ladder ? rules.ladder_speed : std::min(pace, rules.ledge_speed));
        m_duration = climb + away / pace;
        m_climb = m_duration > 0.f ? climb / m_duration : 0.f;
        break;
    }
    case ELevelLink::Door:
    case ELevelLink::Takeoff: m_duration = from.distance_to(to) / pace; break;
    }
    m_duration = std::max(m_duration, g_link_pace->shortest);
}

bool Crossing::may_wait() const { return m_kind == ELevelLink::Door; }

Fvector Crossing::at(const float time) const
{
    if (time <= 0.f)
        return m_from;
    if (time >= m_duration)
        return m_to;

    const float share = time / m_duration;
    Fvector place;
    place.lerp(m_from, m_to, share);
    switch (m_kind)
    {
    case ELevelLink::Jump:
    case ELevelLink::Drop: place.y += .5f * m_gravity * time * (m_duration - time); break;
    case ELevelLink::Ladder:
    case ELevelLink::Climb:
    {
        // Up is the wall first, down is the edge first.
        const bool up = m_to.y > m_from.y;
        const float before = up ? m_climb : 1.f - m_climb;
        const float first = before > 0.f ? std::min(share / before, 1.f) : 1.f;
        const float second = before < 1.f ? std::max(share - before, 0.f) / (1.f - before) : 0.f;
        const float climbed = up ? first : second, stepped = up ? second : first;
        place.set(m_from.x + (m_to.x - m_from.x) * stepped, m_from.y + (m_to.y - m_from.y) * climbed,
            m_from.z + (m_to.z - m_from.z) * stepped);
        break;
    }
    default: break;
    }
    return place;
}
} // namespace Nav

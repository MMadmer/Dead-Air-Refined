// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "combat/WeaponCore.h"

namespace combat
{
void WeaponCore::advance(const float dt, const bool held)
{
    m_clock.advance(dt, held);
    m_dt = dt;
    ++m_frame;
}

void WeaponCore::aim(const Line& line)
{
    m_follows = m_line_frame + 1 == m_frame;
    m_last_line = m_line;
    m_line = line;
    m_line_frame = m_frame;
}

Line WeaponCore::line_of_shot() const
{
    if (!m_follows || m_dt <= EPS)
        return m_line;
    const float back = std::min(m_clock.age() / m_dt, 1.f);
    Line line;
    line.position.lerp(m_line.position, m_last_line.position, back);
    line.direction.lerp(m_line.direction, m_last_line.direction, back).normalize_safe(m_line.direction);
    return line;
}

bool WeaponCore::rested(const float now, const float hold)
{
    const bool rested = !m_has_fired || now - m_last_shot >= hold;
    m_last_shot = now;
    m_has_fired = true;
    return rested;
}
} // namespace combat

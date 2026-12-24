// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "ClimbBody.h"

#include "Common/world/BodyLevel.h"

#include <algorithm>

namespace Nav
{
void ClimbBody::put(const SurfacePlace& place)
{
    m_now = place;
    m_leap.reset();
    rest();
}

void ClimbBody::rest()
{
    m_velocity = {};
    m_turned = 0.f;
}

void ClimbBody::go(const SurfacePlace& to, const float dt)
{
    m_velocity.sub(to.position, m_now.position).mul(1.f / dt);
    m_turned = BodyLevel::turned(m_now.up, to.up);
    m_now = to;
}

void ClimbBody::leap(const Leap& leap)
{
    m_leap = leap;
    m_time = 0.f;
}

void ClimbBody::fly(const float dt)
{
    // In a long frame it may turn right over, and a turn is told by its parts.
    constexpr int parts = 8;
    const float begin = m_time;
    m_time = std::min(m_time + dt, m_leap->duration());
    m_turned = 0.f;
    for (int part = 1; part <= parts; ++part)
    {
        const Fvector up = m_leap->up(begin + (m_time - begin) * float(part) / parts);
        m_turned += BodyLevel::turned(m_now.up, up);
        m_now.up = up;
    }
    if (m_time < m_leap->duration())
    {
        m_now.position = m_leap->at(m_time);
        m_velocity = m_leap->velocity(m_time);
        return;
    }
    m_now = m_leap->to();
    m_velocity = {};
    m_leap.reset();
}
} // namespace Nav

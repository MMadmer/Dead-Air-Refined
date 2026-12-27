// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "FarRules.h"

#include <algorithm>
#include <cmath>

namespace crowd::far_life
{
Limits limits(const int quality)
{
    constexpr Limits of_quality[]{{16, 350, 64}, {32, 500, 128}, {64, 700, 192}, {96, 1000, 256}};
    return of_quality[std::clamp(quality, 0, 3)];
}

Paces paces(const Kind kind) { return kind == Kind::Person ? Paces{1.1f, 2.2f, 4} : Paces{1.5f, 2.5f, 5}; }

Gait gait(const Look& look, const float speed, const Gait::Kind now)
{
    constexpr float reluctance = 1.1f;
    // Up to the speed he does this at, a little farther if he does it already.
    const auto is_up_to = [&](const Gait::Kind kind, const float limit) { return speed <= (now == kind ? limit * reluctance : limit); };
    const auto at_rate = [&](const Gait::Kind kind, const float of, const float least, const float most) {
        return Gait{kind, std::clamp(speed / of, least, most)};
    };
    if (look.walk <= 0 || is_up_to(Gait::Stands, 0.15f))
        return {};
    const bool has_stride = look.stride > look.walk;
    if (is_up_to(Gait::Walks, look.walk * 1.45f) || (!has_stride && look.run <= 0))
        return at_rate(Gait::Walks, look.walk, 0.5f, 1.6f);
    if (has_stride && (is_up_to(Gait::Strides, look.stride * 1.12f) || look.run <= 0))
        return at_rate(Gait::Strides, look.stride, 0.65f, 1.25f);
    return at_rate(Gait::Runs, look.run, 0.5f, 1.35f);
}

void Player::go_on(const Fvector& here, const float online, const float dt)
{
    constexpr float jump = 40; // metres in a second nobody goes at
    if (dt > 0)
    {
        const Fvector velocity = Fvector().sub(here, m_place).div(dt);
        if (!m_is_known || velocity.square_magnitude() > jump * jump)
            m_velocity.set(0, 0, 0);
        else
            m_velocity.lerp(m_velocity, velocity, std::min(dt * 2, 1.f));
        m_is_known = true;
        m_place = here;
    }
    m_online = online;
}

float Player::seconds_to(const Fvector& there) const
{
    constexpr float spare = 10, slowest = 1.5f, early = 1; // metres, metres in a second, seconds
    const Fvector way = Fvector().sub(there, m_place);
    const float distance = way.magnitude(), left = distance - m_online - spare;
    return left <= 0 ? 0.f : std::max(left / std::max(m_velocity.dotproduct(way) / distance, slowest) - early, 0.f);
}

bool FarFire::burns(const bool has_people, const bool is_put_out, const float dt)
{
    constexpr float kindling = 5; // seconds
    m_warm = has_people && !is_put_out ? std::min(m_warm + dt, kindling) : 0;
    return m_warm >= kindling;
}

float facing(const float cosine)
{
    const float share = std::clamp((cosine + 0.2f) / 1.1f, 0.f, 1.f);
    return 0.05f + 0.95f * share * share * (3 - 2 * share);
}

float lot(const u32 number, const u32 of_what)
{
    u32 mixed = (number + 1) * 0x9e3779b1u ^ (of_what + 1) * 0x85ebca77u;
    mixed = (mixed ^ mixed >> 15) * 0xc2b2ae3du;
    return float((mixed ^ mixed >> 13) & 0xffff) / 65536.f;
}
} // namespace crowd::far_life

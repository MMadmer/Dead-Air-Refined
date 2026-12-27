// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "creature/barrel.h"

#include "xrCore/Animation/Springs.h"

namespace barrel
{
Angles angles_of(const Fvector& direction)
{
    Angles angles;
    direction.getHP(angles.heading, angles.pitch);
    return angles;
}

Angles way(const Fvector& from, const Fvector& to)
{
    const Angles a = angles_of(from), b = angles_of(to);
    return {angle_normalize_signed(b.heading - a.heading), b.pitch - a.pitch};
}

float between(const Fvector& a, const Fvector& b) { return acosf(clampr(a.dotproduct(b), -1.f, 1.f)); }

Fvector brought(const Fvector& from, const Fvector& to, const float most)
{
    const float angle = between(from, to);
    if (angle <= most)
        return to;
    // Opposite directions have no plane to turn in.
    const float sine = _sin(angle);
    if (sine < EPS_L)
        return from;
    Fvector turned;
    turned.mul(from, _sin(angle - most) / sine);
    turned.mad(to, _sin(most) / sine);
    return turned.normalize();
}

Fvector origin(const Fvector& muzzle, const Fvector& grip, const Fvector& along, const Fvector& point)
{
    constexpr float least_way = .6f;
    const float length = _max(Fvector().sub(muzzle, grip).dotproduct(along), 0.f);
    const float ahead = Fvector().sub(point, muzzle).dotproduct(along);
    return Fvector().mad(muzzle, along, -clampr(least_way - ahead, 0.f, length));
}

float cone(const float reach, const bool moves, const float distance)
{
    constexpr float half_width = .3f, most_width = 25.f * degree;
    const float forgiven = (moves ? 3.f : 1.f) * degree;
    return reach + forgiven + _min(atan2f(half_width, _max(distance, EPS_L)), most_width);
}

void Laying::follow(const Angles& error, const float seconds)
{
    // Further than that the weapon is not held to aim at all.
    constexpr float most_error = 45.f * degree;
    if (_abs(error.heading) > most_error || _abs(error.pitch) > most_error)
    {
        relax(seconds);
        return;
    }
    constexpr float rate = 8.f, most_share = .25f;
    const float share = _min(springs::share(rate, seconds), most_share);
    m_turn.heading = clampr(m_turn.heading + error.heading * share, -most_laid, most_laid);
    m_turn.pitch = clampr(m_turn.pitch + error.pitch * share, -most_laid, most_laid);
}

void Laying::relax(const float seconds)
{
    constexpr float rate = 5.f;
    const float left = 1.f - springs::share(rate, seconds);
    m_turn.heading *= left;
    m_turn.pitch *= left;
}

void Patience::count(const bool settled, const bool held, const float seconds)
{
    if (settled)
        m_seconds = 0.f;
    else if (!held)
        m_seconds += seconds;
}

float Patience::reach(const float usual) const
{
    constexpr float grows = 2.f; // seconds, from the first one on
    return usual + (last_reach - usual) * clampr((m_seconds - 1.f) / grows, 0.f, 1.f);
}

void Shake::pass(const float seconds)
{
    constexpr float lasts = 1.2f; // seconds after the hardest blow
    m_share = _max(m_share - seconds / lasts, 0.f);
}

Bend bend(const Angles& look, const float chest, const float neck, const Angles& laid, const Angles& lead)
{
    constexpr float most_pitch = 75.f * degree;
    const Angles asked{look.heading * chest, look.pitch * chest};
    const Angles taken{clampr(asked.heading, -most_chest, most_chest), clampr(asked.pitch, -most_pitch, most_pitch)};

    Bend made;
    made.chest.heading = clampr(asked.heading + laid.heading, -most_chest, most_chest);
    made.chest.pitch = clampr(asked.pitch + laid.pitch, -most_pitch, most_pitch);
    // What the chest does not reach is left to the neck.
    made.neck.heading =
        clampr(look.heading * neck + (asked.heading - taken.heading) + lead.heading, -most_neck, most_neck);
    made.neck.pitch = clampr(look.pitch * neck + (asked.pitch - taken.pitch) + lead.pitch, -most_pitch, most_pitch);
    return made;
}

float over_shoulder(float heading, const float before)
{
    if (_abs(heading) > most_look && heading * before < 0.f)
        heading = -heading;
    return clampr(heading, -most_look, most_look);
}

bool Swing::passes(const float ahead, const float seconds)
{
    if (!m_begun || seconds <= 0.f)
    {
        m_ahead = ahead;
        m_begun = true;
        return false;
    }
    constexpr float least_speed = 3.f, past = .8f;
    const float speed = (ahead - m_ahead) / seconds;
    m_ahead = ahead;
    m_fastest = _max(m_fastest, speed);
    return m_fastest > least_speed && speed < m_fastest * past;
}
} // namespace barrel

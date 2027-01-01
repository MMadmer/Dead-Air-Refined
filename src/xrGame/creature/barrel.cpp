// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "creature/barrel.h"

#include "xrCore/Animation/Springs.h"

namespace barrel
{
const Tuning::Table<Hold> g_hold{"engine_barrel"};

void Hold::Read(const Tuning::Section& in)
{
    const auto angle = [&in](float& value, pcstr key) {
        in(value, key);
        value *= degree;
    };
    angle(still_reach, "still_reach");
    angle(moving_reach, "moving_reach");
    angle(last_reach, "last_reach");
    angle(most_laid, "most_laid");
    angle(most_chest, "most_chest");
    angle(most_neck, "most_neck");
    most_look = most_chest + most_neck;
    angle(most_pitch, "most_pitch");
    angle(most_thrown, "most_thrown");
    angle(most_aside, "most_aside");
    in(least_way, "least_way");
    in(half_width, "half_width");
    angle(most_width, "most_width");
    angle(forgiven_still, "forgiven_still");
    angle(forgiven_moving, "forgiven_moving");
    angle(most_error, "most_error");
    in(laying_rate, "laying_rate");
    in(most_share, "most_share");
    in(relax_rate, "relax_rate");
    in(lost_after, "lost_after");
    in(reach_grows, "reach_grows", .001f);
    in(over_after, "over_after");
    in(shake_lasts, "shake_lasts", .001f);
    in(throw_speed, "throw_speed");
    in(throw_past, "throw_past");
}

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
    const float length = _max(Fvector().sub(muzzle, grip).dotproduct(along), 0.f);
    const float ahead = Fvector().sub(point, muzzle).dotproduct(along);
    return Fvector().mad(muzzle, along, -clampr(g_hold->least_way - ahead, 0.f, length));
}

float cone(const float reach, const bool moves, const float distance)
{
    const Hold& hold = *g_hold;
    const float forgiven = moves ? hold.forgiven_moving : hold.forgiven_still;
    return reach + forgiven + _min(atan2f(hold.half_width, _max(distance, EPS_L)), hold.most_width);
}

void Laying::follow(const Angles& error, const float seconds)
{
    const Hold& hold = *g_hold;
    // Further than that the weapon is not held to aim at all.
    if (_abs(error.heading) > hold.most_error || _abs(error.pitch) > hold.most_error)
    {
        relax(seconds);
        return;
    }
    const float share = _min(springs::share(hold.laying_rate, seconds), hold.most_share);
    m_turn.heading = clampr(m_turn.heading + error.heading * share, -hold.most_laid, hold.most_laid);
    m_turn.pitch = clampr(m_turn.pitch + error.pitch * share, -hold.most_laid, hold.most_laid);
}

void Laying::relax(const float seconds)
{
    const float left = 1.f - springs::share(g_hold->relax_rate, seconds);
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
    const Hold& hold = *g_hold;
    return usual + (hold.last_reach - usual) * clampr((m_seconds - hold.lost_after) / hold.reach_grows, 0.f, 1.f);
}

void Shake::pass(const float seconds)
{
    m_share = _max(m_share - seconds / g_hold->shake_lasts, 0.f);
}

Bend bend(const Angles& look, const float chest, const float neck, const Angles& laid, const Angles& lead)
{
    const float most_chest = g_hold->most_chest, most_neck = g_hold->most_neck, most_pitch = g_hold->most_pitch;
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
    const float most_look = g_hold->most_look;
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
    const float speed = (ahead - m_ahead) / seconds;
    m_ahead = ahead;
    m_fastest = _max(m_fastest, speed);
    return m_fastest > g_hold->throw_speed && speed < m_fastest * g_hold->throw_past;
}
} // namespace barrel

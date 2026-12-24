// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "SolverRest.h"

namespace Solver
{
namespace
{
// What swings through one place a window apart does not rest there, however little it has moved in the end.
constexpr float quiet_speed = 0.3f, quiet_turning = 0.3f; // m/s and rad/s

Fvector turn_marks(const Fmatrix& place) { return Fvector().set(place.j.z, place.k.x, place.i.y); }
} // namespace

RestTest::RestTest(const SAllDDOParams& limits)
    : m_shift{limits.translational}, m_turn{limits.rotational}, m_window(limits.L2frames), m_left(limits.L2frames)
{
}

void RestTest::Verdict::judge(const Track& track, float value, float rate)
{
    const SOneDDOParams& limits = track.limits;
    const float factor = worldDisablingParams.reanable_factor;
    rests = rests && value < limits.velocity && rate < limits.acceleration;
    moves = moves || value > limits.velocity * factor || rate > limits.acceleration * factor;
}

void RestTest::restart(const Fmatrix& place, const Fvector& velocity, const Fvector& turning)
{
    m_shift = {m_shift.limits, place.c, velocity};
    m_turn = {m_turn.limits, turn_marks(place), turning};
    m_left = m_window;
    m_resting = false;
}

void RestTest::take(const Verdict& verdict) { m_resting = m_resting ? !verdict.moves : verdict.rests; }

void RestTest::step(Track& track, const Fvector& value, const Fvector& rate, Verdict& verdict) const
{
    const Fvector value_step = Fvector().sub(value, track.value), rate_step = Fvector().sub(rate, track.rate);
    track.value = value;
    track.rate = rate;
    track.value_way.add(value_step);
    track.rate_way.add(rate_step);
    verdict.judge(track, value_step.magnitude() * m_window, rate_step.magnitude() * m_window);
}

bool RestTest::update(const Fmatrix& place, const Fvector& velocity, const Fvector& turning)
{
    Verdict last;
    step(m_shift, place.c, velocity, last);
    step(m_turn, turn_marks(place), turning, last);
    take(last);
    if (--m_left)
        return m_resting;

    Verdict window;
    for (Track* const track : {&m_shift, &m_turn})
    {
        window.judge(*track, track->value_way.magnitude() / m_window, track->rate_way.magnitude() / m_window);
        track->value_way = track->rate_way = {};
    }
    window.rests = window.rests && velocity.magnitude() < quiet_speed && turning.magnitude() < quiet_turning;
    take(window);
    m_left = m_window;
    return m_resting;
}
} // namespace Solver

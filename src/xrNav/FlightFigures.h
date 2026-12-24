// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The figures a body flies besides the straight way: round a place, down to where it sits and up from there, an attack
// out of a dive, a leap aside. They say where to steer and how fast; the flight body does the flying.
#pragma once

#include "Crossing.h"
#include "FlightBody.h"

#include <utility>

namespace Nav
{
// The place on a circle so far round it from a body, going the way of the clock seen from above or against it.
Fvector place_round(const Fvector& centre, float radius, bool clockwise, const Fvector& from, float ahead);

// The place to steer at to get out of the line from a threat, `distance` away: to the side the body flies to already.
Fvector place_aside(const Fvector& from, const Fvector& course, const Fvector& threat, float distance);

// Between the place a body sits at and the air before it, by a link of the level: down it slows to a stand, up it comes
// to its pace.
class Touch
{
    Crossing m_way;
    bool m_down;
    float m_time{};

public:
    Touch(const Fvector& from, const Fvector& to, float pace, bool down);

    void go(float time) { m_time += time; }
    bool over() const { return m_time >= duration(); }
    float duration() const { return 2.f * m_way.duration(); }
    Fvector place() const;
};

// An attack out of a dive: up to where it begins, down on the prey, level through it and up again.
class Stoop
{
public:
    enum class Phase : u8
    {
        Climb,
        Turn, // to the prey, before it goes down
        Dive,
        Pass, // level, at the height of the prey
        PullOut,
        Over,
    };

    struct Plan
    {
        float height; // over the prey, where the dive begins and where the attack ends
        float angle; // of the dive
        float reach; // it strikes what is so near
        float speed; // of the dive
    };

    struct Prey
    {
        Fvector position;
        Fvector velocity;
    };

    explicit Stoop(const Plan& plan) : m_plan(plan) {}

    Phase phase() const { return m_phase; }
    // Once: it has come to the prey.
    bool take_strike() { return std::exchange(m_strikes, false); }
    // The prey is gone, or the way to it is shut: it comes up from where it is.
    void break_off(const FlightState& self);

    // The next step towards the prey.
    FlightOrder order(const FlightModel& model, const FlightState& self, const Prey& prey);

private:
    Plan m_plan;
    Phase m_phase{Phase::Climb};
    Fvector m_through{}; // the level course past the prey
    float m_up{}; // the height it ends at
    bool m_strikes{};

    void pass(const Fvector& way);
    void pull_out(float height);
};
} // namespace Nav

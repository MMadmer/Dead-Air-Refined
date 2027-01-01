// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "FlightFigures.h"

#include "xrCore/Tuning.h"
#include "xrXms/xms_level_things.h"

#include <algorithm>
#include <cmath>

namespace Nav
{
namespace
{
// configs\engine\flight_figures.ltx.
struct Figures
{
    float round_widest, aside_away;

    void Read(const Tuning::Section& in)
    {
        in(round_widest, "round_widest");
        in(aside_away, "aside_away");
    }
};
const Tuning::Table<Figures> g_figures{"engine_flight_figures"};

struct Attack
{
    float height_from;
    Fvector2 run_from;
    float turned_within, leads_most, aims_ahead, breaks_off_up, comes_up_within;

    void Read(const Tuning::Section& in)
    {
        in(height_from, "height_from");
        in(run_from, "run_from");
        in(turned_within, "turned_within");
        in(leads_most, "leads_most");
        in(aims_ahead, "aims_ahead");
        in(breaks_off_up, "breaks_off_up");
        in(comes_up_within, "comes_up_within");
    }
};
const Tuning::Table<Attack> g_attack{"engine_flight_attack"};

Fvector flattened(const Fvector& way) { return Fvector{way.x, 0.f, way.z}.normalize_safe(); }

// How far it goes while it comes out of its climb or its dive into level flight.
float way_to_level(const FlightModel& model, const FlightState& self)
{
    const float rate = model.climb.at(self.speed);
    return rate > EPS ? self.speed / rate * std::tan(_abs(self.pitch) / 2.f) : 0.f;
}
} // namespace

Fvector place_round(
    const Fvector& centre, const float radius, const bool clockwise, const Fvector& from, const float ahead)
{
    const float step = std::min(ahead / std::max(radius, EPS_L), g_figures->round_widest);
    const float heading = Fvector().sub(from, centre).getH() + (clockwise ? -step : step);
    return Fvector().setHP(heading, 0.f).mul(radius).add(centre);
}

Fvector place_aside(const Fvector& from, const Fvector& course, const Fvector& threat, const float distance)
{
    Fvector away = flattened(Fvector().sub(from, threat));
    if (away.square_magnitude() < EPS)
        away = flattened(course);
    Fvector aside{away.z, 0.f, -away.x};
    if (aside.dotproduct(course) < 0.f)
        aside.invert();
    aside.mad(away, g_figures->aside_away).normalize_safe();
    return Fvector().mad(from, aside, distance);
}

Touch::Touch(const Fvector& from, const Fvector& to, const float pace, const bool down)
    : m_way(XMS::ELevelLink::Takeoff, from, to, pace, FlightModel::gravity), m_down(down)
{
}

Fvector Touch::place() const
{
    const float part = std::min(m_time / duration(), 1.f);
    return m_way.at(m_way.duration() * (m_down ? part * (2.f - part) : part * part));
}

void Stoop::pass(const Fvector& way)
{
    m_through = flattened(way);
    m_phase = Phase::Pass;
}

void Stoop::pull_out(const float height)
{
    m_up = height;
    m_phase = Phase::PullOut;
}

void Stoop::break_off(const FlightState& self)
{
    if (m_phase < Phase::Dive)
        m_phase = Phase::Over;
    if (m_phase >= Phase::PullOut)
        return;
    pass(self.course());
    pull_out(self.position.y + m_plan.height * g_attack->breaks_off_up);
}

FlightOrder Stoop::order(const FlightModel& model, const FlightState& self, const Prey& prey)
{
    const Fvector between = Fvector().sub(prey.position, self.position);
    const float distance = between.magnitude(), across = std::hypot(between.x, between.z);
    const float run = m_plan.height / std::tan(m_plan.angle);

    if (m_phase == Phase::Climb && -between.y >= g_attack->height_from * m_plan.height && across >= g_attack->run_from.x * run &&
        across <= g_attack->run_from.y * run)
        m_phase = Phase::Turn;
    if (m_phase == Phase::Turn && angle_difference(between.getH(), self.heading) < g_attack->turned_within)
        m_phase = Phase::Dive;
    // Down to the height of the prey as it comes there, or past it already.
    if (m_phase == Phase::Dive && (distance <= way_to_level(model, self) || between.dotproduct(self.course()) <= 0.f))
        pass(self.course());
    if (m_phase == Phase::Pass && (distance <= m_plan.reach || between.dotproduct(m_through) <= 0.f))
    {
        m_strikes = distance <= m_plan.reach;
        pull_out(prey.position.y + m_plan.height);
    }
    if (m_phase == Phase::PullOut && self.position.y >= m_up - g_attack->comes_up_within)
        m_phase = Phase::Over;

    // What it steers at lies past what it has to turn within.
    const float ahead = std::max(g_attack->aims_ahead * way_to_level(model, self), self.speed);
    FlightOrder order{.end_speed = m_plan.speed, .pace = m_plan.speed};
    switch (m_phase)
    {
    case Phase::Climb:
    {
        order.pace = 0.f;
        const Fvector away = across > EPS_L ? flattened(between).invert() : flattened(self.course());
        order.aim = Fvector().mad(prey.position, away, run).add({0.f, m_plan.height, 0.f});
        break;
    }
    case Phase::Turn:
        order.pace = 0.f;
        order.aim = Fvector{prey.position.x, self.position.y, prey.position.z};
        break;
    case Phase::Dive:
        order.aim = Fvector().mad(
            prey.position, prey.velocity, std::min(distance / std::max(self.speed, EPS_L), g_attack->leads_most));
        break;
    case Phase::Pass:
        order.aim = Fvector().mad(self.position, m_through, ahead);
        order.aim->y = prey.position.y;
        break;
    case Phase::PullOut:
        order.aim = Fvector().mad(self.position, m_through, ahead);
        order.aim->y = m_up;
        break;
    case Phase::Over: break;
    }
    if (order.aim)
        order.left = self.position.distance_to(*order.aim);
    return order;
}
} // namespace Nav

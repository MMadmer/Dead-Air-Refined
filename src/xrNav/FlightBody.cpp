// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "FlightBody.h"

#include "xrCore/Tuning.h"

#include <algorithm>
#include <cmath>

namespace Nav
{
namespace
{
constexpr float Tick = FlightBody::step_time;

// configs\engine\flight_figures.ltx.
struct FlightCare
{
    float effort_time, brakes_early;

    void Read(const Tuning::Section& in)
    {
        in(effort_time, "effort_time");
        in(brakes_early, "brakes_early");
    }
};
const Tuning::Table<FlightCare> g_flight_care{"engine_flight_body"};

// How much of the way to its goal a value goes in a step, when it takes so long to come there.
float share_of(const float time) { return time > 0.f ? 1.f - std::exp(-Tick / time) : 1.f; }

Fvector direction_to(const Fvector& from, const Fvector& to) { return Fvector().sub(to, from).normalize_safe(); }

// Whether a body may go faster and still come to its end at `end` speed: by the speed it would brake from there.
bool may_speed_up(const float speed, const float end, const float left, const float forward, const float back)
{
    constexpr float shortest = .001f; // s of thrust
    const float peak = (back * (_sqr(speed) + 2.f * forward * left) + forward * _sqr(end)) / (back + forward);
    return _sqrt(std::max(peak, 0.f)) >= speed + shortest * forward;
}
} // namespace

float FlightModel::turn_rate(const float speed, const float off) const
{
    float rate = turn.at(speed);
    if (full_turn_at > 0.f)
        rate *= std::min((1.f - std::cos(off)) / (1.f - std::cos(full_turn_at)), 1.f);
    if (lift > 0.f && speed > EPS)
        rate = std::min(rate, lift / speed);
    if (steepest_bank > 0.f && speed > EPS)
        rate = std::min(rate, gravity * std::tan(steepest_bank) / speed);
    return rate;
}

float FlightModel::turn_radius(const float speed) const
{
    const float rate = turn_rate(speed, PI_DIV_2);
    return rate > EPS ? speed / rate : 0.f;
}

void FlightBody::place(const Fvector& position, const float heading, const float pitch, const float speed)
{
    m_now = {.position = position, .heading = heading, .pitch = pitch, .speed = speed, .hpb = {heading, pitch, 0.f}};
    m_before = m_now;
    m_rest = 0.f;
    m_drive = 0.f;
    m_goes = false;
}

void FlightBody::step(const FlightOrder& order)
{
    m_before = m_now;
    m_goes = true;
    FlightState& s = m_now;

    float heading = s.heading, pitch = s.pitch;
    if (order.aim)
        direction_to(s.position, *order.aim).getHP(heading, pitch);

    const float pull = model.weight * _sin(s.pitch);
    const float forward = model.thrust - pull, back = std::max(model.brake + pull, EPS_L);
    if (order.aim)
    {
        const float limit = s.pitch < 0.f ? std::max(model.fastest, model.dive_speed) : model.fastest;
        const float top = std::min(order.pace > 0.f ? order.pace : model.fastest, limit);
        const bool slows_down = s.speed > top || angle_difference(s.heading, heading) > model.slow_down_at;
        // A little early, sooner than a little past.
        const float left = order.left * g_flight_care->brakes_early;
        s.acceleration = !slows_down &&
                may_speed_up(s.speed, std::min(order.end_speed, top), left, std::max(forward, 0.f), back) ?
            forward :
            -back;
        steer(order, heading, pitch);
    }
    else
    {
        s.turning -= s.turning * share_of(model.turn_time);
        s.heading += s.turning * Tick;
        if (!fis_zero(s.speed - model.slowest))
            s.acceleration = s.speed > model.slowest ? -back : forward;
        else
        {
            s.acceleration = 0.f;
            s.speed = model.slowest;
        }
    }

    constexpr float fastest = 1000.f;
    s.position.mad(s.course(), s.speed * Tick + s.acceleration * Tick * Tick / 2.f);
    s.speed = std::clamp(s.speed + s.acceleration * Tick, std::min(s.speed, model.slowest), fastest);
    m_drive += (s.acceleration - m_drive) * share_of(g_flight_care->effort_time);

    lean(order, heading);
}

void FlightBody::steer(const FlightOrder& order, float& heading, float& pitch)
{
    FlightState& s = m_now;
    const float before = s.heading, off = angle_difference_signed(heading, s.heading);
    const float rate = model.turn_rate(s.speed, _abs(off));
    if (model.turn_time > 0.f)
    {
        // No faster than it can come out of it at its aim.
        const float wanted = std::min(rate, _abs(off) / (4.f * model.turn_time));
        s.turning += (std::copysign(wanted, off) - s.turning) * share_of(model.turn_time);
        s.heading = angle_normalize(s.heading + s.turning * Tick);
    }
    else
    {
        angle_lerp(s.heading, heading, rate, Tick);
        s.turning = angle_difference_signed(s.heading, before) / Tick;
    }

    bool levels = false;
    if (model.level_within > 0.f)
    {
        const float above = order.aim->y - s.position.y;
        levels = _abs(above) <= model.level_within;
        pitch = levels ? 0.f : std::copysign(model.steepest, above);
    }
    if (levels && model.level_time > 0.f)
        s.pitch -= s.pitch * share_of(model.level_time);
    else
        angle_lerp(s.pitch, std::clamp(pitch, -model.steepest, model.steepest), model.climb.at(s.speed), Tick);
}

void FlightBody::lean(const FlightOrder& order, const float heading)
{
    FlightState& s = m_now;
    if (!model.rotor)
    {
        const float bank = model.bank_by_turn > 0.f ? model.bank_by_turn * s.turning :
                                                      std::atan(s.speed * s.turning / FlightModel::gravity);
        s.hpb.set(s.heading, s.pitch, -bank);
        return;
    }
    float nose = s.heading, unused;
    if (order.look)
        direction_to(s.position, *order.look).getHP(nose, unused);
    angle_lerp(s.hpb.x, nose, model.turn.at(s.speed), Tick);
    const float dip = model.dip_by_speed * s.speed;
    angle_lerp(s.hpb.y, s.acceleration < 0.f ? dip : -dip, model.dip_rate, Tick);
    const float off = angle_difference_signed(heading, s.heading);
    angle_lerp(s.hpb.z, -off * model.bank_by_aim * s.speed, model.bank_rate, Tick);
}

FlightBody::Pose FlightBody::seen() const
{
    const float part = m_rest / Tick;
    const auto between = [part](const float from, const float to) {
        return from + angle_normalize_signed(to - from) * part;
    };
    const Fvector &from = m_before.hpb, &to = m_now.hpb;
    return {Fvector().lerp(m_before.position, m_now.position, part),
        {between(from.x, to.x), between(from.y, to.y), between(from.z, to.z)}};
}

float FlightBody::effort() const
{
    if (model.thrust <= 0.f)
        return 0.f;
    return clampr(model.upkeep + (m_drive + model.weight * _sin(m_now.pitch)) / model.thrust, 0.f, 1.f);
}
} // namespace Nav

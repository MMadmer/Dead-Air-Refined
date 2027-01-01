// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/flight.h"

#include "object/Level.h"

#include "xrCore/Tuning.h"
#include "xrSound/SoundEvent.h"

#include <algorithm>
#include "object/GameObject.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/IGame_Level.h"
#include "xrNav/AirPilot.h"

namespace
{
struct FlightHabits
{
    float seat_pace, seat_pace_least, seat_reach, seat_reach_least, seat_turning, seat_levelling;
    float waiting_round, dodge_time, glide_begins, glide_ends;

    void Read(const Tuning::Section& in)
    {
        in(seat_pace, "seat_pace", 1.f);
        in(seat_pace_least, "seat_pace_least");
        in(seat_reach, "seat_reach");
        in(seat_reach_least, "seat_reach_least");
        in(seat_turning, "seat_turning");
        in(seat_levelling, "seat_levelling");
        in(waiting_round, "waiting_round");
        in(dodge_time, "dodge_time");
        in(glide_begins, "glide_begins");
        in(glide_ends, "glide_ends");
    }
};
const Tuning::Table<FlightHabits> g_flight_habits{"engine_flight"};

// The pace it comes to a seat by and leaves it.
float pace_at_seat(const Nav::FlightModel& model)
{
    return std::max({model.slowest, model.fastest / g_flight_habits->seat_pace, g_flight_habits->seat_pace_least});
}

// Near enough to leave the way and go down: what lies within its turn it may never come to.
float reach_of_seat(const Nav::FlightModel& model)
{
    return std::max(
        g_flight_habits->seat_reach * model.turn_radius(pace_at_seat(model)), g_flight_habits->seat_reach_least);
}

// Whether something of the level stands before it.
bool stands_before(const Fvector& from, const Fvector& way, const float range)
{
    return range > 0.f &&
        Level().ObjectSpace.RayTest(from, Fvector(way).normalize_safe(), range, collide::rqtStatic, nullptr, nullptr);
}
} // namespace

void CFlight::begin(const Nav::AirBody& size, const bool flies)
{
    end();
    m_size = size;
    if (flies)
        return;
    const Nav::FlightState& now = body.now();
    m_place = Place::Seat;
    m_hpb = {now.heading, 0.f, 0.f};
    const float height = 2.f * size.half_height + size.radius;
    m_air = Fvector().mad(now.position, Fvector().setHP(now.heading, 0.f), height).add({0.f, height, 0.f});
}

void CFlight::end()
{
    m_route.land();
    leave_perch();
    m_task = {};
    m_touch.reset();
    m_place = Place::Air;
    m_dodges = 0.f;
    m_glides = false;
}

void CFlight::leave_perch()
{
    if (m_perch != LevelAir::NoPerch)
        LevelAir::leave_perch(std::exchange(m_perch, LevelAir::NoPerch));
}

void CFlight::take(const Task& task)
{
    m_task = task;
    if (!std::holds_alternative<std::monostate>(task) && (m_place == Place::Seat || m_place == Place::Settles))
        begin_touch(m_air, false);
}

void CFlight::hold(const Fvector& place)
{
    const Nav::FlightModel& model = body.model;
    if (model.slowest <= 0.f)
        go_to({.place = place});
    else
        circle({.centre = place,
            .radius = g_flight_habits->waiting_round * model.turn_radius(model.slowest),
            .pace = model.slowest});
}

void CFlight::land_at(const Fvector& seat, const Fvector& air)
{
    if (const Landing* const landing = std::get_if<Landing>(&m_task); landing && landing->seat.similar(seat))
        return;
    leave_perch();
    take(Landing{seat, air});
}

bool CFlight::perch(const Fvector& about, const float within)
{
    if (m_place != Place::Air)
        return false;
    const u32 found = LevelAir::take_perch(about, within);
    if (found == LevelAir::NoPerch)
        return false;
    const LevelAir::Perch perch = LevelAir::perch(found);
    land_at(perch.seat, perch.air);
    m_perch = found;
    return true;
}

void CFlight::attack(const Nav::Stoop::Plan& plan, const Nav::Stoop::Prey& prey)
{
    take(Nav::Stoop(plan));
    m_prey = prey;
}

void CFlight::dodge(const Fvector& threat)
{
    const float time = g_flight_habits->dodge_time;
    const Nav::FlightState& now = body.now();
    const float distance = std::max(now.speed, body.model.fastest) * time;
    if (m_place != Place::Air || m_dodges > 0.f || attacks())
        return;
    const Fvector place = Nav::place_aside(now.position, now.course(), threat, distance);
    const Fvector other = Fvector().sub(now.position, place).add(now.position);
    const bool this_way = m_route.free(now.position, place);
    if (!this_way && !m_route.free(now.position, other))
        return;
    m_aside = this_way ? place : other;
    m_dodges = time;
}

bool CFlight::take_strike()
{
    Nav::Stoop* const stoop = std::get_if<Nav::Stoop>(&m_task);
    return stoop && stoop->take_strike();
}

std::optional<Fvector> CFlight::goal() const
{
    if (const Goal* const to = std::get_if<Goal>(&m_task))
        return to->place;
    if (const Round* const round = std::get_if<Round>(&m_task))
        return Nav::place_round(round->centre, round->radius, round->clockwise, body.now().position, 0.f);
    if (const Landing* const landing = std::get_if<Landing>(&m_task))
        return landing->air;
    return std::nullopt;
}

void CFlight::turn(const CGameObject& object)
{
    using Phase = Nav::Stoop::Phase;
    const Nav::FlightState& now = body.now();
    if (m_place != Place::Air)
    {
        m_route.land();
        return;
    }
    if (!std::holds_alternative<Landing>(m_task))
        leave_perch();

    if (Nav::Stoop* const stoop = std::get_if<Nav::Stoop>(&m_task))
    {
        // Down it goes by sight; what stands before it on its way up ends the attack.
        const Fvector between = Fvector().sub(m_prey.position, now.position);
        if (stoop->phase() == Phase::Dive &&
            stands_before(now.position, between, between.magnitude() - m_size.radius))
            stoop->break_off(now);
        const Phase phase = stoop->phase();
        if ((phase == Phase::Climb || phase == Phase::Turn || phase == Phase::PullOut) &&
            stands_before(now.position, now.course(), now.speed + m_size.radius))
        {
            const Fvector wall = Fvector().add(now.position, now.course());
            Fvector away = Nav::place_aside(now.position, now.course(), wall, body.model.fastest);
            away.y += body.model.fastest;
            m_task = Goal{.place = away};
        }
        else if (stoop->phase() == Phase::Over)
            m_task = {};
    }

    const std::optional<Fvector> place = goal();
    m_route.fly(object, m_size, {now.position, now.velocity()}, place ? &*place : nullptr,
        body.model.turn_radius(body.model.fastest));
}

void CFlight::move(const float time)
{
    if (m_place == Place::Air)
    {
        body.go(time, [this](const Nav::FlightState& self) { return order(self); });
        if (m_touch)
            body.state().position = m_touch->place();
    }
    else if (m_touch)
        touch(time);

    m_glides = in_air() && effort() < (m_glides ? g_flight_habits->glide_ends : g_flight_habits->glide_begins);
}

Nav::FlightOrder CFlight::towards(const Nav::FlightState& self, const Goal& goal)
{
    const Nav::Aim aim = m_route.aim({self.position, self.velocity()}, goal.place, body.model.turn_radius(self.speed));
    return {.aim = aim.place, .left = aim.left, .end_speed = goal.end_speed, .pace = goal.pace};
}

Nav::FlightOrder CFlight::order(const Nav::FlightState& self)
{
    Nav::FlightOrder result;
    if (m_dodges > 0.f)
    {
        m_dodges -= Nav::FlightBody::step_time;
        result = {.aim = m_aside, .left = flt_max, .end_speed = flt_max};
    }
    else if (const Goal* const goal = std::get_if<Goal>(&m_task))
        result = towards(self, *goal);
    else if (const Round* const round = std::get_if<Round>(&m_task))
    {
        const float ahead = body.model.turn_radius(self.speed);
        const Fvector place = Nav::place_round(round->centre, round->radius, round->clockwise, self.position, ahead);
        result = towards(self, {.place = place, .end_speed = flt_max, .pace = round->pace});
    }
    else if (Nav::Stoop* const stoop = std::get_if<Nav::Stoop>(&m_task))
        result = stoop->order(body.model, self, m_prey);
    else if (const Landing* const landing = std::get_if<Landing>(&m_task); landing && m_place == Place::Air)
    {
        const float pace = pace_at_seat(body.model);
        if (self.position.distance_to(landing->air) > reach_of_seat(body.model))
            result = towards(self, {.place = landing->air, .end_speed = pace});
        else
        {
            m_air = landing->air;
            begin_touch(landing->seat, true);
        }
    }
    result.look = look;
    return result;
}

void CFlight::begin_touch(const Fvector& to, const bool down)
{
    const Nav::FlightState& now = body.now();
    if (m_place == Place::Air)
        m_hpb = now.hpb;
    m_touch.emplace(now.position, to, pace_at_seat(body.model), down);
    m_place = down ? Place::Settles : Place::Rises;

    // Down it comes level, up it leaves along its way.
    const Fvector way = Fvector().sub(to, now.position);
    m_hpb_there = {m_hpb.x, 0.f, 0.f};
    if (std::hypot(way.x, way.z) > EPS_L)
        way.getHP(m_hpb_there.x, m_hpb_there.y);
    m_hpb_there.y = down ? 0.f : std::clamp(m_hpb_there.y, -body.model.steepest, body.model.steepest);
}

void CFlight::touch(const float time)
{
    const float turns = deg2rad(g_flight_habits->seat_turning), levels = deg2rad(g_flight_habits->seat_levelling);
    if (time <= EPS)
        return;
    m_touch->go(time);
    angle_lerp(m_hpb.x, m_hpb_there.x, turns, time);
    angle_lerp(m_hpb.y, m_hpb_there.y, levels, time);
    angle_lerp(m_hpb.z, m_hpb_there.z, levels, time);

    Nav::FlightState& state = body.state();
    const Fvector place = m_touch->place(), way = Fvector().sub(place, state.position);
    const float length = way.magnitude();
    if (length > EPS)
        Fvector(way).div(length).getHP(state.heading, state.pitch);
    state.speed = length / time;
    state.position = place;
    if (!m_touch->over())
        return;

    const bool down = m_place == Place::Settles;
    body.place(place, m_hpb.x, m_hpb.y, down ? 0.f : pace_at_seat(body.model));
    m_place = down ? Place::Seat : Place::Air;
    m_touch.reset();
}

Nav::FlightBody::Pose CFlight::pose() const
{
    return m_place == Place::Air ? body.seen() : Nav::FlightBody::Pose{body.now().position, m_hpb};
}

float CFlight::effort() const
{
    switch (m_place)
    {
    case Place::Seat: return 0.f;
    case Place::Settles:
    case Place::Rises: return 1.f;
    default: return body.effort();
    }
}

FlightNumbers::FlightNumbers(const SoundEvent& sound)
    : m_speed(sound.number("speed")), m_climb(sound.number("climb")), m_load(sound.number("load"))
{
}

void FlightNumbers::tell(SoundEvent& sound, const CFlight& flight) const
{
    sound.set(m_speed, flight.speed());
    sound.set(m_climb, flight.climb());
    sound.set(m_load, flight.effort());
}

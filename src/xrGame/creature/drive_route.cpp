// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/drive_route.h"

#include "creature/ai/perception/transparency.h"
#include "object/frame_systems.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "level/level_roads.h"
#include "level/restricted_object.h"

#include <algorithm>
#include "Common/world/ControlIntent.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrCore/Tuning.h"
#include "xrEngine/IGame_Level.h"
#include "xrNav/Avoidance.h"
#include "xrNav/Floor.h"
#include "xrNav/Pursuit.h"
#include "xrNav/RoadPilot.h"
#include "xrNav/RoadSpace.h"
#include "xrNav/TileStore.h"

namespace
{
struct DriverHabits
{
    u32 no_road_rest, look_again, waits_for_others, pushes_for;
    float off_line, next_section_at, sees_standing, sees_over, stands_still;
    u32 most_standing, most_stuck, most_unseen;
    float got_on, unseen_size, sees_through;
    float looks_ahead, looks_least, gap, stops_before, slowest;
    float looks_apart, looks_over;
    u32 looks_most;

    void Read(const Tuning::Section& in)
    {
        in(no_road_rest, "no_road_rest");
        in(look_again, "look_again");
        in(waits_for_others, "waits_for_others");
        in(pushes_for, "pushes_for");
        in(off_line, "off_line");
        in(next_section_at, "next_section_at");
        in(sees_standing, "sees_standing");
        in(sees_over, "sees_over");
        in(stands_still, "stands_still");
        in(most_standing, "most_standing");
        in(most_stuck, "most_stuck");
        in(got_on, "got_on");
        in(most_unseen, "most_unseen", 1);
        in(unseen_size, "unseen_size");
        in(sees_through, "sees_through");
        in(looks_ahead, "looks_ahead");
        in(looks_least, "looks_least");
        in(gap, "gap");
        in(stops_before, "stops_before");
        in(slowest, "slowest", EPS_L);
        in(looks_apart, "looks_apart", EPS_L);
        in(looks_over, "looks_over");
        in(looks_most, "looks_most");
    }
};
const Tuning::Table<DriverHabits> g_driver_habits{"engine_vehicle_drivers"};

// Leaves, glass and wire hide as much of the ground as their materials say.
bool sees_ground(const Fvector& eyes, const Fvector& place)
{
    Fvector way = Fvector(place).sub(eyes);
    const float range = way.magnitude();
    if (range < EPS_L)
        return true;
    const auto dims = [](collide::rq_result& met, void* const clear) {
        float& left = *static_cast<float*>(clear);
        left *= Perception::transparency(met.O, met.element);
        return left > g_driver_habits->sees_through;
    };
    static collide::rq_results met;
    float clear = 1.f;
    Level().ObjectSpace.RayQuery(
        met, collide::ray_defs(eyes, way.div(range), range, CDB::OPT_CULL, collide::rqtStatic), dims, &clear, nullptr, nullptr);
    return clear > g_driver_habits->sees_through;
}
} // namespace

CDriveRoute::CDriveRoute(const CGameObject& body, const CRestrictedObject* restrictions, const Nav::Vehicle& vehicle)
    : Agent(GameFrame::paths, {.failures = 1, .rest = g_driver_habits->no_road_rest, .of_the_question = true}), m_body(body),
      m_restrictions(restrictions), m_vehicle(vehicle), m_balls(balls_of(vehicle)), m_goals(g_driver_habits->look_again)
{
}

void CDriveRoute::go(const CGameObject& driver, const Place& place, const std::span<const Goal> goals)
{
    using enum Nav::Pursuit::Look;
    const u32 now = Device.dwTimeGlobal;
    const Goal& first = goals.front();
    const Goal* const second = goals.size() > 1 ? &goals[1] : nullptr;
    const Nav::Pursuit::Look look = m_goals.look(*this, place.position, first.position, second ? &second->position : nullptr,
        now, [this] { return holds() && !waits_too_long() && !is_stuck(); });
    if (look == Waits)
        return;
    if (look != Holds)
        m_asks = Asks::Way;
    else if (left_on_line() > g_driver_habits->next_section_at)
        return;
    else if (!m_whole)
        m_asks = Asks::Section;
    else if (second && m_goals.wants_second())
        m_asks = Asks::Leg;
    else
        return;

    m_space = &LevelRoads::of(m_vehicle.body);
    switch (m_asks)
    {
    case Asks::Way:
        if (look == Anew)
        {
            m_unseen.clear();
            m_stuck_times = 0;
        }
        else if (is_stuck())
        {
            if (m_unseen.size() >= g_driver_habits->most_unseen)
                m_unseen.erase(m_unseen.begin());
            m_unseen.push_back(m_stuck_by);
            ++m_stuck_times;
        }
        m_stuck_since.reset();
        if (m_stuck_times >= g_driver_habits->most_stuck)
        {
            // It rests as after a search in vain, and then looks for a way as if nothing had stood there.
            m_line.clear();
            m_point = m_seen = 0;
            m_unseen.clear();
            m_stuck_times = 0;
            m_goals.finds_nothing();
            count(false, now);
            return;
        }
        m_goals.asks_first(first.position, now);
        m_from = place;
        m_ahead_there = first.ahead;
        m_waits_since.reset();
        see_standing(place.position);
        break;
    case Asks::Section:
        m_goals.asks_section(now);
        m_from.position = m_line.back().place();
        break;
    case Asks::Leg:
    {
        const Nav::RoadPoint& end = m_line.back();
        m_goals.asks_second(second->position, u32(m_line.size()) - 1, now);
        m_from = {.position = end.place(), .ahead = {end.pose.ahead_x(), 0.f, end.pose.ahead_z()}};
        m_ahead_there = second->ahead;
        m_whole = false;
        see_standing(m_from.position);
        break;
    }
    }
    ask(&driver, now);
}

void CDriveRoute::see_standing(const Fvector& place)
{
    Fbox around;
    around.set(place, place);
    const DriverHabits& habits = *g_driver_habits;
    bodies_in(around.grow({habits.sees_standing, habits.sees_over, habits.sees_standing}), m_body, m_vehicle.body.step,
        m_others);
    m_standing = m_unseen;
    for (const Nav::Traveller& other : m_others)
        if (other.velocity.square_magnitude() < _sqr(habits.stands_still))
            m_standing.push_back({other.position, other.radius});
    // The search looks at each of them wherever it looks for room.
    if (m_standing.size() <= habits.most_standing)
        return;
    std::ranges::nth_element(m_standing, m_standing.begin() + habits.most_standing, {},
        [&](const Nav::RoadObstacle& standing) { return standing.place.distance_to_sqr(place); });
    m_standing.resize(habits.most_standing);
}

bool CDriveRoute::holds()
{
    const auto are_same = [this] {
        for (size_t i = m_point; i < m_line.size(); ++i)
        {
            const Fvector2 place{m_line[i].pose.x, m_line[i].pose.z};
            if (!m_space->is_same(Fbox2().set(place, place).grow(m_vehicle.length), m_since))
                return false;
        }
        return true;
    };
    return !m_line.empty() && !m_ends_here && std::abs(m_aside) < g_driver_habits->off_line &&
        (m_whole || size_t(m_point) + 1 < m_line.size()) &&
        Nav::still_holds(m_space->changes(), m_since, are_same);
}

bool CDriveRoute::waits_too_long() const
{
    return m_waits_since && Device.dwTimeGlobal - *m_waits_since > g_driver_habits->waits_for_others;
}

bool CDriveRoute::is_stuck() const
{
    return m_stuck_since && Device.dwTimeGlobal - *m_stuck_since > g_driver_habits->pushes_for;
}

void CDriveRoute::mind_stuck(const Place& place, const float speed, const float wanted)
{
    const float size = g_driver_habits->unseen_size;
    if (wanted == 0.f || std::abs(speed) > g_driver_habits->stands_still)
    {
        m_stuck_since.reset();
        if (m_stuck_times && place.position.distance_to(m_stuck_at) > g_driver_habits->got_on)
            m_stuck_times = 0;
        return;
    }
    if (m_stuck_since)
        return;
    m_stuck_since = Device.dwTimeGlobal;
    m_stuck_at = place.position;
    const float end = wanted > 0.f ? m_vehicle.length - m_vehicle.behind + size : -m_vehicle.behind - size;
    m_stuck_by = {.place = Fvector().mad(place.position, place.ahead, end), .radius = size};
}

float CDriveRoute::left_on_line() const
{
    float left = 0.f;
    for (size_t i = size_t(m_point) + 1; i < m_line.size(); ++i)
        left += m_line[i].pose.distance_to(m_line[i - 1].pose);
    return left;
}

void CDriveRoute::appear(const Place& place, const float speed)
{
    svector<Nav::Traveller, 8> body;
    for (const float ball : m_balls.ahead)
        body.push_back({.position = Fvector().mad(place.position, place.ahead, ball),
            .velocity = Fvector().mul(place.ahead, speed), .radius = m_balls.radius, .yields = false});
    m_among_others.is_at({body.begin(), body.size()}, {0.f, 1.f, 0.f});
}

float CDriveRoute::pace_among_others(const Place& place, const float pace)
{
    const DriverHabits& habits = *g_driver_habits;
    const float looks_ahead = habits.looks_ahead, gap = habits.gap;
    if (m_line.empty())
        return pace;
    const float brakes = 2.f * m_vehicle.slows_down;
    const float sees = std::max(pace * looks_ahead, habits.looks_least);
    Fbox line;
    line.set(place.position, place.position);
    float seen = 0.f;
    for (size_t i = size_t(m_point) + 1; i < m_line.size() && seen < sees; ++i)
    {
        line.modify(m_line[i].place());
        seen += m_line[i].pose.distance_to(m_line[i - 1].pose);
    }
    line.grow(m_vehicle.length);
    bodies_in(Fbox(line).grow(sees), m_body, m_vehicle.body.step, m_others);
    // Those who do not come to the line meanwhile.
    std::erase_if(m_others, [&](const Nav::Traveller& other) {
        return !Fbox(line).grow(other.radius + other.velocity.magnitude() * looks_ahead).contains(other.position);
    });
    if (m_others.empty())
        return pace;

    // Whether it would come nearer to one of them than it is now, when both go on, and touch it.
    const auto meets = [&](const Nav::RoadPoint& point, const float time) {
        for (const float ball : m_balls.ahead)
        {
            const Fvector there{point.pose.x + ball * point.pose.ahead_x(), point.y, point.pose.z + ball * point.pose.ahead_z()};
            const Fvector here = Fvector().mad(place.position, place.ahead, ball);
            for (const Nav::Traveller& other : m_others)
            {
                const Fvector then = Fvector().mad(other.position, other.velocity, time);
                const float reach = m_balls.radius + other.radius + gap, apart = then.distance_to_xz(there);
                if (apart < reach && apart < here.distance_to_xz(other.position) && _abs(then.y - there.y) < m_vehicle.body.height)
                    return true;
            }
        }
        return false;
    };
    float gone = 0.f;
    for (size_t i = size_t(m_point) + 1; i < m_line.size() && gone < sees; ++i)
    {
        // Where it goes the other way it stands and looks again.
        if (i > size_t(m_point) + 1 && m_line[i].backwards != m_line[i - 1].backwards)
            break;
        const Nav::RoadPoint& point = m_line[i];
        gone += point.pose.distance_to(m_line[i - 1].pose);
        if (meets(point, std::min(gone / std::max(pace, habits.slowest), looks_ahead)))
        {
            const float allowed = std::sqrt(brakes * std::max(gone - habits.stops_before, 0.f));
            return allowed < habits.slowest ? 0.f : std::min(pace, allowed);
        }
    }
    return pace;
}

float CDriveRoute::pace_by_sight(const Place& place, const Sight& sight, const float pace)
{
    const float apart = g_driver_habits->looks_apart, low = g_driver_habits->looks_over;
    const u32 most = g_driver_habits->looks_most;
    // Backwards it goes slowly enough.
    if (size_t(m_point) + 1 >= m_line.size() || m_line[m_point + 1].backwards)
        return pace;

    const float nose = m_vehicle.length - m_vehicle.behind;
    m_seen = std::max(m_seen, m_point + 1);
    float seen = place.position.distance_to_xz(m_line[m_point + 1].place()) - nose;
    for (u32 i = m_point + 1; i < m_seen; ++i)
        seen += m_line[i].pose.distance_to(m_line[i + 1].pose);
    for (u32 looks = 0; looks < most && Nav::speed_within(m_vehicle, seen) < pace;)
    {
        u32 next = m_seen;
        float way = 0.f;
        while (way < apart && size_t(next) + 1 < m_line.size() && !m_line[next + 1].backwards)
        {
            ++next;
            way += m_line[next].pose.distance_to(m_line[next - 1].pose);
        }
        // It stands there, whatever comes after.
        if (next == m_seen)
            return pace;
        // The ground right before the vehicle is under his nose.
        if (seen + way > apart)
        {
            const Fvector there = m_line[next].place().add({0.f, low, 0.f});
            if (there.distance_to(sight.eyes) > sight.reach || !sees_ground(sight.eyes, there))
                break;
            ++looks;
        }
        m_seen = next;
        seen += way;
    }
    return std::min(pace, Nav::speed_within(m_vehicle, std::max(seen, apart)));
}

ControlIntent CDriveRoute::drive(
    const Place& place, const float speed, const float steer, const float fastest, const Sight& sight)
{
    appear(place, speed);
    const Nav::RoadPose at{place.position.x, place.position.z, Nav::heading_of(place.ahead)};
    Nav::Driving driving = Nav::drive_along(m_vehicle, m_line, m_point, at, speed, Nav::curvature_of(m_vehicle, steer));
    m_aside = driving.aside;
    m_goals.stands_at_end(driving.is_there && m_whole && !m_line.empty());

    float pace = std::min(std::abs(driving.speed), fastest);
    if (pace > 0.f)
        pace = pace_by_sight(place, sight, pace);
    const float allowed = pace > 0.f ? pace_among_others(place, pace) : 0.f;
    if (pace > 0.f && allowed == 0.f)
        m_waits_since = m_waits_since.value_or(Device.dwTimeGlobal);
    else if (pace > 0.f)
        m_waits_since.reset();
    driving.speed = driving.speed < 0.f ? -allowed : allowed;
    mind_stuck(place, speed, driving.speed);
    return Nav::pedals(m_vehicle, driving, speed);
}

Nav::Outcome CDriveRoute::solve(const bool begins)
{
    if (begins && m_asks == Asks::Section)
        m_search.go_further();
    else if (begins)
        m_search.begin(*m_space, m_floor, m_vehicle, m_from.position, Nav::heading_of(m_from.ahead), m_goals.asked(),
            m_ahead_there ? std::optional(Nav::heading_of(*m_ahead_there)) : std::nullopt, m_standing);

    // The border is this worker's, and the next slice may be another one's.
    const u32 from = m_restrictions ? m_floor.node_under(m_from.position) : Nav::Floor::None;
    if (from == Nav::Floor::None)
        return m_search.go_on();
    const u32 to = m_floor.node_under(m_goals.asked());
    m_restrictions->add_border(from, to != Nav::Floor::None ? to : from);
    const Nav::Outcome outcome = m_search.go_on();
    m_restrictions->remove_border();
    return outcome;
}

void CDriveRoute::answer(const Nav::Outcome outcome)
{
    const bool found = outcome == Nav::Outcome::Found, further = m_asks != Asks::Way;
    if (!found && m_asks == Asks::Leg && m_goals.stops_at_first(Device.dwTimeGlobal))
    {
        m_whole = true;
        return;
    }
    // The way to the end of the line is still there: from there it is looked for anew.
    m_ends_here = further && !found;
    if (m_ends_here)
        return;
    if (found)
        m_goals.finds();
    else
        m_goals.finds_nothing();
    // What it has passed is behind it.
    const u32 passed = further ? m_point : u32(m_line.size());
    m_line.erase(m_line.begin(), m_line.begin() + passed);
    m_point = 0;
    m_seen = m_seen > passed ? m_seen - passed : 0;
    m_goals.cut(passed);
    m_whole = found && m_search.is_whole();
    // When the ground has changed since, what was found before is of the old one: the way holds no longer.
    if (!further)
        m_since = m_search.since();
    if (!found)
        return;
    // A section begins with the point the one before it ends at, and so does the line to the next goal.
    const xr_vector<Nav::RoadPoint>& line = m_search.line();
    m_line.insert(m_line.end(), line.begin() + (further ? 1 : 0), line.end());
    Nav::set_speeds(m_vehicle, m_line);
}

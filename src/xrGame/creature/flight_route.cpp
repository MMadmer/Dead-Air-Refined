// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/flight_route.h"
#include "creature/road_user.h"

#include "object/frame_systems.h"
#include "object/GameObject.h"
#include "level/level_air.h"

#include <algorithm>
#include "xrNav/AirPilot.h"
#include "xrNav/AirSpace.h"
#include "xrNav/Avoidance.h"
#include "xrNav/Path.h"
#include "xrNav/TileStore.h"

namespace
{
struct FlightSearches
{
    u32 no_way_rest, look_again;

    void Read(const Tuning::Section& in)
    {
        in(no_way_rest, "no_way_rest");
        in(look_again, "look_again");
    }
};
const Tuning::Table<FlightSearches> g_flight_searches{"engine_flight"};
} // namespace

// Another goal is heard at once.
CFlightRoute::CFlightRoute()
    : Agent(GameFrame::paths, {.failures = 1, .rest = g_flight_searches->no_way_rest, .of_the_question = true}),
      m_pursuit(g_flight_searches->look_again)
{
}

CFlightRoute::~CFlightRoute() { land(); }

void CFlightRoute::fly(
    const CGameObject& object, const Nav::AirBody& body, const Place& place, const Fvector* goal, const float turn)
{
    if (!m_space)
    {
        m_space = &LevelAir::of(body);
        LevelAir::take_off(*this);
    }
    m_place = place;
    m_place_time = Device.fTimeGlobal;
    if (!goal)
    {
        give_up();
        m_pursuit.ends();
        m_line.clear();
        m_nowhere = false;
        return;
    }

    // Whether its way still holds is seen on a worker, as often as another one is looked for.
    const u32 now = Device.dwTimeGlobal;
    switch (m_pursuit.look(*this, place.position, *goal, m_space->voxel(), now, [] { return false; }))
    {
    case Nav::Pursuit::Look::Anew:
        // Straight, until the way there is known.
        m_line.clear();
        m_nowhere = false;
        break;
    case Nav::Pursuit::Look::Again: break;
    default: return;
    }
    m_pursuit.asks(*goal, now);
    m_from = place.position;
    m_from_point = m_point;
    m_turn = turn;
    ask(&object, now);
}

void CFlightRoute::land()
{
    if (!m_space)
        return;
    give_up();
    LevelAir::land(*this);
    m_space = nullptr;
    m_pursuit.ends();
    m_line.clear();
    m_nowhere = false;
}

Nav::Aim CFlightRoute::aim(const Place& place, const Fvector& goal, const float ahead)
{
    Nav::Aim result{goal, place.position.distance_to(goal)};
    if (!m_space)
        return result;
    if (!m_line.empty())
    {
        const Nav::Aim along = Nav::aim_along(*m_space, m_line, place.position, m_point, ahead);
        // The goal may have moved a little since the way was found.
        if (!along.place.similar(m_line.back().position))
            result = along;
    }
    result.place = pass_others(place, result.place, goal);
    return result;
}

bool CFlightRoute::free(const Fvector& from, const Fvector& to) const
{
    return !m_space || m_space->look(from, to) != Nav::AirSpace::Sight::Blocked;
}

Fvector CFlightRoute::pass_others(const Place& place, const Fvector& aim, const Fvector& goal) const
{
    const float radius = m_space->body().radius;
    constexpr u32 most = 64;
    svector<Nav::Traveller, most> others;
    for (const CFlightRoute* flight : LevelAir::flights())
    {
        const float its_radius = flight->m_space->body().radius;
        // Nobody minds what is far smaller.
        if (flight == this || its_radius < radius / g_passing->far_smaller || others.size() == most)
            continue;
        const auto& [position, velocity] = flight->m_place;
        const Fvector now = Fvector().mad(position, velocity, Device.fTimeGlobal - flight->m_place_time);
        // Whoever is at the very place it flies to does not keep it from there.
        if (now.distance_to(goal) >= g_passing->at_goal * (radius + its_radius))
            others.push_back({now, velocity, its_radius, radius >= its_radius / g_passing->far_smaller});
    }
    return Nav::evade(*m_space, {place.position, place.velocity, radius}, aim, {others.begin(), others.end()});
}

// What is left of the line is still free. By the last piece it comes to a place that may have no room, so that one is taken
// as it was found.
bool CFlightRoute::holds()
{
    const Fvector& goal = m_pursuit.goal();
    if (m_line.empty() || m_line.back().position.distance_to(goal) > m_space->voxel() ||
        m_space->look(m_from, goal) == Nav::AirSpace::Sight::Clear)
        return false;
    const auto is_end_same = [&] {
        Fbox end;
        end.set(goal, goal);
        end.modify(m_line.back().position);
        end.modify(m_line[m_line.size() - 2].position);
        return m_space->is_same(end, m_since);
    };
    if (m_line.size() > 1 && !Nav::still_holds(m_space->changes(), m_since, is_end_same))
        return false;
    Fvector from = m_from;
    for (size_t next = size_t(m_from_point) + 1; next + 1 < m_line.size(); ++next)
    {
        if (m_space->look(from, m_line[next].position) == Nav::AirSpace::Sight::Blocked)
            return false;
        from = m_line[next].position;
    }
    return true;
}

Nav::Outcome CFlightRoute::solve(const bool begins)
{
    if (begins)
    {
        m_kept = holds();
        if (m_kept)
            return Nav::Outcome::Found;
        m_search.begin(*m_space, m_from, m_pursuit.goal(), m_turn);
    }
    return m_search.go_on();
}

void CFlightRoute::answer(const Nav::Outcome outcome)
{
    m_nowhere = outcome == Nav::Outcome::NoWay;
    if (m_kept)
        return;
    m_line.clear();
    if (outcome == Nav::Outcome::Found)
        m_line.swap(m_search.line());
    m_point = 0;
    m_since = m_search.since();
}

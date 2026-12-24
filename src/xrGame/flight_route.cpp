// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "flight_route.h"

#include "frame_systems.h"
#include "GameObject.h"
#include "level_air.h"

#include <algorithm>

namespace
{
// Another goal is heard at once.
constexpr Nav::Patience NoWayRests{.failures = 1, .rest = 5000, .of_the_question = true};
constexpr u32 LookAgain = 1000; // ms
} // namespace

CFlightRoute::CFlightRoute() : Agent(GameFrame::paths, NoWayRests) {}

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
        m_asked_at.reset();
        m_line.clear();
        return;
    }

    // A goal that goes on, as one that is followed does, is still reached by the way to where it was: a search for it is let
    // finish, or none ever would.
    const float moved = m_goal.distance_to(*goal);
    if (!m_asked_at || moved > std::max(m_space->voxel(), place.position.distance_to(*goal) / 4.f))
    {
        // Straight, until its own way is known.
        forget_failures();
        m_line.clear();
    }
    else if (waits() || (moved <= m_space->voxel() && Device.dwTimeGlobal - *m_asked_at < LookAgain))
        return;
    m_goal = *goal;
    m_from = place.position;
    m_from_point = m_point;
    m_turn = turn;
    ask(&object, Device.dwTimeGlobal);
    m_asked_at = Device.dwTimeGlobal;
}

void CFlightRoute::land()
{
    if (!m_space)
        return;
    give_up();
    LevelAir::land(*this);
    m_space = nullptr;
    m_asked_at.reset();
    m_line.clear();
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
        if (flight == this || its_radius < radius / 4.f || others.size() == most)
            continue;
        const auto& [position, velocity] = flight->m_place;
        const Fvector now = Fvector().mad(position, velocity, Device.fTimeGlobal - flight->m_place_time);
        // Whoever is at the very place it flies to does not keep it from there.
        if (now.distance_to(goal) >= 1.5f * (radius + its_radius))
            others.push_back({now, velocity, its_radius, radius >= its_radius / 4.f});
    }
    return Nav::evade(*m_space, {place.position, place.velocity, radius}, aim, {others.begin(), others.end()});
}

// What is left of the line is still free. By the last piece it comes to a place that may have no room, so that one is taken
// as it was found.
bool CFlightRoute::holds() const
{
    if (m_line.empty() || m_line.back().position.distance_to(m_goal) > m_space->voxel() || m_changes != m_space->changes() ||
        m_space->look(m_from, m_goal) == Nav::AirSpace::Sight::Clear)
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
        m_search.begin(*m_space, m_from, m_goal, m_turn);
    }
    return m_search.go_on();
}

void CFlightRoute::answer(const Nav::Outcome outcome)
{
    if (m_kept)
        return;
    m_line.clear();
    if (outcome == Nav::Outcome::Found)
        m_line.swap(m_search.line());
    m_point = 0;
    m_changes = m_space->changes();
}

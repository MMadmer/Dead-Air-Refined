// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "surface_route.h"

#include "ai_space.h"
#include "frame_systems.h"
#include "GameObject.h"
#include "level_surfaces.h"
#include "restricted_object.h"

#include "xrAICore/Navigation/level_graph.h"

#include <algorithm>

// ---- The ground ----

u32 CCrawlerFloor::node_under(const Fvector& place) const
{
    const CLevelGraph& graph = ai().level_graph();
    return graph.valid_vertex_position(place) ? graph.vertex_id(place) : None;
}

Fvector CCrawlerFloor::place_of(const u32 node) const { return ai().level_graph().vertex_position(node); }

float CCrawlerFloor::height(const u32 node, const Fvector& place) const
{
    return ai().level_graph().vertex_plane_y(node, place.x, place.z);
}

CCrawlerFloor::Neighbours CCrawlerFloor::neighbours(const u32 node) const
{
    const CLevelGraph& graph = ai().level_graph();
    Neighbours result;
    result.fill(None);
    CLevelGraph::const_iterator link, end;
    graph.begin(node, link, end);
    for (u32& next : result)
    {
        if (link == end)
            break;
        if (const u32 there = graph.value(node, link); graph.valid_vertex_id(there))
            next = there;
        ++link;
    }
    return result;
}

float CCrawlerFloor::cell() const { return ai().level_graph().header().cell_size(); }

bool CCrawlerFloor::is_open(const u32 node) const { return ai().level_graph().is_accessible(node); }

// Up there the border of a restrictor is easily passed over between two of its nodes, so the place itself is judged.
bool CCrawlerFloor::is_open_above(const u32 node) const { return !m_restrictions || m_restrictions->accessible(node); }

bool CCrawlerFloor::go_straight(const u32 from_node, const Fvector& from, const u32 to_node, const Fvector& to,
    xr_vector<Nav::PathPoint>& points) const
{
    const CLevelGraph& graph = ai().level_graph();
    if (!graph.create_straight_path<true>(from_node, graph.v2d(from), graph.v2d(to), points, Nav::PathPoint{}, false, false) ||
        points.back().vertex_id != to_node)
        return false;
    points.back().position = to;
    return true;
}

// ---- The route ----

namespace
{
constexpr Nav::Patience NoWayUpRests{.failures = 1, .rest = 5000, .of_the_question = true};
constexpr u32 LookAgainForWayUp = 1000; // ms
constexpr u32 WaitsForRoom = 2000;
} // namespace

CSurfaceRoute::CSurfaceRoute(const CRestrictedObject* restrictions)
    : Agent(GameFrame::paths, NoWayUpRests), m_restrictions(restrictions), m_floor(restrictions)
{
}

void CSurfaceRoute::go(const CGameObject& object, const float radius, const Nav::SurfacePlace& place,
    const Nav::SurfacePlace& goal, const Nav::SurfaceTaste& taste)
{
    m_among_others.is_at({place.position, m_velocity, radius}, place.up);

    const Nav::SurfaceSpace& space = LevelSurfaces::of(radius);
    const float cell = space.grid().cell;
    const float moved = m_goal.position.distance_to(goal.position);
    // A goal that goes on, as one that is followed does, is still reached by the way to where it was: a search for it is let
    // finish, or none ever would.
    if (!m_asked_at || &space != m_space || moved > std::max(cell, place.position.distance_to(goal.position) / 4.f))
        forget_failures();
    else if (waits() || (moved <= cell && holds(place.position)) || Device.dwTimeGlobal - *m_asked_at < LookAgainForWayUp)
        return;
    m_space = &space;
    m_from = place;
    m_goal = goal;
    m_taste = taste;
    ask(&object, Device.dwTimeGlobal);
    m_asked_at = Device.dwTimeGlobal;
}

void CSurfaceRoute::stop()
{
    give_up();
    m_asked_at.reset();
    m_line.clear();
    m_nowhere = false;
    m_among_others.leave();
    m_velocity = {};
    m_waits_since.reset();
}

std::optional<MotionTarget> CSurfaceRoute::step(const Fvector& from, const float distance, const float speed)
{
    const Fvector velocity = std::exchange(m_velocity, {});
    if (m_line.empty())
        return std::nullopt;
    if (size_t(m_point) + 1 >= m_line.size())
    {
        const Nav::PathPoint& end = m_line.back();
        return MotionTarget{.point = end.position, .up = end.up, .speed = speed, .mode = end.mode, .last = true};
    }
    const Nav::Step step = Nav::advance(m_line, from, m_point, distance);
    MotionTarget target = Nav::target_of(step, m_line, m_point, speed);
    target.up = Nav::up_at(m_line, m_point, target.point);
    pass_others(from, velocity, distance, target);
    return target;
}

void CSurfaceRoute::pass_others(const Fvector& from, const Fvector& velocity, const float distance, MotionTarget& target)
{
    constexpr float horizon = 2.f, looks_ahead = .5f; // seconds
    constexpr u32 tries = 5;

    const Fvector way = Fvector().sub(target.point, from);
    const float length = way.magnitude();
    if (length < EPS_L || distance < EPS_L || target.speed < EPS_L)
        return;
    const Fvector wanted = Fvector().mul(way, target.speed / length);
    m_velocity = wanted;
    // Nobody steps aside in the air or on an edge.
    const bool goes = target.mode == Locomotion::Walk || target.mode == Locomotion::Surface;
    if (!goes || std::abs(way.dotproduct(target.up)) > .3f * length)
        return;

    const Nav::Traveller self{from, velocity, m_space->radius()};
    Nav::Avoidance avoidance(self, horizon, target.speed, &target.up);
    m_among_others.mind_others(avoidance, self, target.up, m_goal.position);
    const auto go_by = [&](const Fvector& another) {
        target.point.mad(from, another, std::min(length, distance) / target.speed);
        target.speed = another.magnitude();
        target.last = false;
        m_velocity = another;
    };
    for (u32 i = 0; i < tries; ++i)
    {
        const Fvector another = avoidance.velocity(wanted);
        if (another.similar(wanted, target.speed * .05f))
        {
            m_waits_since.reset();
            return;
        }
        const float pace = another.magnitude();
        if (pace < target.speed * .01f)
            break;
        if (is_open(from, Fvector().mad(from, another, looks_ahead), target.up))
        {
            go_by(another);
            return;
        }
        avoidance.hold_back(Fvector().mul(another, 1.f / pace), pace / 4.f);
    }
    // There is no room to pass: it lets the others by, but does not wait for ever for one who waits as well.
    if (!m_waits_since)
        m_waits_since = Device.dwTimeGlobal;
    if (Device.dwTimeGlobal - *m_waits_since < WaitsForRoom)
        go_by({});
}

bool CSurfaceRoute::is_open(const Fvector& from, const Fvector& to, const Fvector& up)
{
    constexpr float floor = .7f; // of the cosine
    const float near_ground = m_space->grid().cell / 2.f;
    const u32 here = m_floor.node_under(from), there = m_floor.node_under(to);
    if (there != Nav::SurfaceFloor::None && !m_floor.is_open_above(there))
        return false;
    if (up.y > floor && here != Nav::SurfaceFloor::None && std::abs(m_floor.height(here, from) - from.y) < near_ground)
    {
        if (there == Nav::SurfaceFloor::None)
            return false;
        m_aside.clear();
        return m_floor.go_straight(here, from, there, to, m_aside);
    }
    const u32 pieces = 1 + u32(from.distance_to(to) / near_ground);
    for (u32 i = 1; i <= pieces; ++i)
        if (!m_space->holds(Fvector().lerp(from, to, float(i) / float(pieces)), up))
            return false;
    return true;
}

// The surfaces are those the line was found over, and the creature is by it.
bool CSurfaceRoute::holds(const Fvector& place) const
{
    if (m_line.empty() || m_changes != m_space->changes())
        return false;
    const u32 next = std::min(m_point + 1, u32(m_line.size()) - 1);
    const Fvector &begin = m_line[m_point].position, &end = m_line[next].position;
    const Fvector way = Fvector().sub(end, begin);
    const float length = way.square_magnitude();
    const float part = length > EPS ? std::clamp(Fvector().sub(place, begin).dotproduct(way) / length, 0.f, 1.f) : 0.f;
    return place.distance_to(Fvector().mad(begin, way, part)) < 2.f * m_space->grid().cell;
}

Nav::Outcome CSurfaceRoute::solve(const bool begins)
{
    if (begins)
        m_search.begin(*m_space, m_floor, m_taste, m_from, m_goal);

    // The border is this worker's, and the next slice may be another one's.
    const u32 from = m_restrictions ? m_floor.node_under(m_from.position) : Nav::SurfaceFloor::None;
    if (from == Nav::SurfaceFloor::None)
        return m_search.go_on();
    const u32 to = m_floor.node_under(m_goal.position);
    m_restrictions->add_border(from, to != Nav::SurfaceFloor::None ? to : from);
    const Nav::Outcome outcome = m_search.go_on();
    m_restrictions->remove_border();
    return outcome;
}

void CSurfaceRoute::answer(const Nav::Outcome outcome)
{
    m_nowhere = outcome != Nav::Outcome::Found;
    m_line.clear();
    if (!m_nowhere)
        m_line.swap(m_search.line());
    m_point = 0;
    m_changes = m_search.changes();
}

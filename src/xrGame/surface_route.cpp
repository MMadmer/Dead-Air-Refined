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
} // namespace

CSurfaceRoute::CSurfaceRoute(const CRestrictedObject* restrictions)
    : Agent(GameFrame::paths, NoWayUpRests), m_restrictions(restrictions), m_floor(restrictions)
{
}

void CSurfaceRoute::go(const CGameObject& object, const float radius, const Nav::SurfacePlace& place,
    const Nav::SurfacePlace& goal, const Nav::SurfaceTaste& taste)
{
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
}

std::optional<MotionTarget> CSurfaceRoute::step(const Fvector& from, const float distance, const float speed)
{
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
    return target;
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

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/surface_route.h"

#include "object/frame_systems.h"
#include "object/GameObject.h"
#include "level/level_surfaces.h"
#include "level/restricted_object.h"

#include <algorithm>
#include "base/ai_space.h"
#include "Common/world/BodyFrame.h"
#include "Common/world/MotionTarget.h"
#include "xrNav/Avoidance.h"
#include "xrNav/Floor.h"
#include "xrNav/SurfaceFloor.h"
#include "xrNav/SurfaceSpace.h"
#include "xrNav/SurfaceTile.h"
#include "xrNav/TileStore.h"
#include "xrCore/Tuning.h"

// ---- The ground ----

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
// configs\engine\creature_drives.ltx
struct ClimbWayData
{
    u32 rests_for;      // ms
    u32 looks_again;    // ms
    u32 waits_for_room; // ms
    float others_for;   // seconds
    float looks_ahead;  // seconds
    u32 tries;
    float steep;
    float same_within;
    float stands_under;
    float held_back;
    float ground_from; // the cosine of a slope

    void Read(const Tuning::Section& in)
    {
        in(rests_for, "rests_for");
        in(looks_again, "looks_again");
        in(waits_for_room, "waits_for_room");
        in(others_for, "others_for", EPS_L);
        in(looks_ahead, "looks_ahead");
        in(tries, "tries");
        in(steep, "steep");
        in(same_within, "same_within");
        in(stands_under, "stands_under");
        in(held_back, "held_back", 1.f);
        in(ground_from, "ground_from");
    }
};
const Tuning::Table<ClimbWayData> g_climb_way{"engine_drives_climb_way"};
} // namespace

CSurfaceRoute::CSurfaceRoute(const CRestrictedObject* restrictions)
    : Agent(GameFrame::paths, {.failures = 1, .rest = g_climb_way->rests_for, .of_the_question = true}),
      m_restrictions(restrictions), m_floor(restrictions), m_pursuit(g_climb_way->looks_again)
{
}

void CSurfaceRoute::go(const CGameObject& object, const float radius, const Nav::SurfacePlace& place,
    const Nav::SurfacePlace& goal, const Nav::SurfaceTaste& taste)
{
    const Nav::Traveller body{place.position, m_velocity, radius};
    m_among_others.is_at({&body, 1}, place.up);

    const Nav::SurfaceSpace& space = LevelSurfaces::of(radius);
    if (&space != m_space)
        m_pursuit.ends();
    m_space = &space;
    const u32 now = Device.dwTimeGlobal;
    switch (m_pursuit.look(*this, place.position, goal.position, space.grid().cell, now, [&] { return holds(place.position); }))
    {
    case Nav::Pursuit::Look::Anew:
    case Nav::Pursuit::Look::Again: break;
    default: return;
    }
    m_pursuit.asks(goal.position, now);
    m_from = place;
    m_goal_up = goal.up;
    m_taste = taste;
    ask(&object, now);
}

void CSurfaceRoute::stop()
{
    give_up();
    m_pursuit.ends();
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
    const Fvector way = Fvector().sub(target.point, from);
    const float length = way.magnitude();
    if (length < EPS_L || distance < EPS_L || target.speed < EPS_L)
        return;
    const Fvector wanted = Fvector().mul(way, target.speed / length);
    m_velocity = wanted;
    // Nobody steps aside in the air or on an edge.
    const bool goes = target.mode == Locomotion::Walk || target.mode == Locomotion::Surface;
    if (!goes || std::abs(way.dotproduct(target.up)) > g_climb_way->steep * length)
        return;

    const Nav::Traveller self{from, velocity, m_space->radius()};
    Nav::Avoidance avoidance(self, g_climb_way->others_for, target.speed, &target.up);
    m_among_others.mind_others(avoidance, self, target.up, m_pursuit.goal());
    const auto go_by = [&](const Fvector& another) {
        target.point.mad(from, another, std::min(length, distance) / target.speed);
        target.speed = another.magnitude();
        target.last = false;
        m_velocity = another;
    };
    for (u32 i = 0; i < g_climb_way->tries; ++i)
    {
        const Fvector another = avoidance.velocity(wanted);
        if (another.similar(wanted, target.speed * g_climb_way->same_within))
        {
            m_waits_since.reset();
            return;
        }
        const float pace = another.magnitude();
        if (pace < target.speed * g_climb_way->stands_under)
            break;
        if (is_open(from, Fvector().mad(from, another, g_climb_way->looks_ahead), target.up))
        {
            go_by(another);
            return;
        }
        avoidance.hold_back(Fvector().mul(another, 1.f / pace), pace / g_climb_way->held_back);
    }
    // There is no room to pass: it lets the others by, but does not wait for ever for one who waits as well.
    if (!m_waits_since)
        m_waits_since = Device.dwTimeGlobal;
    if (Device.dwTimeGlobal - *m_waits_since < g_climb_way->waits_for_room)
        go_by({});
}

bool CSurfaceRoute::is_open(const Fvector& from, const Fvector& to, const Fvector& up)
{
    const float near_ground = m_space->grid().cell / 2.f;
    const u32 here = m_floor.node_under(from), there = m_floor.node_under(to);
    if (there != Nav::SurfaceFloor::None && !m_floor.is_open_above(there))
        return false;
    if (up.y > g_climb_way->ground_from && here != Nav::SurfaceFloor::None &&
        std::abs(m_floor.height(here, from) - from.y) < near_ground)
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

bool CSurfaceRoute::holds(const Fvector& place)
{
    const auto are_same = [this] {
        for (size_t i = m_point; i + 1 < m_line.size(); ++i)
        {
            Fbox piece;
            piece.set(m_line[i].position, m_line[i].position);
            piece.modify(m_line[i + 1].position);
            if (!m_space->is_same(piece.grow(m_space->grid().cell), m_since))
                return false;
        }
        return true;
    };
    if (m_line.empty() || !Nav::still_holds(m_space->changes(), m_since, are_same))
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
        m_search.begin(*m_space, m_floor, m_taste, m_from, {m_pursuit.goal(), m_goal_up});

    // The border is this worker's, and the next slice may be another one's.
    const u32 from = m_restrictions ? m_floor.node_under(m_from.position) : Nav::SurfaceFloor::None;
    if (from == Nav::SurfaceFloor::None)
        return m_search.go_on();
    const u32 to = m_floor.node_under(m_pursuit.goal());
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
    m_since = m_search.since();
}

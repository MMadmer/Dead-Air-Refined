// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The way of a crawler to a place, over the ground, walls, ceilings and roofs. It says where it is and where it goes to,
// and is told how to go on; what holds it on a surface is its own matter. Nothing of it is saved.
#pragma once

#include "level_floor.h"
#include "road_user.h"

#include "xrNav/Pursuit.h"
#include "xrNav/SurfaceSearch.h"

#include <optional>
#include "xrNav/Path.h"
#include "xrEngine/Feel_Touch.h"

struct MotionTarget;
namespace Nav { class SurfaceFloor; }
namespace Nav { class SurfaceSpace; }

class CGameObject;
class CRestrictedObject;

// The level's graph as one creature may go over it.
class CCrawlerFloor final : public CLevelFloor<Nav::SurfaceFloor>
{
public:
    explicit CCrawlerFloor(const CRestrictedObject* restrictions) : m_restrictions(restrictions) {}

    bool is_open_above(u32 node) const override;
    bool go_straight(u32 from_node, const Fvector& from, u32 to_node, const Fvector& to,
        xr_vector<Nav::PathPoint>& points) const override;

private:
    const CRestrictedObject* m_restrictions; // or null
};

class CSurfaceRoute final : public Nav::Agent
{
public:
    // The restrictions are those of the creature, or null when it has none; they outlive the route.
    explicit CSurfaceRoute(const CRestrictedObject* restrictions);

    // On its way from here on, a ball of a radius. Said again as long as it goes: the way is looked for anew when the goal
    // has moved, the surfaces have changed or the creature is off its way. Until another way is known it has the old one.
    void go(const CGameObject& object, float radius, const Nav::SurfacePlace& place, const Nav::SurfacePlace& goal,
        const Nav::SurfaceTaste& taste);
    void stop();

    // Empty while no way is known and where there is none.
    Nav::PathView line() const { return m_line; }
    // What is still before it.
    Nav::PathView ahead() const { return line().subspan(std::min(size_t(m_point) + 1, m_line.size())); }
    // The last question was answered, and nothing leads there.
    bool leads_nowhere() const { return m_nowhere && !waits(); }
    // Where a step of so many metres from a place leads along the way: the place, its "up" and by which means it is come
    // to. Nothing without a way. It passes others who go over surfaces or drive, and then it is slower or beside the way.
    // While the picture is drawn it is asked from any thread, for one creature from one at a time.
    std::optional<MotionTarget> step(const Fvector& from, float distance, float speed);
    // The node of the level's graph under a place on the way: a creature on a wall is still somewhere on the level. None
    // when there is no ground.
    u32 node_under(const Fvector& place) const { return m_floor.node_under(place); }

private:
    const CRestrictedObject* const m_restrictions;
    const CCrawlerFloor m_floor;

    // the question
    const Nav::SurfaceSpace* m_space{};
    Nav::Pursuit m_pursuit;
    Nav::SurfacePlace m_from{};
    Fvector m_goal_up{};
    Nav::SurfaceTaste m_taste;

    // the answer
    xr_vector<Nav::PathPoint> m_line;
    u32 m_point{}; // the last one it has passed
    u32 m_since{}; // the changes of the surfaces the line was found with
    bool m_nowhere{};

    // what is found
    Nav::SurfaceSearch m_search;

    // among the others
    CRoadUser m_among_others;
    Fvector m_velocity{};
    std::optional<u32> m_waits_since; // for room to pass
    xr_vector<Nav::PathPoint> m_aside;

    // The surfaces along the line are what they were, and the creature is by it.
    bool holds(const Fvector& place);
    void pass_others(const Fvector& from, const Fvector& velocity, float distance, MotionTarget& target);
    // Whether it can go aside there over the surface it is on.
    bool is_open(const Fvector& from, const Fvector& to, const Fvector& up);

    Nav::Outcome solve(bool begins) override;
    void answer(Nav::Outcome outcome) override;
};

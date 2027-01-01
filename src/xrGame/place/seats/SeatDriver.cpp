// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/seats/SeatDriver.h"

#include "creature/CustomMonster.h"
#include "Common/world/ControlIntent.h"
#include "object/Level.h"
#include "base/ai_space.h"
#include "creature/da_ai_senses.h"
#include "creature/movement_manager.h"
#include "object/seats/Seat.h"
#include "creature/seats/SeatDrive.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path_storage.h"
#include "creature/drive_route.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "object/PhysicsShellHolder.h"
#include "object/seats/SeatDef.h"
#include "object/seats/SeatOccupant.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "xrNav/Vehicle.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\seats.ltx
struct DriverOfSeat
{
    float sees, sees_unlit, lights_on, lights_off;
    u32 gives_up;
    float track_step;
    u32 track_most;
    float catches_up, creeps;

    void Read(const Tuning::Section& in)
    {
        in(sees, "sees");
        in(sees_unlit, "sees_unlit");
        in(lights_on, "lights_on");
        in(lights_off, "lights_off");
        in(gives_up, "gives_up");
        in(track_step, "track_step");
        in(track_most, "track_most", 1);
        in(catches_up, "catches_up");
        in(creeps, "creeps");
    }
};
const Tuning::Table<DriverOfSeat> g_driver_of_seat{"engine_seats_driver"};

// Where a path leads from a point: by the weights of its links, and back only where there is nowhere else.
u32 point_after(const CPatrolPath::CVertex& point, const u32 before)
{
    u32 next = DriveCourse::NoPlace, back = DriveCourse::NoPlace;
    float weights = 0.f;
    for (const auto& edge : point.edges())
    {
        if (edge.vertex_id() == before)
        {
            back = before;
            continue;
        }
        weights += edge.weight();
        if (next == DriveCourse::NoPlace || ::Random.randF(weights) < edge.weight())
            next = edge.vertex_id();
    }
    return next != DriveCourse::NoPlace ? next : back;
}

// How far he sees the ground: into the fog, and in the dark by the lights he drives with.
float reach_of_sight(const SeatDrive& drive)
{
    const float clear = g_driver_of_seat->sees, unlit = g_driver_of_seat->sees_unlit;
    const float far_off = clear * DaAi::Sense::fog_sight_factor(clear);
    const float lit = std::min(far_off, drive.lights_burn ? std::max(drive.lights, unlit) : unlit);
    return far_off + (lit - far_off) * DaAi::Sense::darkness();
}
} // namespace

void SeatDriver::begin(const Errand errand, const Fvector& place, const u32 id, const float fastest)
{
    // The last word holds: what he was told to hold before, the hand brake among it, he lets go of.
    m_body.sitting().order({});
    m_errand = errand;
    m_state = State::Drives;
    m_fastest = fastest > 0.f ? fastest : flt_max;
    m_missed = 0;
    m_course.clear();
    m_course.add(place, id);
    if (m_route)
        m_route->turn_to(place);
}

void SeatDriver::go_to(const Fvector& place, const std::optional<Fvector>& ahead_there, const float fastest)
{
    begin(Errand::Place, place, 0, fastest);
    m_course.look_there(ahead_there);
}

bool SeatDriver::go_to_point(const pcstr path, const float fastest)
{
    const CPatrolPath* const found = ai().patrol_paths().path(path, true);
    const CPatrolPath::CVertex* const point = found ? found->vertex(0) : nullptr;
    if (!point)
        return false;
    begin(Errand::Point, point->data().position(), 0, fastest);
    m_path = found;
    return true;
}

bool SeatDriver::go_along(const pcstr path, const float fastest)
{
    const CPatrolPath* const found = ai().patrol_paths().path(path, true);
    const CPatrolPath::CVertex* const nearest = found ? found->point(m_body.Position()) : nullptr;
    if (!nearest)
        return false;
    begin(Errand::Path, nearest->data().position(), nearest->vertex_id(), fastest);
    m_path = found;
    m_last = nearest->vertex_id();
    m_before_last = DriveCourse::NoPlace;
    return true;
}

void SeatDriver::go_after(const CGameObject& leader, const float gap, const float fastest)
{
    begin(Errand::Follow, leader.Position(), 0, fastest);
    m_leader = leader.ID();
    m_gap = std::max(gap, 0.f);
    m_track = leader.Position();
}

void SeatDriver::stop()
{
    m_errand = Errand::None;
    m_state = State::Rests;
    m_route.reset();
}

void SeatDriver::look_at_point()
{
    const Fvector& place = m_path->vertex(0)->data().position();
    m_course.stop(0).place = place;
    if (const CPatrolPath::CVertex* const seen = m_path->vertex(1))
        m_course.look_there(Fvector().sub(seen->data().position(), place));
}

void SeatDriver::look_along_path()
{
    constexpr size_t known = 3; // the way he looks at a place is known with the one after it
    // A path made by a script may move.
    for (size_t i = 0; i < m_course.left(); ++i)
        if (const CPatrolPath::CVertex* const point = m_path->vertex(m_course.stop(i).id))
            m_course.stop(i).place = point->data().position();

    while (m_course.left() < known)
    {
        const u32 next = point_after(*m_path->vertex(m_last), m_before_last);
        if (next == DriveCourse::NoPlace)
            return;
        m_course.add(m_path->vertex(next)->data().position(), next);
        m_before_last = std::exchange(m_last, next);
    }
}

CPhysicsShellHolder* SeatDriver::look_after_leader()
{
    IGameObject* leader = Level().Objects.net_Find(m_leader);
    // Who sits is where his seat is.
    if (CEntityAlive* const body = leader ? leader->cast_entity_alive() : nullptr; body && body->sitting().seat())
        leader = &body->sitting().seat()->object();
    if (!leader || leader == m_driven)
        return nullptr;
    if (leader->Position().distance_to(m_track) > g_driver_of_seat->track_step)
    {
        m_track = leader->Position();
        m_course.add(m_track, 0);
        if (m_course.left() > g_driver_of_seat->track_most)
            pass_over();
    }
    return leader->cast_physics_shell_holder();
}

// As fast as he goes, faster the farther behind, and nowhere when near enough.
float SeatDriver::pace_after(CPhysicsShellHolder& leader, const SeatDrive& drive) const
{
    const float nose = drive.vehicle.length - drive.vehicle.behind;
    const float between = drive.position.distance_to(leader.Position()) - nose - leader.Radius();
    Fvector velocity{};
    leader.PHGetLinearVell(velocity);
    const float pace = velocity.magnitude() + (between - m_gap) * g_driver_of_seat->catches_up;
    return pace < g_driver_of_seat->creeps ? 0.f : std::min(pace, m_fastest);
}

void SeatDriver::turn_to_next()
{
    if (m_course.left() < 2)
        return;
    if (m_route->take_passed() || m_route->is_there())
    {
        m_course.pass(true);
        m_missed = 0;
    }
    else if (m_route->leads_nowhere() && m_missed < g_driver_of_seat->gives_up)
    {
        pass_over();
        ++m_missed;
    }
}

void SeatDriver::pass_over()
{
    m_course.pass(false);
    m_route->turn_to(m_course.stop(0).place);
}

// The engine runs, and the lights burn when it is dark.
static void mind_switches(const SeatDrive& drive, ControlIntent& intent)
{
    if (!drive.engine_runs)
        intent.pressed |= ControlIntent::Engine;
    const float darkness = DaAi::Sense::darkness();
    const float dusk = g_driver_of_seat->lights_on, day = g_driver_of_seat->lights_off;
    if (drive.lights > 0.f && (drive.lights_burn ? darkness < day : darkness > dusk))
        intent.pressed |= ControlIntent::Lights;
}

void SeatDriver::drive(const Seat& seat, ControlIntent& intent)
{
    if (m_errand == Errand::None)
        return;
    SeatDrive now;
    if (seat.def().role != SeatRole::Driver || !seat.host().drive_of(now))
    {
        m_route.reset();
        m_state = State::CannotDrive;
        return;
    }
    if (!m_route || m_driven != &seat.object())
    {
        m_driven = &seat.object();
        m_route = xr_make_unique<CDriveRoute>(*m_driven, &m_body.movement().restrictions(), now.vehicle);
    }

    float fastest = m_fastest;
    if (m_errand == Errand::Point)
        look_at_point();
    else if (m_errand == Errand::Path)
        look_along_path();
    else if (m_errand == Errand::Follow)
        if (CPhysicsShellHolder* const leader = look_after_leader())
            fastest = pace_after(*leader, now);
    turn_to_next();

    CDriveRoute::Goal goals[2];
    const size_t known = std::min(m_course.left(), std::size(goals));
    for (size_t i = 0; i < known; ++i)
        goals[i] = {m_course.stop(i).place, m_course.ahead_at(i)};
    const CDriveRoute::Place place{now.position, now.ahead};
    m_route->go(m_body, place, {goals, known});
    m_state = m_route->is_there() || !fastest ? State::IsThere : m_route->leads_nowhere() ? State::NoWay : State::Drives;

    const ControlIntent moves = m_route->drive(
        place, now.speed, now.steer, now.engine_runs ? fastest : 0.f, {seat.eyes(), reach_of_sight(now)});
    intent.throttle = moves.throttle;
    intent.brake = moves.brake;
    intent.steer = moves.steer;
    intent.held |= moves.held;
    if (m_state == State::Drives)
        mind_switches(now, intent);
}

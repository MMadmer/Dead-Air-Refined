// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The way of a vehicle to a place and its driver on it. It is told where the vehicle is and where it goes to, and answers
// with the pedals and the wheel; whose hands and feet they are is not its matter. Nothing of it is saved.
#pragma once

#include "level_floor.h"
#include "road_user.h"

#include "xrNav/DriveGoals.h"
#include "xrNav/RoadPilot.h"

#include <optional>
#include "xrNav/RoadSearch.h"
#include "xrNav/Vehicle.h"
#include "xrEngine/Feel_Touch.h"

struct ControlIntent;
namespace Nav { class RoadSpace; }
namespace Nav { struct Traveller; }

class CGameObject;
class CRestrictedObject;

class CDriveRoute final : public Nav::Agent
{
public:
    // On the ground under the middle of the rear axle, and the way the vehicle looks.
    struct Place
    {
        Fvector position;
        Fvector ahead;
    };

    // Where it goes to. The way to look there is told only when it matters, and is no more than a wish.
    struct Goal
    {
        Fvector position;
        std::optional<Fvector> ahead;
    };

    // Where the driver looks from, and how far the air and the light let him see.
    struct Sight
    {
        Fvector eyes;
        float reach;
    };

    // What is driven, and the restrictions of the driver, or null when it has none. Both outlive the route.
    CDriveRoute(const CGameObject& body, const CRestrictedObject* restrictions, const Nav::Vehicle& vehicle);

    // The driver is on its way from here on. Said again as long as it goes: the next section of the way is looked for as it
    // comes near the end of the one it is on, and the whole of it anew when the goal has moved, the ground has changed, the
    // vehicle is off its way or stuck, or something stands on it. Of two goals the first is one it goes by without a stop.
    void go(const CGameObject& driver, const Place& place, std::span<const Goal> goals);
    // The place it goes to next has nothing to do with those before it: its driver was told something new, or passes one
    // over. What is known of the way to the same place stays.
    void turn_to(const Fvector& goal) { m_goals.turn_to(goal); }
    // True once when it has gone by the first of two goals: the one after it is the first one from here on.
    bool take_passed() { return m_goals.take_passed(m_point); }

    // What is known of the way.
    std::span<const Nav::RoadPoint> line() const { return m_line; }
    // The last question was answered, and it cannot be driven there.
    bool leads_nowhere() const { return m_goals.leads_nowhere() && !waits(); }
    // It stands at the goal, or as near to it as there is room.
    bool is_there() const { return m_goals.is_there(); }

    // What the driver does now, no faster than so: the speed along the vehicle, less than zero backwards, and where its
    // wheel stands, as ControlIntent says it. It stands on the brake where no way is known and before whoever is on its
    // line, and goes no faster than it can stop on the ground it has seen. The primary thread's, once a frame.
    ControlIntent drive(const Place& place, float speed, float steer, float fastest, const Sight& sight);

private:
    // What is asked for.
    enum class Asks : u8
    {
        Way, // from where it stands
        Section, // the next one of the way it is on
        Leg, // from the first goal on to the second
    };

    const CGameObject& m_body;
    const CRestrictedObject* const m_restrictions;
    const Nav::Vehicle m_vehicle;
    const Nav::VehicleBalls m_balls;
    const CDrivenFloor m_floor{};

    // the question
    const Nav::RoadSpace* m_space{};
    Nav::DriveGoals m_goals;
    Place m_from{};
    std::optional<Fvector> m_ahead_there;
    Asks m_asks{};
    xr_vector<Nav::RoadObstacle> m_standing; // what is near and does not move

    // the answer
    xr_vector<Nav::RoadPoint> m_line;
    u32 m_point{}; // the last one it has passed
    u32 m_since{}; // the changes of the ground the line was found with
    float m_aside{}; // from the line
    bool m_whole{};
    bool m_ends_here{}; // the next section was not found
    u32 m_seen{}; // the last point the driver has seen the ground at

    // where it cannot get on although it knows of nothing that stands there
    std::optional<u32> m_stuck_since;
    Fvector m_stuck_at{};
    Nav::RoadObstacle m_stuck_by{};
    u32 m_stuck_times{}; // about the same place
    xr_vector<Nav::RoadObstacle> m_unseen; // what it was stuck by on this way

    // what is found
    Nav::RoadSearch m_search;

    // among the others
    CRoadUser m_among_others;
    xr_vector<Nav::Traveller> m_others;
    std::optional<u32> m_waits_since; // for others to go

    // The ground along the line is what it was, the vehicle is by it, and it leads on.
    bool holds();
    bool waits_too_long() const;
    bool is_stuck() const;
    // Notes whether it gets on when it wants to go so fast.
    void mind_stuck(const Place& place, float speed, float wanted);
    void see_standing(const Fvector& place);
    float left_on_line() const;
    void appear(const Place& place, float speed);
    // How fast it may go along its line for the others, and for what the driver sees of it.
    float pace_among_others(const Place& place, float pace);
    float pace_by_sight(const Place& place, const Sight& sight, float pace);

    Nav::Outcome solve(bool begins) override;
    void answer(Nav::Outcome outcome) override;
};

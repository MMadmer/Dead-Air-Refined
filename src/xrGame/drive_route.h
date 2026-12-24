// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The way of a vehicle to a place and its driver on it. It is told where the vehicle is and where it goes to, and answers
// with the pedals and the wheel; whose hands and feet they are is not its matter. Nothing of it is saved.
#pragma once

#include "level_floor.h"
#include "road_user.h"

#include "xrNav/Pursuit.h"
#include "xrNav/RoadPilot.h"

#include <optional>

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

    // What is driven, and the restrictions of the driver, or null when it has none. Both outlive the route.
    CDriveRoute(const CGameObject& body, const CRestrictedObject* restrictions, const Nav::Vehicle& vehicle);

    // The driver is on its way from here on. Said again as long as it goes: the next section of the way is looked for as it
    // comes near the end of the one it is on, and the whole of it anew when the goal has moved, the ground has changed, the
    // vehicle is off its way or something stands on it. A direction there is asked for only when it matters.
    void go(const CGameObject& driver, const Place& place, const Fvector& goal, const std::optional<Fvector>& ahead_there);
    void stop();

    // What is known of the way.
    std::span<const Nav::RoadPoint> line() const { return m_line; }
    // The last question was answered, and it cannot be driven there.
    bool leads_nowhere() const { return m_nowhere && !waits(); }
    // It stands at the goal, or as near to it as there is room.
    bool is_there() const { return m_is_there; }

    // What the driver does now, no faster than so: the speed along the vehicle, less than zero backwards, and where its
    // wheel stands, as ControlIntent says it. It stands on the brake where no way is known and before whoever is on its
    // line. The primary thread's, once a frame.
    ControlIntent drive(const Place& place, float speed, float steer, float fastest);

private:
    const CGameObject& m_body;
    const CRestrictedObject* const m_restrictions;
    const Nav::Vehicle m_vehicle;
    const Nav::VehicleBalls m_balls;
    const CDrivenFloor m_floor{};

    // the question
    const Nav::RoadSpace* m_space{};
    Nav::Pursuit m_pursuit;
    Place m_from{};
    std::optional<Fvector> m_ahead_there;
    bool m_further{}; // it is the next section that is asked for
    xr_vector<Nav::RoadObstacle> m_standing; // what is near and does not move

    // the answer
    xr_vector<Nav::RoadPoint> m_line;
    u32 m_point{}; // the last one it has passed
    u32 m_since{}; // the changes of the ground the line was found with
    float m_aside{}; // from the line
    bool m_whole{};
    bool m_ends_here{}; // the next section was not found
    bool m_nowhere{};
    bool m_is_there{};

    // what is found
    Nav::RoadSearch m_search;

    // among the others
    CRoadUser m_among_others;
    xr_vector<Nav::Traveller> m_others;
    std::optional<u32> m_waits_since; // for others to go

    // The ground along the line is what it was, the vehicle is by it, and it leads on.
    bool holds();
    bool waits_too_long() const;
    void see_standing(const Fvector& place);
    float left_on_line() const;
    void appear(const Place& place, float speed);
    // How fast it may go along its line for the others.
    float pace_among_others(const Place& place, float pace);

    Nav::Outcome solve(bool begins) override;
    void answer(Nav::Outcome outcome) override;
};

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The way of a flyer to a place through the level's air. It flies straight, as long as nothing stands in between or no
// other way is known; it says itself where it is and how it turns, and is told where to steer. Nothing of it is saved.
#pragma once

#include "xrNav/AirPilot.h"
#include "xrNav/AirSearch.h"
#include "xrNav/Pursuit.h"
#include "xrEngine/Feel_Touch.h"

namespace Nav { class AirSpace; }
namespace Nav { struct AirBody; }
namespace Nav { struct PathPoint; }

class CGameObject;

class CFlightRoute final : public Nav::Agent
{
public:
    CFlightRoute();
    ~CFlightRoute() override;

    struct Place
    {
        Fvector position;
        Fvector velocity;
    };

    // In the air from here on, with a place to go to or without one; `turn` is the radius it turns by. Said again as long
    // as it flies: the others learn where it is, and the way is looked at anew now and then.
    void fly(const CGameObject& object, const Nav::AirBody& body, const Place& place, const Fvector* goal, float turn);
    void land();

    // It has looked for a way to where it flies, and there is none.
    bool leads_nowhere() const { return m_nowhere && !waits(); }

    // Where to steer for the place it flies to, and how long the way there is; `ahead` is how far it looks along it. While
    // the picture is drawn it is asked from any thread, for one flyer from one at a time.
    Nav::Aim aim(const Place& place, const Fvector& goal, float ahead);

    // Whether nothing is known to stand between two places.
    bool free(const Fvector& from, const Fvector& to) const;

private:
    const Nav::AirSpace* m_space{}; // while it is in the air
    Place m_place{}; // when it was last said
    float m_place_time{};

    // the question
    Nav::Pursuit m_pursuit;
    Fvector m_from{};
    float m_turn{};
    u32 m_from_point{};

    // the answer; without points the way is straight
    xr_vector<Nav::PathPoint> m_line;
    u32 m_point{}; // the last one it has passed
    u32 m_since{}; // the changes of the air the line was found with
    bool m_nowhere{};

    // what is found
    Nav::AirSearch m_search;
    bool m_kept{};

    bool holds();
    Fvector pass_others(const Place& place, const Fvector& aim, const Fvector& goal) const;

    Nav::Outcome solve(bool begins) override;
    void answer(Nav::Outcome outcome) override;
};

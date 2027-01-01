// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// One of those who share the ground, the walls and the roads and give way to each other: crawlers and vehicles. People and
// beasts on foot do not: they mind each other by rules of their own (moving_objects.h).
#pragma once

#include "xrNav/Avoidance.h"

#include "xrCore/FixedVector.h"
#include "xrCore/Tuning.h"

#include <span>

class CGameObject;

struct PassingRules
{
    float far_smaller, at_goal;
    u32 balls_most;

    void Read(const Tuning::Section& in)
    {
        in(far_smaller, "far_smaller", 1.f);
        in(at_goal, "at_goal");
        in(balls_most, "balls_most", 1);
    }
};
inline const Tuning::Table<PassingRules> g_passing{"engine_passing"};

class CRoadUser
{
public:
    CRoadUser() = default;
    CRoadUser(const CRoadUser&) = delete;
    ~CRoadUser() { leave(); }

    // It is there and goes so, until it says otherwise or leaves: a ball, or several of a long body. The game thread's,
    // while no worker asks.
    void is_at(std::span<const Nav::Traveller> body, const Fvector& up);
    void leave();

    // The others on the surface it is on, where they are by now. Whoever is at the very place it goes to does not keep it
    // from there.
    void mind_others(Nav::Avoidance& avoidance, const Nav::Traveller& self, const Fvector& up, const Fvector& goal) const;

private:
    svector<Nav::Traveller, 8> m_body;
    Fvector m_up{};
    float m_time{};
    bool m_is_on_the_way{};
};

// Whatever is in the way of a vehicle in a box of the level - people and beasts, other vehicles, what stands or lies about -
// as balls at its lowest place. What is lower than `step` is gone over, who sits in something is a part of it, and `self` is
// not in its own way. The game thread's.
void bodies_in(const Fbox& box, const CGameObject& self, float step, xr_vector<Nav::Traveller>& bodies);

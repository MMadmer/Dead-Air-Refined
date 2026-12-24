// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// One of those who share the ground, the walls and the roads and give way to each other: crawlers and vehicles. People and
// beasts on foot do not: they mind each other by rules of their own (moving_objects.h).
#pragma once

#include "xrNav/Avoidance.h"

#include "xrCore/FixedVector.h"

#include <span>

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
    // The balls of those on the ground within so many metres of a place, where they are by now.
    void others_around(const Fvector& place, float distance, xr_vector<Nav::Traveller>& others) const;

private:
    svector<Nav::Traveller, 8> m_body;
    Fvector m_up{};
    float m_time{};
    bool m_is_on_the_way{};
};

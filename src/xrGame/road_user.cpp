// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "road_user.h"

namespace
{
xr_vector<const CRoadUser*> road_users;
} // namespace

void CRoadUser::is_at(const std::span<const Nav::Traveller> body, const Fvector& up)
{
    m_body.assign(body.data(), body.size());
    m_up = up;
    m_time = Device.fTimeGlobal;
    if (m_is_on_the_way)
        return;
    m_is_on_the_way = true;
    road_users.push_back(this);
}

void CRoadUser::leave()
{
    if (!m_is_on_the_way)
        return;
    m_is_on_the_way = false;
    std::erase(road_users, this);
}

void CRoadUser::mind_others(
    Nav::Avoidance& avoidance, const Nav::Traveller& self, const Fvector& up, const Fvector& goal) const
{
    for (const CRoadUser* user : road_users)
    {
        if (user == this || user->m_up.dotproduct(up) <= 0.f)
            continue;
        for (Nav::Traveller other : user->m_body)
        {
            // Nobody minds what is far smaller.
            if (other.radius < self.radius / 4.f)
                continue;
            other.position.mad(other.velocity, Device.fTimeGlobal - user->m_time);
            const float reach = self.radius + other.radius;
            const Fvector between = Fvector().sub(other.position, self.position);
            // On another storey.
            if (_abs(between.dotproduct(up)) > reach || other.position.distance_to(goal) < 1.5f * reach)
                continue;
            other.yields = other.yields && self.radius >= other.radius / 4.f;
            avoidance.mind(other);
        }
    }
}

void CRoadUser::others_around(const Fvector& place, const float distance, xr_vector<Nav::Traveller>& others) const
{
    others.clear();
    for (const CRoadUser* user : road_users)
    {
        if (user == this || user->m_up.y <= .5f)
            continue;
        for (Nav::Traveller other : user->m_body)
        {
            other.position.mad(other.velocity, Device.fTimeGlobal - user->m_time);
            if (other.position.distance_to(place) < distance + other.radius)
                others.push_back(other);
        }
    }
}

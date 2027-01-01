// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/road_user.h"

#include "object/entity_alive.h"

#include "xrEngine/IGame_Persistent.h"

#include <algorithm>
#include <cmath>
#include "object/GameObject.h"
#include "object/PhysicsShellHolder.h"
#include "object/seats/SeatOccupant.h"
#include "xrNav/Avoidance.h"

namespace
{
xr_vector<const CRoadUser*> road_users;
xr_vector<ISpatial*> things_near;

// A body from above is a rectangle along the side it is longest by, and that a row of balls.
void add_balls_of(CPhysicsShellHolder& body, const float step, xr_vector<Nav::Traveller>& bodies)
{
    Fvector middle, half;
    body.BoundingBox().get_CD(middle, half);
    const Fmatrix& place = body.XFORM();
    place.transform_tiny(middle);
    const Fvector sides[3]{Fvector().mul(place.i, half.x), Fvector().mul(place.j, half.y), Fvector().mul(place.k, half.z)};

    float half_height = 0.f, longest = EPS;
    Fvector along{1.f, 0.f, 0.f};
    for (const Fvector& side : sides)
    {
        half_height += _abs(side.y);
        if (const float length = std::hypot(side.x, side.z); length > longest)
        {
            longest = length;
            along.set(side.x / length, 0.f, side.z / length);
        }
    }
    if (2.f * half_height < step)
        return;
    float half_length = 0.f, half_width = EPS;
    for (const Fvector& side : sides)
    {
        half_length += _abs(side.x * along.x + side.z * along.z);
        half_width += _abs(side.x * along.z - side.z * along.x);
    }

    const u32 count = u32(std::clamp(std::ceil(half_length / half_width), 1.f, float(g_passing->balls_most)));
    const float part = half_length / float(count);
    Nav::Traveller ball{
        .position = {middle.x, middle.y - half_height, middle.z}, .radius = std::max(half_width, part), .yields = false};
    body.PHGetLinearVell(ball.velocity);
    ball.position.mad(along, part - half_length);
    for (u32 i = 0; i < count; ++i, ball.position.mad(along, 2.f * part))
        bodies.push_back(ball);
}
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
            if (other.radius < self.radius / g_passing->far_smaller)
                continue;
            other.position.mad(other.velocity, Device.fTimeGlobal - user->m_time);
            const float reach = self.radius + other.radius;
            const Fvector between = Fvector().sub(other.position, self.position);
            // On another storey.
            if (_abs(between.dotproduct(up)) > reach || other.position.distance_to(goal) < g_passing->at_goal * reach)
                continue;
            other.yields = other.yields && self.radius >= other.radius / g_passing->far_smaller;
            avoidance.mind(other);
        }
    }
}

void bodies_in(const Fbox& box, const CGameObject& self, const float step, xr_vector<Nav::Traveller>& bodies)
{
    Fvector middle, half;
    box.get_CD(middle, half);
    bodies.clear();
    things_near.clear();
    g_pGamePersistent->SpatialSpace.q_box(things_near, STYPE_COLLIDEABLE, middle, half);
    for (ISpatial* thing : things_near)
    {
        auto* body = smart_cast<CPhysicsShellHolder*>(thing->dcast_GameObject());
        if (!body || body == &self || body->getDestroy() || body->H_Parent() || !body->Visual())
            continue;
        if (const auto* creature = smart_cast<CEntityAlive*>(body); creature && creature->sitting())
            continue;
        add_balls_of(*body, step, bodies);
    }
}

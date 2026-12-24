// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "seats/SeatGunner.h"

#include "Common/world/ControlIntent.h"

namespace
{
constexpr float gunner_pace = 1.6f; // radians a second
constexpr float gunner_burst = 1.4f, gunner_rest = 0.6f; // seconds
// The barrel is on the point when its line passes so near it: metres, and more of them with every metre of the way.
constexpr float gunner_error = 0.45f, gunner_error_far = 0.01f;
} // namespace

void SeatGunner::aim(const SeatGun& gun, const Fvector* const point, const bool may_fire, const float dt, ControlIntent& intent)
{
    m_left -= dt;

    const Fvector way = point ? Fvector(*point).sub(gun.muzzle) : Fvector{0.f, 0.f, 0.f};
    const float distance = way.magnitude();
    if (distance < EPS_L)
    {
        m_fires = false;
        return;
    }

    // A look to the right or down makes the heading or the pitch of the weapon less.
    const float most = gunner_pace * dt;
    intent.look.x += clampr(angle_normalize_signed(gun.wanted.getH() - way.getH()), -most, most);
    intent.look.y += clampr(gun.wanted.getP() - way.getP(), -most, most);

    const float along = gun.barrel.dotproduct(way);
    const float off = _sqrt(std::max(distance * distance - along * along, 0.f));
    if (!may_fire || along <= 0.f || off > gunner_error + gunner_error_far * distance)
        m_fires = false;
    else if (m_left <= 0.f)
    {
        m_fires = !m_fires;
        m_left = m_fires ? gunner_burst : gunner_rest;
    }
    if (m_fires)
        intent.held |= ControlIntent::Fire;
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/seats/SeatGunner.h"

#include "base/combat/WeaponMount.h"
#include "Common/world/ControlIntent.h"

namespace
{
constexpr float gunner_pace = 1.6f; // radians a second
constexpr float gunner_burst = 1.4f, gunner_rest = 0.6f; // seconds
// The barrel is on the point when its line passes so near it: metres, and more of them with every metre of the way.
constexpr float gunner_error = 0.45f, gunner_error_far = 0.01f;
} // namespace

void SeatGunner::aim(
    const SeatGun& gun, const SeatTarget* const target, const bool may_fire, const float dt, ControlIntent& intent)
{
    m_left -= dt;

    Fvector way = target ? Fvector(target->point).sub(gun.muzzle) : Fvector{0.f, 0.f, 0.f};
    if (target && gun.bullet_speed > 0.f)
        way = combat::meeting(way, target->velocity, gun.carried, gun.bullet_speed);
    const float distance = way.magnitude();
    if (distance < EPS_L)
    {
        m_fires = false;
        m_looks.reset();
        return;
    }

    // The pace is that of his look in the world: what the platform has turned the weapon by meanwhile he makes up for.
    const float most = gunner_pace * dt;
    const Fvector looked = m_looks.value_or(gun.wanted);
    const float heading = looked.getH() + clampr(angle_normalize_signed(way.getH() - looked.getH()), -most, most);
    const float pitch = looked.getP() + clampr(way.getP() - looked.getP(), -most, most);
    m_looks = Fvector().setHP(heading, pitch);
    // A look to the right or down makes the heading or the pitch of the weapon less.
    intent.look.x += angle_normalize_signed(gun.wanted.getH() - heading);
    intent.look.y += gun.wanted.getP() - pitch;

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

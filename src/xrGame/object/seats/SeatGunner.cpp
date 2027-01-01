// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/seats/SeatGunner.h"

#include "base/combat/WeaponMount.h"
#include "Common/world/ControlIntent.h"
#include "xrCore/Tuning.h"

namespace
{
struct Gunners
{
    float pace, burst, rest, error, error_far;

    void Read(const Tuning::Section& in)
    {
        in(pace, "pace");
        in(burst, "burst");
        in(rest, "rest");
        in(error, "error");
        in(error_far, "error_far");
    }
};
const Tuning::Table<Gunners> g_gunners{"engine_gunners"};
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
    const float most = g_gunners->pace * dt;
    const Fvector looked = m_looks.value_or(gun.wanted);
    const float heading = looked.getH() + clampr(angle_normalize_signed(way.getH() - looked.getH()), -most, most);
    const float pitch = looked.getP() + clampr(way.getP() - looked.getP(), -most, most);
    m_looks = Fvector().setHP(heading, pitch);
    // A look to the right or down makes the heading or the pitch of the weapon less.
    intent.look.x += angle_normalize_signed(gun.wanted.getH() - heading);
    intent.look.y += gun.wanted.getP() - pitch;

    const float along = gun.barrel.dotproduct(way);
    const float off = _sqrt(std::max(distance * distance - along * along, 0.f));
    if (!may_fire || along <= 0.f || off > g_gunners->error + g_gunners->error_far * distance)
        m_fires = false;
    else if (m_left <= 0.f)
    {
        m_fires = !m_fires;
        m_left = m_fires ? g_gunners->burst : g_gunners->rest;
    }
    if (m_fires)
        intent.held |= ControlIntent::Fire;
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "object/MountedGun.h"
#include "place/mounted_guns.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "object/seats/SeatGunner.h"
#include "xrSound/SoundTypes.h"
#include "base/combat/WeaponCore.h"
#include "base/combat/WeaponMount.h"
#include "base/combat/WeaponStats.h"
#include "base/section_defs.h"
#include "base/weapon_def.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"

void CMountedGun::LoadGun(LPCSTR section, CBoneMount& mount)
{
    m_gun_mount = &mount;
    const MountedGunDef& def = def_of<MountedGunDef>(section);
    CShootingObject::Load(def);
    m_sounds.LoadSound(section, "snd_shoot", "sndShot", false, HudSoundUse(SOUND_TYPE_WEAPON_SHOOTING, "shot"));
    m_sounds.LoadAround(pSettings, section, "snd_shoot", "sndShot");
    m_cartridge.Load(def.ammo, 0);
}

SeatGun CMountedGun::seat_gun(const Fvector& wanted) const
{
    const Fmatrix& muzzle = m_gun_mount->muzzle();
    return {.muzzle = muzzle.c,
        .barrel = muzzle.k,
        .wanted = wanted,
        .carried = m_gun_mount->carried(),
        .bullet_speed = m_stats.bullet_speed};
}

void CMountedGun::UpdateGun(const float dt, const bool held)
{
    UpdateFlameParticles();
    UpdateLight();

    m_core.advance(dt, held);
    if (!held)
        return;
    m_core.fire(GunLine(), [this](const combat::Line& line) {
        if (!IsWorking())
            return 0.f;
        Shoot(line);
        return m_stats.interval;
    });
}

void CMountedGun::Shoot(const combat::Line& line)
{
    FireBullets(line, m_stats.dispersion, m_cartridge,
        {
            .shooter = m_gun_mount->shooter(),
            .weapon = m_gun_mount->platform().ID(),
            .number = ::Random.randI(0, g_mounted_guns->belt),
            .carried = m_gun_mount->carried(),
        });

    StartShotParticles();
    if (m_gun_def->flashes)
        Light_Start();

    const Fvector& muzzle = get_CurrentFirePoint();
    StartFlameParticles();
    StartSmokeParticles(muzzle, m_gun_mount->carried());
    if (m_drops_shells)
        OnShellDrop(muzzle, m_gun_mount->carried());

    const IGameObject* shooter = Level().Objects.net_Find(m_gun_mount->shooter());
    m_sounds.PlaySound("sndShot", muzzle, shooter, shooter && shooter == Level().CurrentEntity());
}

void CMountedGun::FireEnd()
{
    CShootingObject::FireEnd();
    StopFlameParticles();
}

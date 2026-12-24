// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "MountedGun.h"
#include "GameObject.h"
#include "Level.h"
#include "ai_sounds.h"

CMountedGun::~CMountedGun() { HUD_SOUND_ITEM::DestroySound(m_sndShot); }

void CMountedGun::LoadGun(LPCSTR section, CBoneMount& mount)
{
    m_gun_mount = &mount;
    CShootingObject::Load(def_of<GunDef>(section));
    HUD_SOUND_ITEM::LoadSound(section, "snd_shoot", m_sndShot, SOUND_TYPE_WEAPON_SHOOTING);
    m_cartridge.Load(pSettings->r_string(section, "ammo_class"), 0);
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
            .number = ::Random.randI(0, 30),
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
    HUD_SOUND_ITEM::PlaySound(m_sndShot, muzzle, shooter, shooter && shooter == Level().CurrentEntity());
}

void CMountedGun::FireEnd()
{
    CShootingObject::FireEnd();
    StopFlameParticles();
}

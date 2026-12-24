// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A gun on a turret with a magazine that never ends: a stationary one, the one of a car, the one of a helicopter.
#pragma once

#include "BoneMount.h"
#include "HudSound.h"
#include "ShootingObject.h"
#include "WeaponAmmo.h"

class CMountedGun : public CShootingObject
{
protected:
    ~CMountedGun() override;

    // The numbers, the cartridge and the voice of the gun from its section.
    void LoadGun(LPCSTR section);

    // A frame of `dt` seconds of the gun; `held`: it fires through it.
    void UpdateGun(float dt, bool held);

    // The line its shots leave along now.
    virtual combat::Line GunLine() { return m_mount.aim(); }
    // One round leaves along `line`.
    virtual void Shoot(const combat::Line& line);

    void FireEnd() override;

    const Fvector& get_CurrentFirePoint() override { return m_mount.muzzle().c; }
    const Fmatrix& get_ParticlesXFORM() override { return m_mount.muzzle(); }
    bool IsHudModeNow() override { return false; }

    CTurretMount m_mount;
    CCartridge m_cartridge;
    HUD_SOUND_ITEM m_sndShot;
    bool m_drops_shells{true};
};

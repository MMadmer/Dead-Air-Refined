// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A gun that is part of a model, with a magazine that never ends: a stationary one, the one of a car, of a helicopter, of a
// creature. A bone of the model is its muzzle, and what turns the bone is the mount's business.
#pragma once

#include "BoneMount.h"
#include "HudSound.h"
#include "ShootingObject.h"
#include "Cartridge.h"
#include "xrEngine/Feel_Touch.h"

namespace combat { struct Line; }

struct SeatGun;

class CMountedGun : public CShootingObject
{
public:
    // As its gunner sees it, who was told to point it so.
    SeatGun seat_gun(const Fvector& wanted) const;

protected:
    // The numbers, the cartridge and the voice of the gun from its section. `mount` belongs to the owner, like the gun.
    void LoadGun(LPCSTR section, CBoneMount& mount);

    // A frame of `dt` seconds of the gun; `held`: it fires through it.
    void UpdateGun(float dt, bool held);

    // The line its shots leave along now.
    virtual combat::Line GunLine() { return m_gun_mount->aim(); }
    // One round leaves along `line`.
    virtual void Shoot(const combat::Line& line);

    void FireEnd() override;

    const Fvector& get_CurrentFirePoint() override { return m_gun_mount->muzzle().c; }
    const Fmatrix& get_ParticlesXFORM() override { return m_gun_mount->muzzle(); }
    bool IsHudModeNow() override { return false; }

    CCartridge m_cartridge;
    HUD_SOUND_COLLECTION_LAYERED m_sounds;
    bool m_drops_shells{true};

private:
    CBoneMount* m_gun_mount{};
};

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Mounts on the model of an object: a muzzle fixed to a bone, and a turret whose two bones turn it.
#pragma once

#include "combat/Turret.h"
#include "combat/WeaponMount.h"
#include "mounted_turn.h"
#include "xrEngine/Feel_Touch.h"

class CGameObject;

class CBoneMount : public combat::IWeaponMount
{
public:
    CBoneMount() = default;
    CBoneMount(const CBoneMount&) = delete;
    CBoneMount& operator=(const CBoneMount&) = delete;

    // The bone looks along its z; until the first update it is where the rest pose has it. Until somebody else is named, the
    // object itself answers for the shots.
    void attach(CGameObject& platform, u16 muzzle_bone);
    void answers(u16 shooter) { m_shooter = shooter; }

    // Reads where the muzzle is: once a frame, after the object has moved.
    void update();

    // The muzzle in the world.
    const Fmatrix& muzzle() const { return m_muzzle; }

    combat::Line aim(const Fvector& reach = {}) final;
    Fvector carried() const final { return m_carried; }
    u16 shooter() const final { return m_shooter; }

    CGameObject& platform() const { return *m_platform; }

protected:
    IKinematics& model() const;

private:
    CGameObject* m_platform{};
    Fmatrix m_muzzle{Fidentity};
    Fmatrix m_place{Fidentity}; // of the platform, when the muzzle was read
    Fvector m_carried{};
    u32 m_frame{};
    u16 m_bone{u16(-1)};
    u16 m_shooter{u16(-1)};
};

class CTurretMount final : public CBoneMount
{
public:
    struct Bones
    {
        u16 pitch;
        u16 heading;
        u16 muzzle;
    };

    void attach(CGameObject& platform, const Bones& bones, const combat::Slew& slew);

    // The turret moves its bones from `hold` to `let_go`.
    void hold();
    void let_go();

    // What it turns to, in the world; a direction or a point stays where it is however the platform moves.
    void look_along(const Fvector& direction);
    void look_at(const Fvector& point);
    void look_ahead();
    // The hinges let it point there.
    bool can_reach(const Fvector& point) const;

    // A frame of turning, and where it leaves the muzzle.
    void update(float dt);

    const combat::Turret& turret() const { return m_turret; }

private:
    enum class Target : u8
    {
        Ahead,
        Direction,
        Point,
    };

    combat::Turret m_turret;
    MountedTurn m_turn;
    Fvector m_target{};
    Bones m_bones{};
    Target m_target_is{Target::Ahead};
    bool m_held{};
};

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "object/MountedGun.h"
#include "object/parts/object_parts.h"
#include "object/seats/TurretDef.h"
#include "object/BoneMount.h"
#include "base/combat/Turret.h"

class CGameObject;

// A gun on a turret of an object. The one who sits at it points it and pulls the trigger, or a script does.
class TurretGun final : public CMountedGun
{
    CTurretMount m_mount;
    shared_str m_section;
    bool m_works{}; // somebody is at it: only then it turns
    bool m_fires_itself{}; // while it points where it was told to
    bool m_on_target{true};
    bool m_trigger{}; // held by its gunner

    void work(bool on);

public:
    // What a script tells it; the scripts know the numbers (CCar::wpn_action).
    enum Order : u16
    {
        Direction = 1,
        Point,
        Work,
        Fire,
        FireItself,
        Ahead,
    };

    TurretGun(CGameObject& object, const TurretDef& def, const shared_str& section);

    [[nodiscard]] const shared_str& section() const { return m_section; }

    void obey(u16 order, bool on);
    void look_along(const Fvector& way) { m_mount.look_along(way); }
    void look_at(const Fvector& point) { m_mount.look_along(Fvector().sub(point, m_mount.muzzle().c)); }

    // Its gunner, who answers for the shots while he is at it.
    void take(u16 gunner);
    void leave();
    void operate(const Fvector& way, bool trigger);

    [[nodiscard]] bool on_target() const { return m_on_target; }
    [[nodiscard]] float off_target() const { return m_mount.turret().off_target(); } // radians
    [[nodiscard]] bool can_reach(const Fvector& point) const { return m_mount.can_reach(point); }
    [[nodiscard]] const Fmatrix& muzzle() const { return m_mount.muzzle(); }
    [[nodiscard]] float height() const { return m_mount.turret().tower().rest.c.y; } // of the turret in the object

    void frame();
    // The object leaves the level: its model is its own again.
    void put_down();
};

namespace Parts
{
// The weapons of an object. `turrets` lists the sections that describe them; an object without the list has the one its
// model tells of, in [mounted_weapon_definition] of its user data, or none.
class Turrets final : public ObjectPart
{
    xr_vector<xr_unique_ptr<TurretGun>> m_guns;
    bool m_read{};

    void add(const CInifile& config, pcstr section, IKinematics& model);

public:
    static constexpr pcstr part_name = "turrets";

    explicit Turrets(CGameObject& object) : ObjectPart(object) {}

    [[nodiscard]] std::span<const xr_unique_ptr<TurretGun>> all() const { return m_guns; }
    // The one a script commands; null: there is none.
    [[nodiscard]] TurretGun* first() const { return m_guns.empty() ? nullptr : m_guns.front().get(); }

    // The seats ask for this as well: they may be told that the object is there before the weapons are.
    void spawned() override;
    void leaving() override;
    void frame() override;
};
} // namespace Parts

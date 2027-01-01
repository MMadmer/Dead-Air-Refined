// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "creature/CustomMonster.h"

#include "Common/world/ControlIntent.h"
#include "object/Level.h"
#include "creature/enemy_manager.h"
#include "creature/memory_manager.h"
#include "base/memory_space.h"
#include "creature/movement_manager.h"
#include "object/seats/Seat.h"
#include "creature/seats/SeatDriver.h"
#include "object/visual_memory_manager.h"
#include "xrEngine/CameraBase.h"
#include "base/ai_monster_space.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "base/object_manager.h"
#include "object/PhysicsShellHolder.h"
#include "object/seats/SeatDef.h"
#include "object/seats/SeatGunner.h"
#include "object/seats/SeatOccupant.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/ObjectRef.h"
#include "xrEngine/xr_object_list.h"
#include "xrCore/Tuning.h"

// A creature in a seat: it is carried, does what it was told, drives, and aims what the seat has at its enemy.

namespace
{
struct SeatedCreatures
{
    float remembered_middle;
    void Read(const Tuning::Section& in) { in(remembered_middle, "remembered_middle"); }
};
const Tuning::Table<SeatedCreatures> g_seated_creatures{"engine_creatures_seated"};

// Who sits moves with what he sits on.
Fvector velocity_of(CEntityAlive& body, const Fvector& middle)
{
    if (const Seat* const seat = body.sitting().seat())
        return seat->host().velocity_at(middle);
    Fvector velocity{};
    body.PHGetLinearVell(velocity);
    return velocity;
}
} // namespace

bool CCustomMonster::can_sit() const { return inherited::can_sit() && !animation_movement_controlled(); }

void CCustomMonster::sat_down(Seat& seat)
{
    inherited::sat_down(seat);
    movement().on_carried_away();
    setVisible(seat.def().shown);
    seat_pose_changed(seat);
}

void CCustomMonster::got_up(Seat& seat, const Fvector& feet, const Fvector& velocity)
{
    inherited::got_up(seat, feet, velocity);
    setVisible(true);
    turn_with_body();
}

// Where it drives to is told in the seat and for it.
void CCustomMonster::seat_vacated()
{
    if (m_seat_driver)
        m_seat_driver->stop();
}

SeatDriver& CCustomMonster::seat_driver()
{
    if (!m_seat_driver)
        m_seat_driver = xr_make_unique<SeatDriver>(*this);
    return *m_seat_driver;
}

// A new model sits by a motion of its own.
void CCustomMonster::OnChangeVisual()
{
    inherited::OnChangeVisual();
    if (sitting() && Visual())
        seat_pose_changed(*sitting().seat());
}

// Its angles are those of the body, whoever has turned it.
void CCustomMonster::turn_with_body()
{
    // A yaw is a heading inverted, and so is a pitch.
    MonsterSpace::SBoneRotation& body = movement().m_body;
    body.current.yaw = body.target.yaw = -XFORM().k.getH();
    body.current.pitch = body.target.pitch = -XFORM().k.getP();
}

// The one it has chosen; the nearest of those it sees when the weapon cannot be turned to that one.
const CEntityAlive* CCustomMonster::enemy_for_seat(const Seat& seat) const
{
    const auto is_reached = [&](const CEntityAlive& enemy) {
        return enemy.g_Alive() && seat.host().gun_reaches(seat, middle_of(enemy));
    };
    const CEntityAlive* const chosen = memory().enemy().selected();
    if (!chosen || is_reached(*chosen))
        return chosen;
    const CEntityAlive* nearest = nullptr;
    for (const CEntityAlive* enemy : memory().enemy().objects())
    {
        if (is_reached(*enemy) && memory().visual().visible_now(enemy) &&
            (!nearest || Position().distance_to_sqr(enemy->Position()) < Position().distance_to_sqr(nearest->Position())))
            nearest = enemy;
    }
    return nearest ? nearest : chosen;
}

bool CCustomMonster::seat_target(SeatTarget& target) const
{
    IGameObject* const object = Level().Objects.net_Find(m_seat_enemy);
    CEntityAlive* const enemy = object ? object->cast_entity_alive() : nullptr;
    if (!enemy || !enemy->g_Alive())
        return false;
    if (memory().visual().visible_now(enemy))
    {
        target.point = middle_of(*enemy);
        target.velocity = velocity_of(*enemy, target.point);
        return true;
    }
    // Where it was seen or heard the last time.
    const MemorySpace::CMemoryInfo known = memory().memory(enemy);
    if (!known.m_object)
        return false;
    target.point = known.m_object_params.m_position;
    target.point.y += g_seated_creatures->remembered_middle;
    return true;
}

// Nobody it would not shoot at stands before the weapon.
bool CCustomMonster::has_free_line(const SeatGun& gun, const Seat& seat, const CEntityAlive& enemy) const
{
    if (!memory().visual().visible_now(&enemy))
        return false;
    Fvector way = middle_of(enemy).sub(gun.muzzle);
    const float distance = way.magnitude();
    if (distance < EPS_L)
        return false;

    collide::rq_result met;
    if (!Level().ObjectSpace.RayPick(gun.muzzle, way.div(distance), distance, collide::rqtObject, met, &seat.object()))
        return true;
    const CEntityAlive* const other = met.O ? met.O->cast_entity_alive() : nullptr;
    return !other || other == &enemy || other == this || !other->g_Alive() || is_relation_enemy(other);
}

void CCustomMonster::think_in_seat()
{
    const Seat& seat = *sitting().seat();
    SeatGun gun;
    const CEntityAlive* const enemy = seat.host().gun(seat, gun) ? enemy_for_seat(seat) : nullptr;
    m_seat_enemy = enemy ? enemy->ID() : u16(-1);
    m_seat_may_fire = enemy && has_free_line(gun, seat, *enemy);
}

void CCustomMonster::ride()
{
    sitting().follow();
    Seat* const seat = sitting().seat();
    if (!seat)
        return;
    seat->look(g_fov);

    ControlIntent intent = sitting().take_order();
    if (m_seat_driver)
        m_seat_driver->drive(*seat, intent);
    if (SeatGun gun; seat->host().gun(*seat, gun))
    {
        SeatTarget target;
        const bool aims = seat_target(target);
        m_seat_gunner.aim(gun, aims ? &target : nullptr, m_seat_may_fire, client_update_fdelta(), intent);
    }

    if (!seat->def().placed)
    {
        // It stands by itself and turns with the look.
        const Fvector feet = Position();
        XFORM().rotateY(-seat->camera().pose.forward().getH()).translate_over(feet);
    }
    turn_with_body();

    // The last word of the frame: the seat may be another one after it, or none.
    sitting().control(intent);
}

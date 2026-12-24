// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "CustomMonster.h"

#include "Common/world/ControlIntent.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "Level.h"
#include "enemy_manager.h"
#include "memory_manager.h"
#include "memory_space.h"
#include "movement_manager.h"
#include "seats/Seat.h"
#include "visual_memory_manager.h"
#include "xrEngine/CameraBase.h"

// A creature in a seat: it is carried, does what it was told, and aims what the seat has at its enemy.

namespace
{
constexpr float remembered_middle = 1.f; // of somebody whose feet alone are remembered
}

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

// A new model sits by a motion of its own.
void CCustomMonster::OnChangeVisual()
{
    inherited::OnChangeVisual();
    if (sitting() && Visual())
        seat_pose_changed(*sitting().seat());
}

void CCustomMonster::seat_pose_changed(Seat& seat)
{
    IKinematicsAnimated* const model = smart_cast<IKinematicsAnimated*>(Visual());
    if (const MotionID pose = seat.pose(*model))
        model->PlayCycle(pose);
}

// Its angles are those of the body, whoever has turned it.
void CCustomMonster::turn_with_body()
{
    // A yaw is a heading inverted, and so is a pitch.
    MonsterSpace::SBoneRotation& body = movement().m_body;
    body.current.yaw = body.target.yaw = -XFORM().k.getH();
    body.current.pitch = body.target.pitch = -XFORM().k.getP();
}

bool CCustomMonster::seat_target(Fvector& point) const
{
    const CEntityAlive* const enemy = memory().enemy().selected();
    if (!enemy || !enemy->g_Alive())
        return false;
    if (memory().visual().visible_now(enemy))
    {
        enemy->Center(point);
        return true;
    }
    // Where it was seen or heard the last time.
    const MemorySpace::CMemoryInfo known = memory().memory(enemy);
    if (!known.m_object)
        return false;
    point = known.m_object_params.m_position;
    point.y += remembered_middle;
    return true;
}

// Nobody it would not shoot at stands before the weapon.
bool CCustomMonster::has_free_line(const SeatGun& gun, const Seat& seat) const
{
    const CEntityAlive* const enemy = memory().enemy().selected();
    if (!enemy || !memory().visual().visible_now(enemy))
        return false;
    Fvector way;
    enemy->Center(way);
    way.sub(gun.muzzle);
    const float distance = way.magnitude();
    if (distance < EPS_L)
        return false;

    collide::rq_result met;
    if (!Level().ObjectSpace.RayPick(gun.muzzle, way.div(distance), distance, collide::rqtObject, met, &seat.object()))
        return true;
    const CEntityAlive* const other = met.O ? met.O->cast_entity_alive() : nullptr;
    return !other || other == enemy || other == this || !other->g_Alive() || is_relation_enemy(other);
}

void CCustomMonster::think_in_seat()
{
    const Seat& seat = *sitting().seat();
    SeatGun gun;
    m_seat_may_fire = seat.host().gun(seat, gun) && has_free_line(gun, seat);
}

void CCustomMonster::ride()
{
    sitting().follow();
    Seat* const seat = sitting().seat();
    if (!seat)
        return;
    seat->look(g_fov);

    ControlIntent intent = sitting().take_order();
    if (SeatGun gun; seat->host().gun(*seat, gun))
    {
        Fvector point;
        const bool aims = seat_target(point);
        m_seat_gunner.aim(gun, aims ? &point : nullptr, m_seat_may_fire, client_update_fdelta(), intent);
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

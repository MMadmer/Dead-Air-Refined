// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "alife_space.h"
#include "Hit.h"
#include "PHDestroyable.h"
#include "Car.h"
#include "CarWeapon.h"
#include "Common/world/ControlIntent.h"
#include "Include/xrRender/Kinematics.h"
#include "Level.h"
#include "entity_alive.h"
#include "seats/SeatGunner.h"
#include "xrEngine/CameraBase.h"

// Who sits in the car, how he gets in and out, and what his controls reach.

namespace
{
// So far a door of the car is in reach of a hand.
constexpr float door_reach = 3.f;
constexpr u16 driver_motions = 3;
} // namespace

void CCar::describe_seat(SeatDef& seat, const u16 index) const
{
    IKinematics* const model = PKinematics(Visual());
    CInifile& said = *model->LL_UserData();

    seat.placed = true;
    seat.allow_weapon = true;
    seat.view_lags = true;
    seat.cameras[SeatDef::First] = "car_firsteye_cam";
    seat.cameras[SeatDef::Chase] = "car_look_cam";
    seat.cameras[SeatDef::Free] = "car_free_cam";
    seat.camera_pos = said.r_fvector3("car_definition", "camera_pos");
    if (index)
        return;

    seat.role = SeatRole::Driver;
    seat.shown = said.line_exist("car_definition", "driver_place");
    seat.bone = seat.shown ? said.r_string("car_definition", "driver_place") : model->LL_BoneName_dbg(model->LL_GetBoneRoot());

    string64 name;
    for (u16 i = 0; i < driver_motions; ++i)
    {
        xr_sprintf(name, "steering_idle_%u_%u", m_driver_anim_type, i);
        seat.poses[SeatDef::Straight].emplace_back(name);
    }
    xr_sprintf(name, "steering_idle_%u_ls", m_driver_anim_type);
    seat.poses[SeatDef::Left].emplace_back(name);
    xr_sprintf(name, "steering_idle_%u_rs", m_driver_anim_type);
    seat.poses[SeatDef::Right].emplace_back(name);
}

bool CCar::holds_together() const { return !CPHDestroyable::Destroyed(); }

bool CCar::use_door(const SeatLook& look, const bool from_outside)
{
    collide::ray_defs ray(look.eyes, look.direction, door_reach, CDB::OPT_CULL, collide::rqtObject);
    RQR.r_clear();
    if (!Level().ObjectSpace.RayQuery(RQR, CForm, ray))
        return false;

    for (int i = 0; i < RQR.r_count(); ++i)
    {
        xr_map<u16, SDoor>::iterator door;
        if (!is_Door(u16(RQR.r_begin()[i].element), door))
            continue;
        if (door->second.IsFront(look.eyes, look.direction) == from_outside)
            door->second.Use();
        return door->second.state != SDoor::broken;
    }
    return false;
}

float CCar::reach() const { return door_reach; }

bool CCar::opens(const SeatLook& look)
{
    const Fvector body = Fvector(look.eyes).add(look.middle).mul(0.5f);
    for (auto& [bone, door] : m_doors)
    {
        if (door.CanEnter(look.eyes, look.direction, body))
            return true;
    }
    use_door(look, true);
    return false;
}

bool CCar::lets_out(const Seat& seat, const SeatLook& look, xr_vector<Fvector>& exits)
{
    // From a view outside of the car the look says nothing of the door he means.
    if (seat.through_own_eyes())
    {
        if (use_door(look, false))
            return false;
        for (auto& [bone, door] : m_doors)
        {
            if (door.CanExit(look.eyes, look.direction))
            {
                door.GetExitPosition(exits.emplace_back());
                return true;
            }
        }
    }

    // He looks at none: the one beside him.
    SDoor* beside = nullptr;
    Fvector out{};
    float least = flt_max;
    const Fvector eyes = seat.eyes();
    for (auto& [bone, door] : m_doors)
    {
        Fvector point;
        door.GetExitPosition(point);
        if (const float distance = eyes.distance_to_sqr(point); distance < least)
        {
            least = distance;
            beside = &door;
            out = point;
        }
    }
    if (!beside)
        return true;
    if (beside->joint && beside->state == SDoor::closed)
    {
        beside->Open();
        return false;
    }
    exits.push_back(out);
    return true;
}

void CCar::seat_taken(Seat& seat)
{
    CPhysicsShell& shell = *PPhysicsShell();
    shell.Enable();
    if (!m_carries)
        shell.change_contact_rules([](SPHContactRules& rules) { rules.actor_obstacles = true; });
    m_carries = true;

    switch (seat.def().role)
    {
    case SeatRole::Driver: ReleaseHandBreak(); break;
    case SeatRole::Gunner: Action(CCarWeapon::eWpnActivate, 1); break;
    case SeatRole::Passenger: break;
    }
}

void CCar::seat_left(Seat& seat, CEntityAlive& /*who*/)
{
    if (!engaged())
    {
        m_carries = false;
        PPhysicsShell()->change_contact_rules([](SPHContactRules& rules) { rules.actor_obstacles = false; });
    }

    switch (seat.def().role)
    {
    case SeatRole::Driver:
        NeutralDrive();
        Unclutch();
        ResetKeys();
        m_current_rpm = m_min_rpm;
        HandBreak();
#ifdef DEBUG
        DBgClearPlots();
#endif
        break;
    case SeatRole::Gunner:
        m_trigger = false;
        Action(CCarWeapon::eWpnActivate, 0);
        break;
    case SeatRole::Passenger: break;
    }
}

void CCar::operate(Seat& seat, const ControlIntent& intent)
{
    SeatHost::operate(seat, intent);
    switch (seat.def().role)
    {
    case SeatRole::Driver:
        if (intent.is_pressed(ControlIntent::Engine))
            SwitchEngine();
        if (intent.is_pressed(ControlIntent::Lights))
            m_lights.SwitchHeadLights();
        Operate(intent);
        seat.steer(m_wheel);
        break;
    case SeatRole::Gunner:
    {
        const Fvector way = seat.camera().pose.forward();
        SetParam(CCarWeapon::eWpnDesiredDir, Fvector2{way.getH(), way.getP()});
        if (const bool trigger = intent.is_held(ControlIntent::Fire); trigger != m_trigger)
        {
            m_trigger = trigger;
            Action(CCarWeapon::eWpnFire, trigger);
        }
        break;
    }
    case SeatRole::Passenger: break;
    }
}

bool CCar::gun(const Seat& seat, SeatGun& gun) const
{
    if (!m_car_weapon || seat.def().role != SeatRole::Gunner)
        return false;
    gun = {m_car_weapon->ViewCameraPos(), m_car_weapon->ViewCameraDir(), seat.camera().pose.forward()};
    return true;
}

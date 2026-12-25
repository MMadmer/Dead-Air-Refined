// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "object/PHDestroyable.h"
#include "place/Car.h"
#include "Common/world/ControlIntent.h"
#include "Include/xrRender/Kinematics.h"
#include "object/Level.h"
#include "object/entity_alive.h"
#include "creature/seats/SeatDrive.h"

#include <cmath>
#include "place/CarLights.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "object/PhysicsShellHolder.h"
#include "object/seats/Seat.h"
#include "object/seats/SeatDef.h"
#include "object/vehicles/Chassis.h"
#include "object/vehicles/VehicleText.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/IGame_Level.h"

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
    const VehicleText& said = chassis().text();

    seat.placed = true;
    seat.hands_in_view = true;
    seat.view_lags = true;
    seat.cameras[SeatDef::First] = "car_firsteye_cam";
    seat.cameras[SeatDef::Chase] = "car_look_cam";
    seat.cameras[SeatDef::Free] = "car_free_cam";
    // Of a car that does not say it: over the middle, where the windows of a cabin are.
    const Fbox& box = BoundingBox();
    Fvector cabin = Fvector().add(box.vMin, box.vMax).mul(0.5f);
    cabin.y = std::lerp(box.vMin.y, box.vMax.y, 0.75f);
    seat.camera_pos = said.read("camera_pos", cabin);
    if (index)
        return;

    seat.role = SeatRole::Driver;
    const pcstr place = said.read<pcstr>("driver_place", nullptr);
    seat.shown = place;
    seat.bone = place ? place : model->LL_BoneName_dbg(model->LL_GetBoneRoot());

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

bool CCar::drive_of(SeatDrive& drive) const
{
    if (!g_Alive() || !SeatHost::drive_of(drive))
        return false;
    drive.lights = m_lights.reach();
    drive.lights_burn = m_lights.burn();
    return true;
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
    Fvector out;
    SDoor* const beside = door_by(seat.eyes(), out);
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

CCar::SDoor* CCar::door_by(const Fvector& point, Fvector& place)
{
    SDoor* nearest = nullptr;
    float least = flt_max;
    for (auto& [bone, door] : m_doors)
    {
        Fvector beside;
        door.GetExitPosition(beside);
        if (const float distance = point.distance_to_sqr(beside); distance < least)
        {
            least = distance;
            nearest = &door;
            place = beside;
        }
    }
    return nearest;
}

static Fvector middle_of(const Seat& seat)
{
    Fmatrix place;
    return seat.place(place) ? place.c : seat.eyes();
}

bool CCar::opens_way(const Seat& seat)
{
    Fvector place;
    SDoor* const door = door_by(middle_of(seat), place);
    if (!door || door->state == SDoor::broken)
        return true;
    door->Open();
    return door->state == SDoor::opened;
}

void CCar::places_by(const Seat& seat, xr_vector<Fvector>& places)
{
    if (Fvector place; door_by(middle_of(seat), place))
        places.push_back(place);
}

void CCar::shut_doors()
{
    for (auto& [bone, door] : m_doors)
    {
        if (door.state == SDoor::opened || door.state == SDoor::opening)
            door.Close();
    }
}

void CCar::seat_taken(Seat& seat)
{
    SeatHost::seat_taken(seat);
    CPhysicsShell& shell = *PPhysicsShell();
    shell.Enable();
    if (!m_carries)
        shell.change_contact_rules([](SPHContactRules& rules) { rules.actor_obstacles = true; });
    m_carries = true;
}

void CCar::seat_left(Seat& seat, CEntityAlive& who)
{
    SeatHost::seat_left(seat, who);
    if (!engaged())
    {
        m_carries = false;
        PPhysicsShell()->change_contact_rules([](SPHContactRules& rules) { rules.actor_obstacles = false; });
    }

    if (seat.def().role == SeatRole::Driver && !who.cast_actor())
        m_lights.TurnOffHeadLights();
}

void CCar::operate(Seat& seat, const ControlIntent& intent)
{
    SeatHost::operate(seat, intent);
    if (seat.def().role != SeatRole::Driver)
        return;
    if (intent.is_pressed(ControlIntent::Lights))
        m_lights.SwitchHeadLights();
    // An NPC sets off with the doors shut.
    if (intent.throttle > 0.f && !seat.occupant()->cast_actor())
        shut_doors();
}

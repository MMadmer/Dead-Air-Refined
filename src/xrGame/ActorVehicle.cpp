#include "StdAfx.h"
#pragma hdrstop

#include "Actor.h"
#include "xrEngine/CameraBase.h"

#include "ActorEffector.h"
#include "holder_custom.h"
#ifdef DEBUG
#include "PHDebug.h"
#endif
#include "alife_space.h"
#include "Hit.h"
#include "PHDestroyable.h"
#include "Car.h"
#include "Include/xrRender/Kinematics.h"

#include "actor_anim_defs.h"
#include "game_object_space.h"
#include "CharacterPhysicsSupport.h"
#include "Inventory.h"

#include "game_object_space.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "script_game_object.h"

void CActor::set_holder(CHolderCustom* holder)
{
    m_holder = holder;
    if (holder)
        m_holder_end.set(smart_cast<CGameObject*>(holder), MakeDelegate<&CActor::HolderGone>(this));
    else
        m_holder_end.clear();
}

void CActor::attach_Vehicle(CHolderCustom* vehicle)
{
    if(!vehicle || m_holder)
        return;

    CCar* car = smart_cast<CCar*>(vehicle);
    if (!car)
        return;

    set_holder(vehicle);

    IRenderVisual* pVis = Visual();
    IKinematicsAnimated* V = smart_cast<IKinematicsAnimated*>(pVis);
    R_ASSERT(V);

    if (!m_holder->attach_Actor(this))
    {
        set_holder(nullptr);
        return;
    }

    // temp play animation
    u16 anim_type = car->DriverAnimationType();
    SVehicleAnimCollection& anims = m_vehicle_anims->m_vehicles_type_collections[anim_type];
    V->PlayCycle(anims.idles[0], false);

    DeclareLookTurns(LookTurns::Head);

    character_physics_support()->movement()->DestroyCharacter();
    EndMovement();
    m_holderID = car->ID();

    SetWeaponHideState(INV_STATE_CAR, true);

    CStepManager::on_animation_start(MotionID(), nullptr);

    // Real Wolf: Колбек на посадку в машину. 01.08.2014.
    if (const auto& listener = this->callback(GameObject::eAttachVehicle))
        listener(car->lua_game_object());
}

void CActor::detach_Vehicle()
{
    if (!m_holder)
        return;
    CCar* car = smart_cast<CCar*>(m_holder);
    if (!car)
        return;

    car->PPhysicsShell()->SplitterHolderDeactivate();

    if (!character_physics_support()->movement()->ActivateBoxDynamic(0))
    {
        car->PPhysicsShell()->SplitterHolderActivate();
        return;
    }
    car->PPhysicsShell()->SplitterHolderActivate();
    leave_vehicle(car);
}

void CActor::leave_vehicle(CCar* car)
{
    m_holder->detach_Actor(); //

    // Real Wolf: колбек на высадку из машины. 01.08.2014.
    if (const auto& listener = this->callback(GameObject::eDetachVehicle))
        listener(car->lua_game_object());

    character_physics_support()->movement()->SetPosition(m_holder->ExitPosition());
    character_physics_support()->movement()->SetVelocity(m_holder->ExitVelocity());

    r_model_yaw = -m_holder->Camera()->yaw;
    r_torso.yaw = r_model_yaw;
    r_model_yaw_dest = r_model_yaw;
    set_holder(nullptr);
    ForgetMovement();
    DeclareLookTurns(LookTurns::Torso);
    IKinematicsAnimated* V = smart_cast<IKinematicsAnimated*>(Visual());
    R_ASSERT(V);
    V->PlayCycle(m_anims->m_normal.legs_idle);
    V->PlayCycle(m_anims->m_normal.m_torso_idle);
    m_holderID = u16(-1);

    SetWeaponHideState(INV_STATE_CAR, false);
}

// The holder is going, whether it lets him out or not.
void CActor::HolderGone(IGameObject*)
{
    CCar* car = smart_cast<CCar*>(m_holder);
    if (!car)
    {
        leave_holder();
        return;
    }

    car->FindExit();
    detach_Vehicle();
    if (m_holder) // no room for him beside it
    {
        if (!PPhysicsShell())
            character_physics_support()->movement()->CreateCharacter();
        leave_vehicle(car);
    }
}

bool CActor::use_Vehicle(CHolderCustom* object)
{
    CHolderCustom* vehicle = object;
    Fvector center;
    Center(center);
    if (m_holder)
    {
        if (!vehicle && m_holder->Use(Device.vCameraPosition, Device.vCameraDirection, center))
            detach_Vehicle();
        else
        {
            if (m_holder == vehicle)
                if (m_holder->Use(Device.vCameraPosition, Device.vCameraDirection, center))
                    detach_Vehicle();
        }
        return true;
    }
    else
    {
        if (vehicle)
        {
            if (vehicle->Use(Device.vCameraPosition, Device.vCameraDirection, center))
            {
                Cameras().RemoveCamEffector(eCEBobbing);
                attach_Vehicle(vehicle);
            }
            // Real Wolf: колбек на использование машины (но не посадку) без учета расстояния. 01.08.2014.
            else if (auto car = smart_cast<CCar*>(vehicle))
                if (const auto& listener = this->callback(GameObject::eUseVehicle))
                    listener(car->lua_game_object());
            return true;
        }
        return false;
    }
}

void CActor::on_requested_spawn(IGameObject* object)
{
    CCar* car = smart_cast<CCar*>(object);
    attach_Vehicle(car);
}

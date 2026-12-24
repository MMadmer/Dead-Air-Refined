#include "StdAfx.h"
#pragma hdrstop

#include "Actor.h"
#include "xrEngine/CameraBase.h"
#include "ActorEffector.h"
#include "CharacterPhysicsSupport.h"
#include "holder_custom.h"
#include "Car.h"

void CActor::leave_holder()
{
    m_holder->detach_Actor();

    if (const CGameObject* go = smart_cast<CGameObject*>(m_holder))
        if (const auto& listener = callback(GameObject::eDetachVehicle))
            listener(go->lua_game_object());

    if (!PPhysicsShell())
        character_physics_support()->movement()->CreateCharacter();
    set_holder(nullptr);
    ForgetMovement();
}

bool CActor::use_HolderEx(CHolderCustom* object, bool bForce)
{
    if (m_holder)
    {
        if (smart_cast<CCar*>(m_holder))
        {
            detach_Vehicle();
            return true;
        }
        if (!m_holder->ExitLocked())
        {
            if (!object || (m_holder == object))
                leave_holder();
        }
        return true;
    }
    if (object && !object->EnterLocked())
    {
        if (smart_cast<CCar*>(object))
        {
            attach_Vehicle(object);
            return m_holder != nullptr;
        }
        Fvector center;
        Center(center);
        if (object->Use(Device.vCameraPosition, Device.vCameraDirection, center))
        {
            if (object->attach_Actor(this))
            {
                // destroy actor character
                character_physics_support()->movement()->DestroyCharacter();

                set_holder(object);
                EndMovement();
                Cameras().RemoveCamEffector(eCEBobbing);

                if (const CGameObject* go = smart_cast<CGameObject*>(m_holder))
                    if (const auto& listener = callback(GameObject::eAttachVehicle))
                        listener(go->lua_game_object());
                return true;
            }
        }
    }
    return false;
}

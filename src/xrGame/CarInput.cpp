#include "StdAfx.h"
#pragma hdrstop
#ifdef DEBUG

#include "PHDebug.h"
#endif
#include "alife_space.h"
#include "Hit.h"
#include "PHDestroyable.h"
#include "Car.h"
#include "Actor.h"
#include "CameraLook.h"
#include "CameraFirstEye.h"
#include "script_entity_action.h"
#include "Common/world/ControlIntent.h"
#include "xrEngine/xr_level_controller.h"
#include "Include/xrRender/Kinematics.h"
#include "Level.h"
#include "CarWeapon.h"

EKeyContext CCar::KeyContext() const { return EKeyContext::Vehicle; }

void CCar::Control(const ControlIntent& intent)
{
    if (intent.view && intent.view <= std::size(camera))
        OnCameraChange(intent.view - 1);
    else if (intent.is_pressed(ControlIntent::Camera))
        OnCameraChange((active_camera->tag + 1) % int(std::size(camera)));
    TurnCamera(intent);

    if (intent.is_pressed(ControlIntent::Engine))
        SwitchEngine();
    if (intent.is_pressed(ControlIntent::Lights))
        m_lights.SwitchHeadLights();
    Operate(intent);
}

void CCar::Operate(const ControlIntent& intent)
{
    if (intent.is_pressed(ControlIntent::GearUp))
        TransmissionUp();
    if (intent.is_pressed(ControlIntent::GearDown))
        TransmissionDown();

    // The gearbox knows a pedal as up or down, and one is let go of before the other is pressed.
    const bool forward = intent.throttle > 0.f, back = intent.brake > 0.f;
    const bool hand_brake = intent.is_held(ControlIntent::Handbrake);
    if (fwp && !forward)
        ReleaseForward();
    if (bkp && !back)
        ReleaseBack();
    if (brp && !hand_brake)
        ReleaseBreaks();
    if (forward && !fwp)
        PressForward();
    if (back && !bkp)
        PressBack();
    if (hand_brake && !brp)
        PressBreaks();

    // An engine started after the pedal was pressed takes the car on.
    if (b_engine_on && e_state_drive == neutral && !b_breaks && fwp != bkp)
        fwp ? DriveForward() : DriveBack();

    if (!fsimilar(m_wheel, intent.steer))
    {
        m_wheel = intent.steer;
        const eStateSteer side = e_state_steer;
        Steer(m_wheel);
        if (side != e_state_steer && OwnerActor())
            OwnerActor()->steer_Vehicle(m_wheel);
    }
}

bool CCar::bfAssignMovement(CScriptEntityAction* tpEntityAction)
{
    if (tpEntityAction->m_tMovementAction.m_bCompleted)
        return false;

    using Keys = CScriptMovementAction;
    const u32 keys = tpEntityAction->m_tMovementAction.m_tInputKeys;
    const auto down = [keys](u32 key) { return (keys & key) != 0; };

    if (down(Keys::eInputKeyEngineOn))
        StartEngine();
    if (down(Keys::eInputKeyEngineOff))
        StopEngine();

    ControlIntent intent;
    intent.throttle = down(Keys::eInputKeyForward) ? 1.f : 0.f;
    intent.brake = down(Keys::eInputKeyBack) ? 1.f : 0.f;
    intent.steer = float(down(Keys::eInputKeyRight)) - float(down(Keys::eInputKeyLeft));
    if (down(Keys::eInputKeyShiftUp))
        intent.pressed |= ControlIntent::GearUp;
    if (down(Keys::eInputKeyShiftDown))
        intent.pressed |= ControlIntent::GearDown;
    if (down(Keys::eInputKeyBreaks))
        intent.held |= ControlIntent::Handbrake;
    Operate(intent);

    return true;
}

bool CCar::bfAssignObject(CScriptEntityAction* tpEntityAction)
{
    CScriptObjectAction& l_tObjectAction = tpEntityAction->m_tObjectAction;
    if (l_tObjectAction.m_bCompleted || !xr_strlen(l_tObjectAction.m_caBoneName))
        return ((l_tObjectAction.m_bCompleted = true) == false);

    s16 l_sBoneID = smart_cast<IKinematics*>(Visual())->LL_BoneID(l_tObjectAction.m_caBoneName);
    if (is_Door(l_sBoneID))
    {
        switch (l_tObjectAction.m_tGoalType)
        {
        case MonsterSpace::eObjectActionActivate:
        {
            if (!DoorOpen(l_sBoneID))
                return ((l_tObjectAction.m_bCompleted = true) == false);
            break;
        }
        case MonsterSpace::eObjectActionDeactivate:
        {
            if (!DoorClose(l_sBoneID))
                return ((l_tObjectAction.m_bCompleted = true) == false);
            break;
        }
        case MonsterSpace::eObjectActionUse:
        {
            if (!DoorSwitch(l_sBoneID))
                return ((l_tObjectAction.m_bCompleted = true) == false);
            break;
        }
        default: return ((l_tObjectAction.m_bCompleted = true) == false);
        }
        return false;
    }
    SCarLight* light = nullptr;
    if (m_lights.findLight(l_sBoneID, light))
    {
        switch (l_tObjectAction.m_tGoalType)
        {
        case MonsterSpace::eObjectActionActivate:
        {
            light->TurnOn();
            return ((l_tObjectAction.m_bCompleted = true) == false);
        }
        case MonsterSpace::eObjectActionDeactivate:
        {
            light->TurnOff();
            return ((l_tObjectAction.m_bCompleted = true) == false);
        }
        case MonsterSpace::eObjectActionUse:
        {
            light->Switch();
            return ((l_tObjectAction.m_bCompleted = true) == false);
        }
        default: return ((l_tObjectAction.m_bCompleted = true) == false);
        }
    }

    return false;
}

void CCar::Action(u16 id, u32 flags)
{
    if (m_car_weapon)
        m_car_weapon->Action(id, flags);
}
void CCar::SetParam(int id, Fvector2 val)
{
    if (m_car_weapon)
        m_car_weapon->SetParam(id, val);
}
void CCar::SetParam(int id, Fvector val)
{
    if (m_car_weapon)
        m_car_weapon->SetParam(id, val);
}
bool CCar::WpnCanHit()
{
    if (m_car_weapon)
        return m_car_weapon->AllowFire();
    return false;
}

float CCar::FireDirDiff()
{
    if (m_car_weapon)
        return m_car_weapon->FireDirDiff();
    return 0.0f;
}
#include "script_game_object.h"
#include "script_game_object_impl.h"
#include "car_memory.h"
#include "visual_memory_manager.h"

bool CCar::isObjectVisible(CScriptGameObject* O_)
{
    if (m_memory)
    {
        return m_memory->visual().visible_now(&O_->object());
    }
    else
    {
        if (!O_)
        {
            Msg("Attempt to call CCar::isObjectVisible method wihth passed NULL parameter");
            return false;
        }
        IGameObject* O = &O_->object();
        Fvector dir_to_object;
        Fvector to_point;
        O->Center(to_point);

        Fvector from_point;
        Center(from_point);

        if (HasWeapon())
        {
            from_point.y = XFORM().c.y + m_car_weapon->_height();
        }

        dir_to_object.sub(to_point, from_point).normalize_safe();
        float ray_length = from_point.distance_to(to_point);

        BOOL res = Level().ObjectSpace.RayTest(from_point, dir_to_object, ray_length, collide::rqtStatic, nullptr, nullptr);
        return (0 == res);
    }
}

bool CCar::HasWeapon() { return (m_car_weapon != nullptr); }
Fvector CCar::CurrentVel()
{
    Fvector lin_vel;
    m_pPhysicsShell->get_LinearVel(lin_vel);

    return lin_vel;
}

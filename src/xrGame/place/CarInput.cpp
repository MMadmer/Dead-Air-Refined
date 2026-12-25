#include "StdAfx.h"
#pragma hdrstop
#ifdef DEBUG

#include "base/PHDebug.h"
#endif
#include "place/Car.h"
#include "creature/script_entity_action.h"
#include "Common/world/ControlIntent.h"
#include "xrEngine/xr_level_controller.h"
#include "Include/xrRender/Kinematics.h"
#include "object/Level.h"
#include "base/ai_monster_space.h"
#include "place/CarLights.h"
#include "object/light_fixture.h"
#include "object/PhysicsShellHolder.h"
#include "creature/script_abstract_action.h"
#include "creature/script_movement_action.h"
#include "creature/script_object_action.h"
#include "object/seats/Turrets.h"
#include "object/vehicles/Chassis.h"
#include "level/vision_client.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/IGame_Level.h"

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
    chassis().operate(intent);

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
    if (LightFixture* light = m_lights.FindLight(l_sBoneID))
    {
        switch (l_tObjectAction.m_tGoalType)
        {
        case MonsterSpace::eObjectActionActivate:
        {
            light->set(true);
            return ((l_tObjectAction.m_bCompleted = true) == false);
        }
        case MonsterSpace::eObjectActionDeactivate:
        {
            light->set(false);
            return ((l_tObjectAction.m_bCompleted = true) == false);
        }
        case MonsterSpace::eObjectActionUse:
        {
            light->set(!light->burns());
            return ((l_tObjectAction.m_bCompleted = true) == false);
        }
        default: return ((l_tObjectAction.m_bCompleted = true) == false);
        }
    }

    return false;
}

bool CCar::WpnCanHit()
{
    const TurretGun* const gun = turret();
    return gun && gun->on_target();
}

float CCar::FireDirDiff()
{
    const TurretGun* const gun = turret();
    return gun ? rad2deg(gun->off_target()) : 0.f;
}
#include "object/script_game_object.h"
#include "object/GameObject.h"
#include "place/car_memory.h"
#include "object/visual_memory_manager.h"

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

        if (const TurretGun* const gun = turret())
            from_point.y = XFORM().c.y + gun->height();

        dir_to_object.sub(to_point, from_point).normalize_safe();
        float ray_length = from_point.distance_to(to_point);

        BOOL res = Level().ObjectSpace.RayTest(from_point, dir_to_object, ray_length, collide::rqtStatic, nullptr, nullptr);
        return (0 == res);
    }
}

bool CCar::HasWeapon() { return turret(); }
Fvector CCar::CurrentVel()
{
    Fvector lin_vel;
    m_pPhysicsShell->get_LinearVel(lin_vel);

    return lin_vel;
}

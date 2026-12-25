////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_stalker_script.cpp
//	Created 	: 29.09.2003
//  Modified 	: 29.09.2003
//	Author		: Dmitriy Iassenev
//	Description : Stalker script functions
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/stalker_animation_manager.h"
#include "creature/script_entity_action.h"
#include "item/Torch.h"
#include "item/Inventory.h"
#include "item/Weapon.h"
#include "item/WeaponMagazined.h"
#include "Include/xrRender/Kinematics.h"
#include "xrScriptEngine/script_engine.hpp"
#include "creature/sight_manager.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "base/ai_monster_space.h"
#include "object/GameObject.h"
#include "item/HudItem.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "creature/object_handler.h"
#include "creature/script_abstract_action.h"
#include "creature/script_animation_action.h"
#include "object/script_entity.h"
#include "creature/script_movement_action.h"
#include "creature/script_object_action.h"
#include "creature/script_watch_action.h"
#include "base/sight_manager_space.h"
#include "creature/stalker_animation_pair.h"
#include "creature/stalker_movement_manager_base.h"
#include "xrEngine/ObjectRef.h"

CWeapon* CAI_Stalker::GetCurrentWeapon() const { return (smart_cast<CWeapon*>(inventory().ActiveItem())); }
u32 CAI_Stalker::GetWeaponAmmo() const
{
    if (!GetCurrentWeapon())
        return (0);
    return (GetCurrentWeapon()->GetSuitableAmmoTotal(true));
}

CInventoryItem* CAI_Stalker::GetMedikit() const
{
    return nullptr;
}

CInventoryItem* CAI_Stalker::GetFood() const
{
    return nullptr;
}

void CAI_Stalker::ResetScriptData(void* P) { inherited::ResetScriptData(P); }
bool CAI_Stalker::bfAssignMovement(CScriptEntityAction* tpEntityAction)
{
    if (!inherited::bfAssignMovement(tpEntityAction))
        return (false);

    CScriptMovementAction& l_tMovementAction = tpEntityAction->m_tMovementAction;
    CScriptWatchAction& l_tWatchAction = tpEntityAction->m_tWatchAction;
    CScriptAnimationAction& l_tAnimationAction = tpEntityAction->m_tAnimationAction;
    CScriptObjectAction& l_tObjectAction = tpEntityAction->m_tObjectAction;

    CObjectHandler::set_goal(l_tObjectAction.m_tGoalType);

    movement().set_path_type(movement().path_type());
    movement().set_detail_path_type(l_tMovementAction.m_tPathType);
    movement().set_body_state(l_tMovementAction.m_tBodyState);
    movement().set_movement_type(l_tMovementAction.m_tMovementType);
    movement().set_mental_state(l_tAnimationAction.m_tMentalState);
    sight().setup(l_tWatchAction.m_tWatchType, &l_tWatchAction.m_tWatchVector);
    movement().update(Device.dwTimeDelta);
    sight().update();

    return (true);
}

bool CAI_Stalker::bfAssignWatch(CScriptEntityAction* tpEntityAction)
{
    if (!inherited::bfAssignWatch(tpEntityAction))
        return (false);

    CScriptWatchAction& l_tWatchAction = tpEntityAction->m_tWatchAction;

    switch (l_tWatchAction.m_tGoalType)
    {
    case CScriptWatchAction::eGoalTypeObject:
    {
        if (l_tWatchAction.m_tpObjectToWatch.lost())
        {
            l_tWatchAction.m_bCompleted = true;
            return (false);
        }
        if (!xr_strlen(l_tWatchAction.m_bone_to_watch))
            l_tWatchAction.m_tpObjectToWatch->Center(l_tWatchAction.m_tWatchVector);
        else
        {
            CBoneInstance& l_tBoneInstance =
                smart_cast<IKinematics*>(l_tWatchAction.m_tpObjectToWatch->Visual())
                    ->LL_GetBoneInstance(smart_cast<IKinematics*>(l_tWatchAction.m_tpObjectToWatch->Visual())
                                             ->LL_BoneID(l_tWatchAction.m_bone_to_watch));
            Fmatrix l_tMatrix;

            l_tMatrix = l_tBoneInstance.mTransform;
            l_tMatrix.mulA_43(l_tWatchAction.m_tpObjectToWatch->XFORM());

            l_tWatchAction.m_tWatchVector = l_tMatrix.c;
        }
        sight().setup(l_tWatchAction.m_tWatchType, &l_tWatchAction.m_tWatchVector);
        break;
    }
    case CScriptWatchAction::eGoalTypeDirection:
    {
        sight().setup(l_tWatchAction.m_tWatchType, &l_tWatchAction.m_tWatchVector);
        break;
    }
    case CScriptWatchAction::eGoalTypeWatchType: { break;
    }
    case CScriptWatchAction::eGoalTypeCurrent:
    {
        l_tWatchAction.m_tWatchType = SightManager::eSightTypeCurrentDirection;
        l_tWatchAction.m_bCompleted = true;
        return (false);
    }
    default: NODEFAULT;
    }

    if ((CScriptWatchAction::eGoalTypeWatchType != l_tWatchAction.m_tGoalType) &&
        (angle_difference(movement().m_head.target.yaw, movement().m_head.current.yaw) < EPS_L) &&
        (angle_difference(movement().m_head.target.pitch, movement().m_head.current.pitch) < EPS_L))
        l_tWatchAction.m_bCompleted = true;
    else
        l_tWatchAction.m_bCompleted = false;

    return (!l_tWatchAction.m_bCompleted);
}

bool CAI_Stalker::bfAssignObject(CScriptEntityAction* tpEntityAction)
{
    CScriptObjectAction& l_tObjectAction = tpEntityAction->m_tObjectAction;
    CInventoryItem* l_tpInventoryItem = smart_cast<CInventoryItem*>(l_tObjectAction.m_tpObject.get());

    if (!inherited::bfAssignObject(tpEntityAction) || !l_tObjectAction.m_tpObject || !l_tpInventoryItem)
    {
        if (!inventory().ActiveItem())
        {
            CObjectHandler::set_goal(eObjectActionIdle);
        }
        else
        {
            CObjectHandler::set_goal(eObjectActionIdle, inventory().ActiveItem());
        }

        return ((l_tObjectAction.m_bCompleted = (CObjectHandler::goal_reached())) == false);
    }

    if (!l_tpInventoryItem->object().H_Parent())
        return (true);

    CWeapon* l_tpWeapon = smart_cast<CWeapon*>(inventory().ActiveItem());
    CWeaponMagazined* l_tpWeaponMagazined = smart_cast<CWeaponMagazined*>(inventory().ActiveItem());

    if (l_tpWeaponMagazined)
        l_tpWeaponMagazined->SetQueueSize(l_tObjectAction.m_dwQueueSize);

    switch (l_tObjectAction.m_tGoalType)
    {
    case eObjectActionIdle:
    {
        if (!l_tpWeapon)
            return ((l_tObjectAction.m_bCompleted = true) == false);
        CObjectHandler::set_goal(eObjectActionIdle, l_tpInventoryItem);
        return ((l_tObjectAction.m_bCompleted = (CObjectHandler::goal_reached())) == false);
        break;
    }
    case eObjectActionFire1:
    {
        CObjectHandler::set_goal(eObjectActionFire1, l_tpInventoryItem);
        if (inventory().ActiveItem() && l_tpWeapon)
        {
            if (l_tpWeapon->GetAmmoElapsed())
            {
            }
            else
            {
                if (l_tpWeapon->GetSuitableAmmoTotal())
                {
                }
                else
                    l_tObjectAction.m_bCompleted = true;
            }
        }
        break;
    }
    case eObjectActionFire2:
    {
        CObjectHandler::set_goal(eObjectActionFire2, l_tpInventoryItem);
        if (inventory().ActiveItem() && l_tpWeapon)
        {
            if (l_tpWeapon->GetAmmoElapsed())
            {
            }
            else
            {
                if (l_tpWeapon->GetSuitableAmmoTotal())
                {
                }
                else
                    l_tObjectAction.m_bCompleted = true;
            }
        }
        break;
    }
    case eObjectActionReload2:
    case eObjectActionReload1:
    {
        if (!l_tpWeapon)
            return ((l_tObjectAction.m_bCompleted = true) == false);
        CObjectHandler::set_goal(eObjectActionReload1, l_tpInventoryItem);
        if (inventory().ActiveItem()->object().ID() == l_tObjectAction.m_tpObject->ID())
        {
            if (CWeapon::eReload == l_tpWeapon->GetState() ||
                l_tpWeapon->GetAmmoElapsed() == l_tpWeapon->GetAmmoMagSize())
                l_tObjectAction.m_bCompleted = true;
        }
        else
            GEnv.ScriptEngine->script_log(
                LuaMessageType::Error, "cannot reload active item because it is not selected!");

        break;
    }
    case eObjectActionActivate:
    {
        CTorch* torch = smart_cast<CTorch*>(l_tObjectAction.m_tpObject.get());
        if (torch)
        {
            torch->Switch(true);
            break;
        }
        CObjectHandler::set_goal(eObjectActionIdle, l_tpInventoryItem);
        return ((l_tObjectAction.m_bCompleted = (CObjectHandler::goal_reached())) == false);

        break;
    }
    case eObjectActionDeactivate:
    {
        CTorch* torch = smart_cast<CTorch*>(l_tObjectAction.m_tpObject.get());
        if (torch)
        {
            torch->Switch(false);
            break;
        }
        CObjectHandler::set_goal(eObjectActionIdle);
        return ((l_tObjectAction.m_bCompleted = (CObjectHandler::goal_reached())) == false);
        break;
    }
    case eObjectActionUse:
    {
        CObjectHandler::set_goal(eObjectActionUse);
        return ((l_tObjectAction.m_bCompleted = (CObjectHandler::goal_reached())) == false);
        break;
    }
    case eObjectActionTake:
    {
        if (inventory().GetItemFromInventory(l_tObjectAction.m_tpObject->cName().c_str()))
        {
            GEnv.ScriptEngine->script_log(LuaMessageType::Error, "item is already in the inventory!");
            return ((l_tObjectAction.m_bCompleted = true) == false);
        }
        feel_touch_new(l_tObjectAction.m_tpObject);
        l_tObjectAction.m_bCompleted = true;
        break;
    }
    case eObjectActionDrop:
    {
        if (!inventory().GetItemFromInventory(l_tObjectAction.m_tpObject->cName().c_str()))
        {
            GEnv.ScriptEngine->script_log(LuaMessageType::Error, "item is not in the inventory!");
            return ((l_tObjectAction.m_bCompleted = true) == false);
        }
        DropItemSendMessage(l_tObjectAction.m_tpObject);
        break;
    }
    default:
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "[%s] : a stalker cannot do the action %u with an item!",
            cName().c_str(), u32(l_tObjectAction.m_tGoalType));
        return ((l_tObjectAction.m_bCompleted = true) == false);
    }

    return (true);
}

bool CAI_Stalker::bfAssignAnimation(CScriptEntityAction* tpEntityAction)
{
    if (!inherited::bfAssignAnimation(tpEntityAction))
        return (false);

    if (xr_strlen(tpEntityAction->m_tAnimationAction.m_caAnimationToPlay))
    {
#ifdef _DEBUG
//		Msg				("%6d Assigning animation :
//%s",Device.dwTimeGlobal,*tpEntityAction->m_tAnimationAction.m_caAnimationToPlay);
#endif
        animation().torso().reset();
        animation().legs().reset();
    }

    return (true);
}

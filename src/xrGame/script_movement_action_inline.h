////////////////////////////////////////////////////////////////////////////
//	Module 		: script_movement_action_inline.h
//	Created 	: 30.09.2003
//  Modified 	: 29.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Script movement action class inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "ai_monster_space.h"
#include "detail_path_manager_space.h"
#include "script_abstract_action.h"
#include "script_game_object.h"
#include "xrEngine/Feel_Touch.h"

IC CScriptMovementAction::CScriptMovementAction(MonsterSpace::EBodyState tBodyState,
    MonsterSpace::EMovementType tMovementType, DetailPathManager::EDetailPathType tPathType,
    CScriptGameObject* tpObjectToGo, float fSpeed)
{
    SetBodyState(tBodyState);
    SetMovementType(tMovementType);
    SetPathType(tPathType);
    SetObjectToGo(tpObjectToGo);
    SetSpeed(fSpeed);
}

IC CScriptMovementAction::CScriptMovementAction(MonsterSpace::EBodyState tBodyState,
    MonsterSpace::EMovementType tMovementType, DetailPathManager::EDetailPathType tPathType, Fvector* tPosition,
    float fSpeed)
{
    SetBodyState(tBodyState);
    SetMovementType(tMovementType);
    SetPathType(tPathType);
    SetPosition(*tPosition);
    SetSpeed(fSpeed);
}

IC CScriptMovementAction::CScriptMovementAction(const EInputKeys tInputKeys, float fSpeed)
{
    SetInputKeys(tInputKeys);
    SetSpeed(fSpeed);
}

// --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
// Monsters
// --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
IC CScriptMovementAction::CScriptMovementAction(MonsterSpace::EScriptMonsterMoveAction tAct, Fvector* tPosition,
    float dist_to_end, MonsterSpace::EScriptMonsterSpeedParam speed_param)
{
    m_tMoveAction = tAct;
    SetPosition(*tPosition);
    m_tSpeedParam = speed_param;
    m_fDistToEnd = dist_to_end;
}

IC CScriptMovementAction::CScriptMovementAction(MonsterSpace::EScriptMonsterMoveAction tAct,
    CScriptGameObject* tpObjectToGo, float dist_to_end, MonsterSpace::EScriptMonsterSpeedParam speed_param)
{
    m_tMoveAction = tAct;
    SetObjectToGo(tpObjectToGo);
    m_tSpeedParam = speed_param;
    m_fDistToEnd = dist_to_end;
}

// --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
IC void CScriptMovementAction::SetPatrolPath(const CPatrolPath* path, const shared_str& path_name)
{
    m_path = path;
    m_path_name = path_name;
    m_tGoalType = eGoalTypePatrolPath;
    m_bCompleted = false;
}

IC void CScriptMovementAction::SetPosition(const Fvector& tPosition)
{
    m_tDestinationPosition = tPosition;
    m_tGoalType = eGoalTypePathPosition;
    m_bCompleted = false;
}

IC void CScriptMovementAction::SetSpeed(float fSpeed)
{
    m_fSpeed = fSpeed;
    m_bCompleted = false;
}

IC void CScriptMovementAction::SetPatrolRandom(bool bRandom)
{
    m_bRandom = bRandom;
    m_bCompleted = false;
}

IC void CScriptMovementAction::SetInputKeys(const EInputKeys tInputKeys)
{
    m_tInputKeys = tInputKeys;
    m_tGoalType = eGoalTypeInput;
    m_bCompleted = false;
}

IC void CScriptMovementAction::initialize() {}

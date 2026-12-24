////////////////////////////////////////////////////////////////////////////
//	Module 		: script_watch_action.cpp
//	Created 	: 30.09.2003
//  Modified 	: 29.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Script watch action class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "script_watch_action.h"
#include "script_game_object.h"
#include "script_enum.h"

void CScriptWatchAction::SetWatchObject(CScriptGameObject* tpObjectToWatch)
{
    m_tpObjectToWatch = tpObjectToWatch->operator IGameObject*();
    m_tGoalType = eGoalTypeObject;
    m_bCompleted = false;
}

void CScriptWatchAction::SetWatchType(SightManager::ESightType tWatchType)
{
    if (script_sight_known("look : type", tWatchType))
        m_tWatchType = tWatchType;
    m_bCompleted = false;
}

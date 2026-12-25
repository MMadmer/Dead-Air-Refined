////////////////////////////////////////////////////////////////////////////
//	Module 		: script_watch_action.cpp
//	Created 	: 30.09.2003
//  Modified 	: 29.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Script watch action class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/script_watch_action.h"
#include "object/script_game_object.h"
#include "xrScriptEngine/script_enum.hpp"

bool script_sight_known(pcstr method, SightManager::ESightType sight_type)
{
    using namespace SightManager;
    return script_value_known(method, sight_type,
        { eSightTypeCurrentDirection, eSightTypePathDirection, eSightTypeDirection, eSightTypePosition, eSightTypeCover,
            eSightTypeSearch, eSightTypeCoverLookOver, eSightTypeFirePosition, eSightTypeAnimationDirection });
}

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

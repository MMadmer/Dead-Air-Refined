////////////////////////////////////////////////////////////////////////////
//	Module 		: script_monster_action_inline.h
//	Created 	: 30.09.2003
//  Modified 	: 29.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Script monster action class inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "base/ai_monster_space.h"
#include "creature/script_abstract_action.h"
#include "object/script_game_object.h"

IC CScriptMonsterAction::CScriptMonsterAction(MonsterSpace::EScriptMonsterGlobalAction action)
{
    m_tAction = action;
    m_bCompleted = false;
}

IC CScriptMonsterAction::CScriptMonsterAction(MonsterSpace::EScriptMonsterGlobalAction action, CScriptGameObject* tObj)
{
    m_tAction = action;
    m_bCompleted = false;
    SetObject(tObj);
}

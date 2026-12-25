////////////////////////////////////////////////////////////////////////////
//	Module 		: script_monster_action.h
//	Created 	: 30.09.2003
//  Modified 	: 29.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Script monster action class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/script_abstract_action.h"
#include "base/ai_monster_space.h"
#include "xrEngine/ObjectRef.h"

class CScriptGameObject;

class CScriptMonsterAction : public CScriptAbstractAction
{
public:
    MonsterSpace::EScriptMonsterGlobalAction m_tAction{ MonsterSpace::eGA_None };
    ObjectRef<IGameObject> m_tObject;

public:
    IC CScriptMonsterAction() = default;
    IC CScriptMonsterAction(MonsterSpace::EScriptMonsterGlobalAction action);
    IC CScriptMonsterAction(MonsterSpace::EScriptMonsterGlobalAction action, CScriptGameObject* tObj);
    void SetObject(CScriptGameObject* tObj);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

#include "creature/script_monster_action_inline.h"

////////////////////////////////////////////////////////////////////////////
//	Module 		: script_object_action.h
//	Created 	: 30.09.2003
//  Modified 	: 29.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Script object action class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/script_abstract_action.h"

#include "base/ai_monster_space.h"
#include "xrEngine/ObjectRef.h"

class CScriptGameObject;

class CScriptObjectAction : public CScriptAbstractAction
{
public:
    ObjectRef<IGameObject> m_tpObject;
    MonsterSpace::EObjectAction m_tGoalType{ MonsterSpace::eObjectActionIdle };
    u32 m_dwQueueSize{};
    shared_str m_caBoneName;

public:
    IC CScriptObjectAction() = default;
    IC CScriptObjectAction(
        CScriptGameObject* tpLuaGameObject, MonsterSpace::EObjectAction tObjectActionType, u32 dwQueueSize = u32(-1));
    IC CScriptObjectAction(LPCSTR caBoneName, MonsterSpace::EObjectAction tObjectActionType);
    IC CScriptObjectAction(MonsterSpace::EObjectAction tObjectActionType);
    void SetObject(CScriptGameObject* tpLuaGameObject);
    IC void SetObject(LPCSTR caBoneName);
    IC void SetObjectAction(MonsterSpace::EObjectAction tObjectActionType);
    IC void SetQueueSize(u32 dwQueueSize);
    IC void initialize();

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

#include "creature/script_object_action_inline.h"

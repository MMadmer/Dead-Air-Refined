////////////////////////////////////////////////////////////////////////////
//	Module 		: script_action_wrapper_inline.h
//	Created 	: 19.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script action wrapper inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/action_base.h"
#include "object/script_game_object.h"

IC CScriptActionWrapper::CScriptActionWrapper(CScriptGameObject* object, LPCSTR action_name)
    : CScriptActionBase(object, action_name)
{
}

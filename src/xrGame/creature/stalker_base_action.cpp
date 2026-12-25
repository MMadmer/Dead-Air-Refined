////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_base_action.cpp
//	Created 	: 25.03.2004
//  Modified 	: 27.09.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker base action
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/stalker_base_action.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/stalker_animation_manager.h"
#include "creature/stalker_planner.h"
#include "creature/action_base.h"

using namespace StalkerSpace;

CStalkerActionBase::CStalkerActionBase(CAI_Stalker* object, LPCSTR action_name) : inherited(object, action_name) {}
void CStalkerActionBase::initialize()
{
    inherited::initialize();
    object().animation().clear_script_animations();
    object().brain().affect_cover(false);
}

void CStalkerActionBase::execute() { inherited::execute(); }
void CStalkerActionBase::finalize()
{
    inherited::finalize();
    object().animation().clear_script_animations();
}

CStalkerActionAlreadyDead::CStalkerActionAlreadyDead(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionAlreadyDead::execute()
{
    inherited::execute();
    object().brain().active(false);
}

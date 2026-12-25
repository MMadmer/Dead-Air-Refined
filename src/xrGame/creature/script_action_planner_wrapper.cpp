////////////////////////////////////////////////////////////////////////////
//	Module 		: script_action_planner_wrapper.cpp
//	Created 	: 19.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script action planner wrapper
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/script_action_planner_wrapper.h"
#include "object/script_game_object.h"
#include "base/ai_debug.h"
#include "xrScriptEngine/script_call.hpp"
#include "xrScriptEngine/script_method.hpp"

void CScriptActionPlannerWrapper::setup(CScriptGameObject* object)
{
    set_use_log(!!psAI_Flags.test(aiGOAPScript));
    call_script_method<"setup">(*this, object);
}

void CScriptActionPlannerWrapper::setup_static(CScriptActionPlanner* planner, CScriptGameObject* object)
{
    planner->CScriptActionPlanner::setup(object);
}

void CScriptActionPlannerWrapper::update()
{
    if ((psAI_Flags.test(aiGOAPScript) && !m_use_log) || (!psAI_Flags.test(aiGOAPScript) && m_use_log))
        set_use_log(!!psAI_Flags.test(aiGOAPScript));

    if (script_method<"update", 0, false>.ends_native(*this, typeid(CScriptActionPlanner)))
        return CScriptActionPlanner::update();
    call_script_method<"update">(*this);
}

void CScriptActionPlannerWrapper::update_static(CScriptActionPlanner* planner)
{
    planner->CScriptActionPlanner::update();
}

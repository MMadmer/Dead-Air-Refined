////////////////////////////////////////////////////////////////////////////
//	Module 		: script_action_planner_action_wrapper.cpp
//	Created 	: 29.03.2004
//  Modified 	: 29.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script action planner action wrapper
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/script_action_planner_action_wrapper.h"
#include "object/script_game_object.h"
#include "xrScriptEngine/script_call.hpp"
#include "creature/action_base.h"
#include "base/property_storage.h"
#include "xrScriptEngine/script_method.hpp"

void CScriptActionPlannerActionWrapper::setup(CScriptGameObject* object, CPropertyStorage* storage)
{
    call_script_method<"setup">(*this, object, storage);
}

void CScriptActionPlannerActionWrapper::setup_static(
    CScriptActionPlannerAction* planner, CScriptGameObject* object, CPropertyStorage* storage)
{
    planner->CScriptActionPlannerAction::setup(object, storage);
}

void CScriptActionPlannerActionWrapper::initialize() { call_script_method<"initialize">(*this); }
void CScriptActionPlannerActionWrapper::initialize_static(CScriptActionPlannerAction* action)
{
    action->CScriptActionPlannerAction::initialize();
}

void CScriptActionPlannerActionWrapper::execute()
{
    if (script_method<"execute", 0, false>.ends_native(*this, typeid(inherited)))
        return inherited::execute();
    call_script_method<"execute">(*this);
}

void CScriptActionPlannerActionWrapper::execute_static(CScriptActionPlannerAction* action)
{
    action->CScriptActionPlannerAction::execute();
}

void CScriptActionPlannerActionWrapper::finalize() { call_script_method<"finalize">(*this); }
void CScriptActionPlannerActionWrapper::finalize_static(CScriptActionPlannerAction* action)
{
    action->CScriptActionPlannerAction::finalize();
}

CScriptActionPlannerActionWrapper::_edge_value_type CScriptActionPlannerActionWrapper::weight(
    const CSConditionState& condition0, const CSConditionState& condition1) const
{
    if (script_method<"weight", 2, true>.ends_native(*this, typeid(inherited)))
        return inherited::weight(condition0, condition1);
    return call_script_method<"weight", _edge_value_type>(*this, condition0, condition1);
}

CScriptActionPlannerActionWrapper::_edge_value_type CScriptActionPlannerActionWrapper::weight_static(
    CScriptActionPlannerAction* action, const CSConditionState& condition0, const CSConditionState& condition1)
{
    return (
        ((const CScriptActionPlannerActionWrapper*)action)->CScriptActionPlannerAction::weight(condition0, condition1));
}

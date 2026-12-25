////////////////////////////////////////////////////////////////////////////
//	Module 		: script_action_wrapper.h
//	Created 	: 19.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script action wrapper
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "script/script_action_wrapper.h"
#include "object/script_game_object.h"
#include "xrScriptEngine/script_call.hpp"
#include "xrScriptEngine/script_engine.hpp"
#include "base/property_storage.h"
#include "xrScriptEngine/script_method.hpp"

void CScriptActionWrapper::setup(CScriptGameObject* object, CPropertyStorage* storage)
{
    call_script_method<"setup">(*this, object, storage);
}

void CScriptActionWrapper::setup_static(CScriptActionBase* action, CScriptGameObject* object, CPropertyStorage* storage)
{
    action->CScriptActionBase::setup(object, storage);
}

void CScriptActionWrapper::initialize() { call_script_method<"initialize">(*this); }
void CScriptActionWrapper::initialize_static(CScriptActionBase* action) { action->CScriptActionBase::initialize(); }
void CScriptActionWrapper::execute() { call_script_method<"execute">(*this); }
void CScriptActionWrapper::execute_static(CScriptActionBase* action) { action->CScriptActionBase::execute(); }
void CScriptActionWrapper::finalize() { call_script_method<"finalize">(*this); }
void CScriptActionWrapper::finalize_static(CScriptActionBase* action) { action->CScriptActionBase::finalize(); }

CScriptActionWrapper::edge_value_type CScriptActionWrapper::weight(const CSConditionState& condition0, const CSConditionState& condition1) const
{
    // A planner asks for every edge of its search.
    if (script_method<"weight", 2, true>.ends_native(*this, typeid(CScriptActionBase)))
        return CScriptActionBase::weight(condition0, condition1);

    auto _weight = call_script_method<"weight", edge_value_type>(*this, condition0, condition1);
    if (_weight < min_weight())
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "Weight is less than effect count! It is corrected from %d to %d", _weight, min_weight());
        _weight = min_weight();
    }
    return _weight;
}

CScriptActionWrapper::edge_value_type CScriptActionWrapper::weight_static(CScriptActionBase* action, const CSConditionState& condition0, const CSConditionState& condition1)
{
    return ((const CScriptActionWrapper*)action)->CScriptActionBase::weight(condition0, condition1);
}

////////////////////////////////////////////////////////////////////////////
//	Module 		: script_property_evaluator_wrapper.cpp
//	Created 	: 19.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script property evaluator wrapper
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "script/script_property_evaluator_wrapper.h"
#include "object/script_game_object.h"
#include "xrScriptEngine/script_call.hpp"
#include "xrScriptEngine/script_engine.hpp"
#include "base/property_storage.h"

void CScriptPropertyEvaluatorWrapper::setup(CScriptGameObject* object, CPropertyStorage* storage)
{
    call_script_method<"setup">(*this, object, storage);
}

void CScriptPropertyEvaluatorWrapper::setup_static(
    CScriptPropertyEvaluator* evaluator, CScriptGameObject* object, CPropertyStorage* storage)
{
    evaluator->CScriptPropertyEvaluator::setup(object, storage);
}

bool CScriptPropertyEvaluatorWrapper::evaluate()
{
    try
    {
        return call_script_method<"evaluate", bool>(*this);
    }
    catch (...)
    {
        report_failure(*this);
    }
    return (false);
}

void CScriptPropertyEvaluatorWrapper::report_failure(const CScriptPropertyEvaluator& evaluator)
{
    GEnv.ScriptEngine->script_log(LuaMessageType::Error,
        "SCRIPT RUNTIME ERROR : evaluator [%s] returns value with not a bool type!", evaluator.m_evaluator_name);
}

bool CScriptPropertyEvaluatorWrapper::evaluate_static(CScriptPropertyEvaluator* evaluator)
{
    return (evaluator->CScriptPropertyEvaluator::evaluate());
}

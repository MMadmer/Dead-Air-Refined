////////////////////////////////////////////////////////////////////////////
//	Module 		: script_property_evaluator_wrapper.h
//	Created 	: 19.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script property evaluator wrapper
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/property_evaluator.h"

class CPropertyStorage;

class CScriptGameObject;

using CScriptPropertyEvaluator = CPropertyEvaluator<CScriptGameObject>;

class CScriptPropertyEvaluatorWrapper : public CScriptPropertyEvaluator, public luabind::wrap_base
{
public:
    IC CScriptPropertyEvaluatorWrapper(CScriptGameObject* object = nullptr, LPCSTR evaluator_name = "");
    void setup(CScriptGameObject* object, CPropertyStorage* storage) override;
    static void setup_static(CScriptPropertyEvaluator* evaluator, CScriptGameObject* object, CPropertyStorage* storage);
    bool evaluate() override;
    static bool evaluate_static(CScriptPropertyEvaluator* evaluator);
    const luabind::wrap_base* script_object() const override { return this; }

    // The log's line of an evaluator that answers nothing: it raised an error.
    static void report_failure(const CScriptPropertyEvaluator& evaluator);
};

#include "script/script_property_evaluator_wrapper_inline.h"

////////////////////////////////////////////////////////////////////////////
//	Module 		: property_evaluator_script.cpp
//	Created 	: 12.03.2004
//  Modified 	: 12.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Property evaluator script export
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"

#include "script/script_property_evaluator_wrapper.h"
#include "object/script_game_object.h"
#include "creature/property_evaluator_const.h"
#include "creature/property_evaluator.h"

void CScriptPropertyEvaluatorExport::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CScriptPropertyEvaluator, no_bases, default_holder,
            CScriptPropertyEvaluatorWrapper
        >("property_evaluator")
            .def_readonly("object", &CScriptPropertyEvaluator::m_object, no_dependency())
            .def_readonly("storage", &CScriptPropertyEvaluator::m_storage)
            .def(constructor<>())
            .def(constructor<CScriptGameObject*>())
            .def(constructor<CScriptGameObject*, pcstr>())
            .def("setup", &CScriptPropertyEvaluator::setup, &CScriptPropertyEvaluatorWrapper::setup_static)
            .def("evaluate", &CScriptPropertyEvaluator::evaluate,
                &CScriptPropertyEvaluatorWrapper::evaluate_static),

        class_<CPropertyEvaluatorConst<CScriptGameObject>, CScriptPropertyEvaluator>("property_evaluator_const")
            .def(constructor<CPropertyEvaluatorConst<CScriptGameObject>::_value_type>())
    ];
}

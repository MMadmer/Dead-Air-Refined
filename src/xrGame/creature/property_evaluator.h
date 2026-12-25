////////////////////////////////////////////////////////////////////////////
//	Module 		: property_evaluator.h
//	Created 	: 12.03.2004
//  Modified 	: 12.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Property evaluator
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "base/property_storage.h"
// (What a list of the scripts' evaluators is, is known wherever such an evaluator is.)
#include "creature/script_evaluator_list.h"

class CScriptGameObject;
namespace luabind
{
struct wrap_base;
}

template <typename _object_type>
class CPropertyEvaluator
{
public:
    using _condition_type = GraphEngineSpace::_solver_condition_type;
    using _value_type = GraphEngineSpace::_solver_value_type;

public:
    _object_type* m_object;
    CPropertyStorage* m_storage;
    pcstr m_evaluator_name;

public:
    IC CPropertyEvaluator(_object_type* object = 0, LPCSTR evaluator_name = "");
    virtual ~CPropertyEvaluator();
    IC void init(_object_type* object, LPCSTR evaluator_name);
    virtual void setup(_object_type* object, CPropertyStorage* storage);
    virtual void Load(LPCSTR section);
    virtual _value_type evaluate();
    // Of an evaluator written in Lua.
    virtual const luabind::wrap_base* script_object() const { return nullptr; }
    IC const _value_type& property(const _condition_type& condition_id) const;

    virtual void save(NET_Packet& packet) {}
    virtual void load(IReader& packet) {}
};

using CScriptPropertyEvaluator = CPropertyEvaluator<CScriptGameObject>;

struct CScriptPropertyEvaluatorExport
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

#include "creature/property_evaluator_inline.h"

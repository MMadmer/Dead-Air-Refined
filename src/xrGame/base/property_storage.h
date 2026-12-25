////////////////////////////////////////////////////////////////////////////
//	Module 		: property_storage.h
//	Created 	: 29.03.2004
//  Modified 	: 29.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Property storage class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrAICore/Navigation/graph_engine_space.h"

class CPropertyStorage
{
public:
    using _condition_type = GraphEngineSpace::_solver_condition_type;
    using _value_type = GraphEngineSpace::_solver_value_type;
    using CConditionValue = GraphEngineSpace::CSolverConditionValue;
    using CConditionStorage = GraphEngineSpace::CSolverConditionStorage;

public:
    CConditionStorage m_storage;

public:
    IC void clear();
    IC void set_property(const _condition_type& condition_id, const _value_type& value);
    IC const _value_type& property(const _condition_type& condition_id) const;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

#include "base/property_storage_inline.h"

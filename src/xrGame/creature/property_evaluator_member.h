////////////////////////////////////////////////////////////////////////////
//	Module 		: property_evaluator_member.h
//	Created 	: 12.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Property evaluator member
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/property_evaluator.h"

class CPropertyStorage;

template <typename _object_type>
class CPropertyEvaluatorMember : public CPropertyEvaluator<_object_type>
{
protected:
    using inherited = CPropertyEvaluator<_object_type>;

public:
    using _condition_type = typename inherited::_condition_type;
    using _value_type = typename inherited::_value_type;

protected:
    _condition_type m_condition_id;
    _value_type m_value;
    bool m_equality;

public:
    CPropertyEvaluatorMember(CPropertyStorage* storage, _condition_type condition_id, _value_type value,
        bool equality = true, LPCSTR evaluator_name = "");
    void setup(_object_type* object, CPropertyStorage* storage) override;
    _value_type evaluate() override;
};

#include "creature/property_evaluator_member_inline.h"

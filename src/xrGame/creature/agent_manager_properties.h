////////////////////////////////////////////////////////////////////////////
//	Module 		: agent_manager_properties.h
//	Created 	: 25.05.2004
//  Modified 	: 25.05.2004
//	Author		: Dmitriy Iassenev
//	Description : Agent manager properties
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/property_evaluator_const.h"
#include "creature/property_evaluator_member.h"
#include "creature/property_evaluator.h"

class CAgentManager;

using CAgentManagerPropertyEvaluator = CPropertyEvaluator<CAgentManager>;
using CAgentManagerPropertyEvaluatorConst = CPropertyEvaluatorConst<CAgentManager>;
using CAgentManagerPropertyEvaluatorMember = CPropertyEvaluatorMember<CAgentManager>;

//////////////////////////////////////////////////////////////////////////
// CAgentManagerPropertyEvaluatorItem
//////////////////////////////////////////////////////////////////////////

class CAgentManagerPropertyEvaluatorItem : public CAgentManagerPropertyEvaluator
{
protected:
    using inherited = CAgentManagerPropertyEvaluator;

public:
    IC CAgentManagerPropertyEvaluatorItem(CAgentManager* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CAgentManagerPropertyEvaluatorEnemy
//////////////////////////////////////////////////////////////////////////

class CAgentManagerPropertyEvaluatorEnemy : public CAgentManagerPropertyEvaluator
{
protected:
    using inherited = CAgentManagerPropertyEvaluator;

public:
    IC CAgentManagerPropertyEvaluatorEnemy(CAgentManager* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CAgentManagerPropertyEvaluatorDanger
//////////////////////////////////////////////////////////////////////////

class CAgentManagerPropertyEvaluatorDanger : public CAgentManagerPropertyEvaluator
{
protected:
    using inherited = CAgentManagerPropertyEvaluator;

public:
    IC CAgentManagerPropertyEvaluatorDanger(CAgentManager* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

#include "creature/agent_manager_properties_inline.h"

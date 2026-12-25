////////////////////////////////////////////////////////////////////////////
//	Module 		: agent_manager_properties.cpp
//	Created 	: 25.05.2004
//  Modified 	: 25.05.2004
//	Author		: Dmitriy Iassenev
//	Description : Agent manager properties
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/agent_manager_properties.h"
#include "creature/agent_manager.h"
#include "creature/agent_member_manager.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/memory_manager.h"
#include "item/item_manager.h"
#include "creature/enemy_manager.h"
#include "creature/danger_manager.h"
#include "creature/CustomMonster.h"
#include "creature/member_order.h"
#include "base/object_manager.h"

//////////////////////////////////////////////////////////////////////////
// CAgentManagerPropertyEvaluatorGlobal
//////////////////////////////////////////////////////////////////////////

CAgentManagerPropertyEvaluatorItem::_value_type CAgentManagerPropertyEvaluatorItem::evaluate()
{
    CAgentMemberManager::iterator I = m_object->member().members().begin();
    CAgentMemberManager::iterator E = m_object->member().members().end();
    for (; I != E; ++I)
    {
        VERIFY(*I);
        if ((*I)->object().memory().item().selected())
            return (true);
    }
    return (false);
}

//////////////////////////////////////////////////////////////////////////
// CAgentManagerPropertyEvaluatorEnemy
//////////////////////////////////////////////////////////////////////////

CAgentManagerPropertyEvaluatorEnemy::_value_type CAgentManagerPropertyEvaluatorEnemy::evaluate()
{
    CAgentMemberManager::iterator I = m_object->member().combat_members().begin();
    CAgentMemberManager::iterator E = m_object->member().combat_members().end();
    for (; I != E; ++I)
    {
        VERIFY(*I);
        if ((*I)->object().memory().enemy().selected())
            return (true);
    }
    return (false);
}

//////////////////////////////////////////////////////////////////////////
// CAgentManagerPropertyEvaluatorDanger
//////////////////////////////////////////////////////////////////////////

CAgentManagerPropertyEvaluatorDanger::_value_type CAgentManagerPropertyEvaluatorDanger::evaluate()
{
    CAgentMemberManager::iterator I = m_object->member().members().begin();
    CAgentMemberManager::iterator E = m_object->member().members().end();
    for (; I != E; ++I)
    {
        VERIFY(*I);
        if ((*I)->object().memory().danger().selected())
            return (true);
    }
    return (false);
}

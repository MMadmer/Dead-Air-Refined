////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_stalker_impl.h
//	Created 	: 25.02.2003
//  Modified 	: 25.02.2003
//	Author		: Dmitriy Iassenev
//	Description : AI Behaviour for monster "Stalker" (inline functions implementation)
////////////////////////////////////////////////////////////////////////////

#pragma once
#include "object/Level.h"
#include "object/seniority_hierarchy_holder.h"
#include "object/team_hierarchy_holder.h"
#include "object/squad_hierarchy_holder.h"
#include "object/group_hierarchy_holder.h"
#include "creature/agent_manager.h"
#include "object/Entity.h"

IC CAgentManager& CAI_Stalker::agent_manager() const
{
    return (Level().seniority_holder().team(g_Team()).squad(g_Squad()).group(g_Group()).agent_manager());
}

IC Fvector CAI_Stalker::weapon_shot_effector_direction(const Fvector& current) const
{
    return current;
}

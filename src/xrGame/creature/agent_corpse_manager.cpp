////////////////////////////////////////////////////////////////////////////
//	Module 		: agent_corpse_manager.cpp
//	Created 	: 24.05.2004
//  Modified 	: 14.01.2005
//	Author		: Dmitriy Iassenev
//	Description : Agent corpse manager
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/agent_corpse_manager.h"
#include "creature/member_order.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/memory_manager.h"
#include "object/visual_memory_manager.h"
#include "creature/agent_manager.h"
#include "creature/agent_member_manager.h"
#include "creature/CustomMonster.h"
#include "object/GameObject.h"
#include "creature/member_corpse.h"
#include "xrEngine/ObjectRef.h"

struct CRemoveMemberCorpsesPredicate
{
    IC bool operator()(CMemberCorpse& corpse) const { return (!!corpse.reactor()); }
};

CMemberCorpse::CMemberCorpse(CAI_Stalker* corpse, CAI_Stalker* reactor, u32 time)
    : m_corpse(corpse), m_reactor(reactor), m_time(time)
{
}

void CAgentCorpseManager::register_corpse(CAI_Stalker* corpse)
{
    VERIFY2(std::find(m_corpses.begin(), m_corpses.end(), corpse) == m_corpses.end(),
        "Cannot register corpse more than a time!");
    m_corpses.push_back(CMemberCorpse(corpse, nullptr, Device.dwTimeGlobal));
}

bool CAgentCorpseManager::process_corpse(CMemberOrder& member)
{
    float min_dist_sqr = flt_max;
    CMemberCorpse* best_corpse = nullptr;
    xr_vector<CMemberCorpse>::iterator I = m_corpses.begin();
    xr_vector<CMemberCorpse>::iterator E = m_corpses.end();
    for (; I != E; ++I)
    {
        if (!member.object().memory().visual().visible_now((*I).corpse()))
            continue;

        float dist_sqr = (*I).corpse()->Position().distance_to_sqr(member.object().Position());
        if (dist_sqr < min_dist_sqr)
        {
            if ((*I).reactor() &&
                ((*I).reactor()->Position().distance_to_sqr((*I).corpse()->Position()) <= min_dist_sqr))
                continue;
            min_dist_sqr = dist_sqr;
            best_corpse = &*I;
        }
    }

    if (!best_corpse)
        return (false);

    best_corpse->reactor(&member.object());
    return (true);
}

void CAgentCorpseManager::react_on_member_death()
{
    for (;;)
    {
        bool changed = false;
        CAgentMemberManager::MEMBER_STORAGE::iterator I = object().member().combat_members().begin();
        CAgentMemberManager::MEMBER_STORAGE::iterator E = object().member().combat_members().end();
        for (; I != E; ++I)
            if (!(*I)->member_death_reaction().m_processing)
                changed = process_corpse(**I);

        if (!changed)
            break;
    }

    {
        MEMBER_CORPSES::iterator I = m_corpses.begin();
        MEMBER_CORPSES::iterator E = m_corpses.end();
        for (; I != E; ++I)
        {
            if (!(*I).reactor())
                continue;

            CMemberOrder::CMemberDeathReaction& reaction =
                object().member().member((*I).reactor()).member_death_reaction();
            reaction.m_member = (*I).corpse();
            reaction.m_time = (*I).time();
            reaction.m_processing = true;
        }

        m_corpses.erase(
            std::remove_if(m_corpses.begin(), m_corpses.end(), CRemoveMemberCorpsesPredicate()), m_corpses.end());
    }
}

void CAgentCorpseManager::update()
{
    std::erase_if(m_corpses, [](const CMemberCorpse& corpse) { return corpse.lost(); });
}

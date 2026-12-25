////////////////////////////////////////////////////////////////////////////
//	Module 		: agent_explosive_manager.cpp
//	Created 	: 24.05.2004
//  Modified 	: 14.01.2005
//	Author		: Dmitriy Iassenev
//	Description : Agent explosive manager
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/agent_explosive_manager.h"
#include "creature/agent_manager.h"
#include "creature/agent_location_manager.h"
#include "creature/agent_member_manager.h"
#include "item/Grenade.h"
#include "item/Explosive.h"
#include "creature/member_order.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/memory_manager.h"
#include "object/visual_memory_manager.h"
#include "creature/danger_object_location.h"
#include "creature/da_ai_tactics.h"
#include "creature/CustomMonster.h"
#include "creature/danger_explosive.h"
#include "object/GameObject.h"
#include "base/memory_space.h"
#include "item/Missile.h"
#include "xrEngine/ObjectRef.h"

const float GRENADE_RADIUS = 10.f;
const u32 AFTER_GRENADE_DESTROYED_INTERVAL = 1000;

struct CRemoveExplosivesPredicate
{
    IC bool operator()(CDangerExplosive& explosive) const { return (!!explosive.m_reactor); }
};

void CAgentExplosiveManager::register_explosive(const CExplosive* explosive, const CGameObject* game_object)
{
    {
        xr_vector<CDangerExplosive>::iterator I = std::find(m_explosives.begin(), m_explosives.end(), explosive);
        if (I != m_explosives.end())
            return;
    }
    {
        TO_BE_DESTROYED::iterator I =
            std::find(m_explosives_to_remove.begin(), m_explosives_to_remove.end(), handle_of(game_object));
        if (I != m_explosives_to_remove.end())
            return;
    }

    m_explosives_to_remove.push_back(handle_of(game_object));
    m_explosives.push_back(CDangerExplosive(explosive, game_object, nullptr, Device.dwTimeGlobal));

    u32 interval = AFTER_GRENADE_DESTROYED_INTERVAL;
    const CMissile* missile = smart_cast<const CMissile*>(explosive);
    if (missile && (missile->destroy_time() > Device.dwTimeGlobal))
        interval = missile->destroy_time() - Device.dwTimeGlobal + AFTER_GRENADE_DESTROYED_INTERVAL;

    // H12: the grenade's danger area is known only to the members who saw the grenade or were warned of it; they add
    // their own bits (their item memory, a delivered warning), so the registration itself marks nobody.
    using mask_type = MemorySpace::squad_mask_type;
    const mask_type mask = DaAi::Tactics::grenade_danger_own_only() ? mask_type(0) : mask_type(-1);
    object().location().add(
        xr_new<CDangerObjectLocation>(game_object, Device.dwTimeGlobal, interval, GRENADE_RADIUS, mask));
}

bool CAgentExplosiveManager::process_explosive(CMemberOrder& member)
{
    float min_dist_sqr = flt_max;
    CDangerExplosive* best_grenade = nullptr;
    xr_vector<CDangerExplosive>::iterator I = m_explosives.begin();
    xr_vector<CDangerExplosive>::iterator E = m_explosives.end();
    for (; I != E; ++I)
    {
        if (!member.object().memory().visual().visible_now((*I).m_game_object))
            continue;

        float dist_sqr = (*I).m_game_object->Position().distance_to_sqr(member.object().Position());
        if (dist_sqr < min_dist_sqr)
        {
            if ((*I).m_reactor &&
                ((*I).m_reactor->Position().distance_to_sqr((*I).m_game_object->Position()) <= min_dist_sqr))
                continue;
            min_dist_sqr = dist_sqr;
            best_grenade = &*I;
        }
    }

    if (!best_grenade)
        return (false);

    best_grenade->m_reactor = &member.object();
    return (true);
}

void CAgentExplosiveManager::react_on_explosives()
{
    for (;;)
    {
        bool changed = false;
        CAgentMemberManager::iterator I = object().member().combat_members().begin();
        CAgentMemberManager::iterator E = object().member().combat_members().end();
        for (; I != E; ++I)
            if (!(*I)->grenade_reaction().m_processing)
                changed = process_explosive(**I);

        if (!changed)
            break;
    }

    {
        EXPLOSIVES::iterator I = m_explosives.begin();
        EXPLOSIVES::iterator E = m_explosives.end();
        for (; I != E; ++I)
        {
            if (!(*I).m_reactor)
                continue;

            CMemberOrder::CGrenadeReaction& reaction = object().member().member((*I).m_reactor).grenade_reaction();
            reaction.m_grenade = (*I).m_grenade;
            reaction.m_game_object = (*I).m_game_object;
            const CGrenade* grenade = smart_cast<const CGrenade*>((*I).m_grenade.get());
            reaction.m_thrower = grenade ? g_objects.find(grenade->CurrentParentID()) : nullptr;
            reaction.m_time = (*I).m_time;
            reaction.m_processing = true;
        }

        m_explosives.erase(
            std::remove_if(m_explosives.begin(), m_explosives.end(), CRemoveExplosivesPredicate()), m_explosives.end());
    }
}

void CAgentExplosiveManager::update()
{
    erase_lost(m_explosives, &CDangerExplosive::m_game_object);
    std::erase_if(m_explosives_to_remove, [](const ObjectHandle explosive) { return !g_objects.holds(explosive); });
}

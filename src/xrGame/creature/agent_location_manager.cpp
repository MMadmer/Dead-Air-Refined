////////////////////////////////////////////////////////////////////////////
//	Module 		: agent_location_manager.cpp
//	Created 	: 24.05.2004
//  Modified 	: 14.01.2005
//	Author		: Dmitriy Iassenev
//	Description : Agent location manager
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/agent_location_manager.h"
#include "creature/agent_manager.h"
#include "creature/agent_member_manager.h"
#include "creature/agent_enemy_manager.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/cover_point.h"
#include "creature/da_ai_tactics.h"
#include "creature/danger_location.h"
#include "object/GameObject.h"
#include "creature/member_enemy.h"
#include "creature/member_order.h"
#include "base/memory_space.h"
#include "xrEngine/ObjectRef.h"

struct CRemoveOldDangerCover
{
    using MEMBER_STORAGE = CAgentMemberManager::MEMBER_STORAGE;

    CAgentMemberManager* m_members;

    IC CRemoveOldDangerCover(CAgentMemberManager* members)
    {
        VERIFY(members);
        m_members = members;
    }

    IC bool operator()(const CAgentLocationManager::CDangerLocationPtr& location) const
    {
        if (!location->useful())
        {
            MEMBER_STORAGE::iterator I = m_members->members().begin();
            MEMBER_STORAGE::iterator E = m_members->members().end();
            for (; I != E; ++I)
            {
                if (!location->mask().test(m_members->mask(&(*I)->object())))
                    continue;

                (*I)->object().on_danger_location_remove(*location);
            }
        }

        return (!location->useful());
    }
};

struct CDangerLocationPredicate
{
    Fvector m_position;

    IC CDangerLocationPredicate(const Fvector& position) { m_position = position; }
    IC bool operator()(const CAgentLocationManager::CDangerLocationPtr& location) const
    {
        return (!location->lost() && *location == m_position);
    }
};

IC CAgentLocationManager::CDangerLocationPtr CAgentLocationManager::location(const Fvector& position)
{
    LOCATIONS::iterator I =
        std::find_if(m_danger_locations.begin(), m_danger_locations.end(), CDangerLocationPredicate(position));
    if (I != m_danger_locations.end())
        return (*I);
    return (nullptr);
}

bool CAgentLocationManager::suitable(CAI_Stalker* object, const CCoverPoint* location, bool use_enemy_info) const
{
    CAgentMemberManager::const_iterator I = this->object().member().members().begin();
    CAgentMemberManager::const_iterator E = this->object().member().members().end();
    for (; I != E; ++I)
    {
        if ((*I)->object().ID() == object->ID())
            continue;

        if (!(*I)->cover())
        {
            if (this->object().member().registered_in_combat(&(*I)->object()))
                continue;

            if ((*I)->object().Position().distance_to_sqr(location->position()) <= _sqr(g_squad_rules->covers_apart_m))
                return (false);

            continue;
        }

        // check if member cover is too close
        if ((*I)->cover()->m_position.distance_to_sqr(location->position()) <= _sqr(g_squad_rules->covers_apart_m))
            // so member cover is too close
            //			if ((*I)->object().Position().distance_to_sqr(location->position()) <=
            // object->Position().distance_to_sqr(location->position()))
            // check if member to its cover is more close than we to our cover
            if ((*I)->object().Position().distance_to_sqr((*I)->cover()->m_position) <=
                object->Position().distance_to_sqr(location->position()) + g_squad_rules->cover_claim_sqr_m)
                return (false);
    }

    if (use_enemy_info)
    {
        CAgentEnemyManager::ENEMIES::const_iterator I = this->object().enemy().enemies().begin();
        CAgentEnemyManager::ENEMIES::const_iterator E = this->object().enemy().enemies().end();
        for (; I != E; ++I)
        {
            if ((*I).m_object.lost())
                continue;
            // F2: a stalker keeps its cover away from the enemies it knows of, at their believed positions.
            Fvector enemy_position = (*I).m_enemy_position;
            if (bool known{}; DaAi::Tactics::cover_enemy_position(*object, (*I).m_object, known, enemy_position) &&
                !known)
                continue;
            if (enemy_position.distance_to_sqr(location->position()) < _sqr(g_squad_rules->enemy_apart_m))
                return (false);
        }
    }

    return (true);
}

void CAgentLocationManager::make_suitable(CAI_Stalker* object, const CCoverPoint* location) const
{
    this->object().member().member(object).cover(location);

    if (!location)
        return;

    CAgentMemberManager::const_iterator I = this->object().member().members().begin();
    CAgentMemberManager::const_iterator E = this->object().member().members().end();
    for (; I != E; ++I)
    {
        if ((*I)->object().ID() == object->ID())
            continue;

        if (!(*I)->cover())
            continue;

        // check if member cover is too close
        if ((*I)->cover()->m_position.distance_to_sqr(location->position()) <= _sqr(g_squad_rules->covers_apart_m))
        {
            //			Msg						("%6d : object [%s] disabled cover for object
            //[%s]",Device.dwFrame,*object->cName(),*(*I)->object().cName());
            (*I)->object().on_cover_blocked((*I)->cover());
            (*I)->cover(nullptr);
        }
    }
}

void CAgentLocationManager::add(CDangerLocationPtr location)
{
    using MEMBER_STORAGE = CAgentMemberManager::MEMBER_STORAGE;
    MEMBER_STORAGE::iterator I = object().member().members().begin();
    MEMBER_STORAGE::iterator E = object().member().members().end();
    for (; I != E; ++I)
    {
        if (!location->mask().test(object().member().mask(&(*I)->object())))
            continue;

        (*I)->object().on_danger_location_add(*location);
    }

    CDangerLocationPtr danger = this->location(location->position());
    if (!danger)
    {
        m_danger_locations.push_back(location);
        return;
    }

    danger->m_level_time = location->m_level_time;
    // Members told of the danger later join its mask (H12).
    danger->m_mask.assign(danger->m_mask.get() | location->m_mask.get());

    if (danger->m_interval < location->m_interval)
        danger->m_interval = location->m_interval;

    if (danger->m_radius < location->m_radius)
        danger->m_radius = location->m_radius;
}

void CAgentLocationManager::remove_old_danger_covers()
{
    m_danger_locations.erase(
        std::remove_if(m_danger_locations.begin(), m_danger_locations.end(), CRemoveOldDangerCover(&object().member())),
        m_danger_locations.end());
}

float CAgentLocationManager::danger(const CCoverPoint* cover, CAI_Stalker* member) const
{
    float result = 1;
    squad_mask_type mask = object().member().mask(member);
    LOCATIONS::const_iterator I = m_danger_locations.begin();
    LOCATIONS::const_iterator E = m_danger_locations.end();
    for (; I != E; ++I)
    {
        if ((*I)->lost() || Device.dwTimeGlobal > (*I)->m_level_time + (*I)->m_interval)
            continue;

        if (!(*I)->mask().test(mask))
            continue;

        float distance = 1.f + (*I)->position().distance_to(cover->position());
        if (distance > (*I)->m_radius)
            continue;

        result *= float(Device.dwTimeGlobal - (*I)->m_level_time) / float((*I)->m_interval);
    }

    return (result);
}

void CAgentLocationManager::update()
{
    std::erase_if(m_danger_locations, [](const CDangerLocationPtr& location) { return location->lost(); });
    remove_old_danger_covers();
}

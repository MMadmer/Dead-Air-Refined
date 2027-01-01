////////////////////////////////////////////////////////////////////////////
//	Module 		: agent_manager.h
//	Created 	: 24.05.2004
//  Modified 	: 24.05.2004
//	Author		: Dmitriy Iassenev
//	Description : Agent manager
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrCore/Tuning.h"

class CAgentCorpseManager;
class CAgentEnemyManager;
class CAgentExplosiveManager;
class CAgentLocationManager;
class CAgentMemberManager;
class CAgentMemoryManager;
class CAgentManagerPlanner;

// How the people of one squad keep clear of each other, of their enemies and of a grenade.
struct SquadRules
{
    u32 update_ms;
    float covers_apart_m, cover_claim_sqr_m, enemy_apart_m;
    float throw_from_people_m, throw_from_covers_m;
    float grenade_danger_m;
    u32 grenade_danger_after_ms;
    u32 detour_one_of;

    void Read(const Tuning::Section& in)
    {
        in(update_ms, "update_ms");
        in(covers_apart_m, "covers_apart_m");
        in(cover_claim_sqr_m, "cover_claim_sqr_m");
        in(throw_from_people_m, "throw_from_people_m");
        in(throw_from_covers_m, "throw_from_covers_m");
        in(grenade_danger_m, "grenade_danger_m");
        in(grenade_danger_after_ms, "grenade_danger_after_ms");
        in(detour_one_of, "detour_one_of", 1);
        // The choice of a cover keeps the same distance.
        in.beside("engine_stalker_cover_weapons")(enemy_apart_m, "nearest");
    }
};
extern const Tuning::Table<SquadRules> g_squad_rules;

class CAgentManager
{

private:
    CAgentCorpseManager* m_corpse;
    CAgentEnemyManager* m_enemy;
    CAgentExplosiveManager* m_explosive;
    CAgentLocationManager* m_location;
    CAgentMemberManager* m_member;
    CAgentMemoryManager* m_memory;
    CAgentManagerPlanner* m_brain;

private:
    u32 m_last_update_time;

private:
    void init_scheduler();
    void init_components();
    void remove_components();
    void update_impl();

public:
    CAgentManager();
    // final class, no virtual destructor needed
    ~CAgentManager();
    void update();
    shared_str cName() const;

public:
    IC CAgentCorpseManager& corpse() const;
    IC CAgentEnemyManager& enemy() const;
    IC CAgentExplosiveManager& explosive() const;
    IC CAgentLocationManager& location() const;
    IC CAgentMemberManager& member() const;
    IC CAgentMemoryManager& memory() const;
    IC CAgentManagerPlanner& brain() const;
};

#include "creature/agent_manager_inline.h"

////////////////////////////////////////////////////////////////////////////
//	Module 		: agent_enemy_manager.h
//	Created 	: 24.05.2004
//  Modified 	: 14.01.2005
//	Author		: Dmitriy Iassenev
//	Description : Agent enemy manager
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/member_enemy.h"
#include "base/memory_space.h"
#include "xrEngine/ObjectRef.h"
#include "base/alife_space.h"

class CAgentManager;
class CMemberOrder;
class CEntityAlive;
class CAI_Stalker;

class CAgentEnemyManager
{
public:
    using ENEMIES = xr_vector<CMemberEnemy>;
    using squad_mask_type = MemorySpace::squad_mask_type;
    // Who finishes him, and whether it is done.
    using WOUNDED = std::pair<ObjectHandle, bool>;
    using WOUNDED_ENEMY = std::pair<ObjectRef<const CEntityAlive>, WOUNDED>;
    using WOUNDED_ENEMIES = xr_vector<WOUNDED_ENEMY>;

private:
    CAgentManager* m_object;
    ENEMIES m_enemies;
    WOUNDED_ENEMIES m_wounded;
    WOUNDED_ENEMIES m_previous_wounded; // what assign_wounded starts from
    bool m_only_wounded_left;
    bool m_is_any_wounded;

protected:
    template <typename T>
    IC void setup_mask(xr_vector<T>& objects, CMemberEnemy& enemy, const squad_mask_type& non_combat_members);
    IC void setup_mask(CMemberEnemy& enemy, const squad_mask_type& non_combat_members);
    void fill_enemies();
    void compute_enemy_danger();
    void assign_enemies();
    void permutate_enemies();
    void assign_wounded();
    void assign_enemy_masks();
    float evaluate(const CEntityAlive* object0, const CEntityAlive* object1) const;
    void exchange_enemies(CMemberOrder& member0, CMemberOrder& member1);
    void forget_lost();
    IC CAgentManager& object() const;

public:
    IC CAgentEnemyManager(CAgentManager* object);
    void update();
    void distribute_enemies();
    // As the last distribution left them: the reference to one who is gone since is empty until the next update.
    const ENEMIES& enemies() const { return m_enemies; }
    // More than one of them is there still.
    bool several_enemies() const;

private:
    void wounded_processor(const CEntityAlive* object, ObjectHandle processor);

public:
    ALife::_OBJECT_ID wounded_processor(const CEntityAlive* object);
    void wounded_processed(const CEntityAlive* object, bool value);
    bool wounded_processed(const CEntityAlive* object) const;
    bool assigned_wounded(const CEntityAlive* wounded, const CAI_Stalker* member);
    bool useful_enemy(const CEntityAlive* enemy, const CAI_Stalker* member) const;
};

#include "creature/agent_enemy_manager_inline.h"

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "creature/ai/monsters/ai_monster_squad.h"

class CEntity;

// The packs: one for every team, squad and group that has had a member. An empty one waits for who comes next.
class CMonsterSquadManager
{
    struct Entry
    {
        u32 key; // the team, the squad and the group, a byte each
        xr_unique_ptr<CMonsterSquad> squad;
    };
    xr_vector<Entry> m_squads; // by the key

public:
    void register_member(CEntity* entity);
    // From whatever squad it is in.
    void remove_member(const CEntity* entity);

    // Null when its team, squad and group have never had a member.
    CMonsterSquad* get_squad(const CEntity* entity) const;

    // Once in a think of a member: the leader gives its orders.
    void update(const CEntity* entity);
};

CMonsterSquadManager& monster_squad();
extern CMonsterSquadManager* g_monster_squad;

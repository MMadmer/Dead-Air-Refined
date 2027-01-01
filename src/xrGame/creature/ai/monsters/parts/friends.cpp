// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/friends.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "item/InventoryOwner.h"
#include "base/factions.h"
#include "object/character_info.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "xrCore/Tuning.h"

namespace
{
struct MonsterFriends
{
    shared_str sections;
    void Read(const Tuning::Section& in)
    {
        in(sections, "sections");
    }
};
const Tuning::Table<MonsterFriends> g_monster_friends{"engine_monster_friends"};

xr_vector<shared_str> names_of(pcstr section, pcstr line, pcstr otherwise)
{
    const pcstr list = pSettings->read_if_exists<pcstr>(section, line, otherwise);
    xr_vector<shared_str> names;
    if (!list)
        return names;
    const int count = _GetItemCount(list);
    for (int i = 0; i < count; ++i)
    {
        string128 name;
        _GetItem(list, i, name);
        if (*name)
            names.emplace_back(name);
    }
    return names;
}
} // namespace

void Friends::load(pcstr section)
{
    m_communities = names_of(section, "Friend_Community_Overrides", nullptr);
    m_sections = names_of(section, "friend_sections", g_monster_friends->sections.c_str());
}

bool Friends::is_friend(const CEntityAlive& other) const
{
    if (std::ranges::find(m_sections, other.cNameSect()) != m_sections.end())
        return true;
    if (smart_cast<const CBaseMonster*>(&other))
        return false;
    const CInventoryOwner* const person = smart_cast<const CInventoryOwner*>(&other);
    return person && std::ranges::find(m_communities, person->CharacterInfo().Community().id()) != m_communities.end();
}

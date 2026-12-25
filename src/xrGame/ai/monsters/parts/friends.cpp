// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "ai/monsters/parts/friends.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "InventoryOwner.h"
#include "factions.h"
#include "xrServerEntities/character_info.h"
#include "entity_alive.h"
#include "GameObject.h"

namespace
{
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
    m_sections = names_of(section, "friend_sections", "stalker_zombied");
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

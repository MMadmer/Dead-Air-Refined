// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "object/Entity.h"
#include "creature/ai/monsters/ai_monster_squad.h"

namespace
{
u32 key_of(const CEntity& entity)
{
    return u32(u8(entity.g_Team())) << 16 | u32(u8(entity.g_Squad())) << 8 | u8(entity.g_Group());
}
} // namespace

CMonsterSquadManager* g_monster_squad = nullptr;

CMonsterSquadManager& monster_squad()
{
    if (!g_monster_squad)
        g_monster_squad = xr_new<CMonsterSquadManager>();
    return *g_monster_squad;
}

void CMonsterSquadManager::register_member(CEntity* entity)
{
    const u32 key = key_of(*entity);
    auto place = std::ranges::lower_bound(m_squads, key, {}, &Entry::key);
    if (place == m_squads.end() || place->key != key)
        place = m_squads.insert(place, Entry{key, xr_make_unique<CMonsterSquad>()});
    place->squad->RegisterMember(entity);
}

void CMonsterSquadManager::remove_member(const CEntity* entity)
{
    for (const Entry& entry : m_squads)
        entry.squad->RemoveMember(entity);
}

CMonsterSquad* CMonsterSquadManager::get_squad(const CEntity* entity) const
{
    const u32 key = key_of(*entity);
    const auto found = std::ranges::lower_bound(m_squads, key, {}, &Entry::key);
    return found == m_squads.end() || found->key != key ? nullptr : found->squad.get();
}

void CMonsterSquadManager::update(const CEntity* entity)
{
    CMonsterSquad* const squad = get_squad(entity);
    if (squad && squad->SquadActive() && squad->GetLeader() == entity)
        squad->UpdateSquadCommands();
}

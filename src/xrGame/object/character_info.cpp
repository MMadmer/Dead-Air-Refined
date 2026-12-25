// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/character_info.h"

#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "base/character_definitions.h"

void CCharacterInfo::Init(CSE_ALifeTraderAbstract* person)
{
    // Before the rest of the person is read: whoever has no character yet gets one here.
    m_character = &character_of(person->specific_character());
    m_profile = person->character_profile();
    m_icon = person->icon();

    // Persons of old saves do not say all of it.
    const auto known = [](int value, int none, int usual) { return value == none ? usual : value; };
    SetCommunity(known(person->m_community_index, NO_COMMUNITY_INDEX, m_character->community));
    SetRank(known(person->m_rank, NO_RANK, m_character->rank));
    SetReputation(known(person->m_reputation, NO_REPUTATION, m_character->reputation));
    if (!m_start_dialog.size())
        m_start_dialog = m_character->start_dialog;
}

void CCharacterInfo::load(IReader& stream) { stream.r_stringZ(m_start_dialog); }
void CCharacterInfo::save(NET_Packet& stream) const { stream.w_stringZ(m_start_dialog); }

shared_str CCharacterInfo::Bio() const { return StringTable().translate(Character().bio); }

void CCharacterInfo::SetCommunity(CHARACTER_COMMUNITY_INDEX community)
{
    m_community.set(community);
    m_sympathy = factions().sympathy(community);
}

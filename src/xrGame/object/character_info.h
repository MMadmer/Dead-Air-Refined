// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "base/character_definitions.h"
#include "base/factions.h"
#include "base/character_info_defs.h"

class CSE_ALifeTraderAbstract;
class NET_Packet;

// Who a person of the world is at the moment: his character, and what has changed of it since he was made.
class CCharacterInfo
{
public:
    void Init(CSE_ALifeTraderAbstract* person);
    void load(IReader& stream);
    void save(NET_Packet& stream) const;

    const shared_str& Profile() const { return m_profile; }
    const CharacterDefinition& Character() const
    {
        VERIFY(m_character);
        return *m_character;
    }
    shared_str Bio() const;

    const shared_str& IconName() const { return m_icon; }
    void SetIcon(const shared_str& icon) { m_icon = icon; }

    // What he begins with when the actor comes to talk.
    const shared_str& StartDialog() const { return m_start_dialog; }

    const CHARACTER_COMMUNITY& Community() const { return m_community; }
    const CHARACTER_RANK& Rank() const { return m_rank; }
    const CHARACTER_REPUTATION& Reputation() const { return m_reputation; }
    // The record of the person owns these three and gives them here (CInventoryOwner::LearnOf); of a beast, whose record has
    // none, the community stands here alone.
    void SetCommunity(CHARACTER_COMMUNITY_INDEX community);
    void SetRank(CHARACTER_RANK_VALUE rank) { m_rank.set(rank); }
    void SetReputation(CHARACTER_REPUTATION_VALUE reputation) { m_reputation.set(reputation); }

    // How much he takes the troubles of his community to heart, 0 to 1.
    float Sympathy() const { return m_sympathy; }
    void SetSympathy(float sympathy) { m_sympathy = sympathy; }

private:
    const CharacterDefinition* m_character{};
    shared_str m_profile;
    shared_str m_icon;
    shared_str m_start_dialog;
    CHARACTER_COMMUNITY m_community;
    CHARACTER_RANK m_rank;
    CHARACTER_REPUTATION m_reputation;
    float m_sympathy{};
};

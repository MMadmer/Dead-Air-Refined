// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "base/alife_space.h"
#include "base/character_info_defs.h"

class CEntityAlive;
class CInventoryOwner;
class CSE_ALifeTraderAbstract;

// Who is whose friend and enemy: what people are to each other by who they are (factions.h) and by what has happened between
// them (relations.h), and what a deed changes in it (relation_rules.h).
struct RELATION_REGISTRY
{
    // What an attitude depends on: the id and the places of the community, the rank and the reputation in their lists.
    struct Person
    {
        Person(u16 id, int community, int rank, int reputation) : id(id), community(community), rank(rank), reputation(reputation) {}
        Person(const CInventoryOwner* owner);
        Person(CSE_ALifeTraderAbstract* trader);

        u16 id;
        int community, rank, reputation;
    };

    // Everything together: below 0 for an enemy, above it for a friend.
    static CHARACTER_GOODWILL GetAttitude(const Person& from, const Person& to);
    static ALife::ERelationType GetRelationType(const Person& from, const Person& to);
    // What an attitude makes of its person, whomever it is of: the one border between enemies, others and friends.
    static ALife::ERelationType TypeOf(CHARACTER_GOODWILL attitude);
    // Gives the person the goodwill of such a relation; who the two are still counts.
    static void SetRelationType(const Person& from, const Person& to, ALife::ERelationType relation);

    // What a person thinks of another one for what has happened.
    static CHARACTER_GOODWILL GetGoodwill(u16 from, u16 to);
    static void SetGoodwill(u16 from, u16 to, CHARACTER_GOODWILL goodwill);
    static void ChangeGoodwill(u16 from, u16 to, CHARACTER_GOODWILL delta);
    // Makes the goodwill and what the communities add to it this much together, past the limits too.
    static void ForceSetGoodwill(u16 from, u16 to, CHARACTER_GOODWILL goodwill);

    // What a community thinks of a person.
    static CHARACTER_GOODWILL GetCommunityGoodwill(CHARACTER_COMMUNITY_INDEX from, u16 to);
    static void SetCommunityGoodwill(CHARACTER_COMMUNITY_INDEX from, u16 to, CHARACTER_GOODWILL goodwill);
    static void ChangeCommunityGoodwill(CHARACTER_COMMUNITY_INDEX from, u16 to, CHARACTER_GOODWILL delta);

    // What a community thinks of a community.
    static CHARACTER_GOODWILL GetCommunityRelation(CHARACTER_COMMUNITY_INDEX from, CHARACTER_COMMUNITY_INDEX to);
    static void SetCommunityRelation(CHARACTER_COMMUNITY_INDEX from, CHARACTER_COMMUNITY_INDEX to, CHARACTER_GOODWILL goodwill);

    // Bits of CAI_Stalker::m_actor_relation_flags, which scripts read.
    enum ERelationAction
    {
        KILL = 0x00,
        ATTACK = 0x01,
        FIGHT_HELP_HUMAN = 0x02, // against a person
        FIGHT_HELP_MONSTER = 0x04,
        SOS_HELP = 0x08,
    };
    static void Action(CEntityAlive* from, CEntityAlive* to, ERelationAction action);
    // One has hit the other: whoever attacks him next helps the one who was hit.
    static void FightRegister(u16 attacker, u16 defender);

    // The mark on the map of a person of such a relation.
    static const shared_str& GetSpotName(ALife::ERelationType relation);
    // And of a dead one, whatever the relation was.
    static const shared_str& GetDeadSpotName();

    // As the config says, with nothing that has happened since.
    static void Reset();
    // What the people of a community think of others for what has happened, and others of them.
    static void ForgetPeople(CHARACTER_COMMUNITY_INDEX community);

    // The fights of a game whose objects go, and the relations of a level without the simulation.
    static void ForgetLevel();
};

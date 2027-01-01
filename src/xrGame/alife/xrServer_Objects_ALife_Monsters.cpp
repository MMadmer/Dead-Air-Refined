////////////////////////////////////////////////////////////////////////////
//  Module      : xrServer_Objects_ALife.h
//  Created     : 19.09.2002
//  Modified    : 04.06.2003
//  Author      : Oles Shyshkovtsov, Alexander Maksimchuk, Victor Reutskiy and Dmitriy Iassenev
//  Description : Server objects monsters for ALife simulator
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "Common/object_broker.h"
#include "alife/alife_human_brain.h"

#include "base/ai_space.h"
#include "base/character_definitions.h"
#include "base/factions.h"

#include "alife/alife_time_manager.h"
#include "xrAICore/Navigation/game_graph.h"
#include "alife/alife_group_registry.h"
#include "alife/alife_simulator.h"
#include "alife/alife_registry_container.h"
#include "alife/alife_online_offline_group_brain.h"
#include "alife/alife_object_registry.h"
#include "base/date_time.h"
#include "base/alife_abstract_registry.h"
#include "alife/alife_simulator_base.h"
#include "alife/alife_smart_terrain_task.h"
#include "base/definitions.h"
#include "alife/IPlayedLevel.h"
#include "alife/alife_monster_brain.h"
#include "alife/life_facts.h"
#include "alife/xrServer_Object_Base.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\new_objects.ltx
struct NewCreature
{
    float accuracy, intelligence, morale, retreats_at;
    shared_str profile;

    void Read(const Tuning::Section& in)
    {
        in(accuracy, "accuracy");
        in(intelligence, "intelligence");
        in(morale, "morale");
        in(retreats_at, "retreats_at");
        in(profile, "profile");
    }
};
const Tuning::Table<NewCreature> g_new_creature{"engine_new_creature"};

struct NewAnomaly
{
    float reach;
    u16 artefacts;

    void Read(const Tuning::Section& in)
    {
        in(reach, "reach");
        in(artefacts, "artefacts");
    }
};
const Tuning::Table<NewAnomaly> g_new_anomaly{"engine_new_anomaly"};

struct NewBeast
{
    float eye_angle, eye_range, health, speed_least, speed_most, attack_speed, pursues, home, hit_power,
        hit_distance, hit_angle;
    u16 hit_interval;

    void Read(const Tuning::Section& in)
    {
        in(eye_angle, "eye_angle");
        in(eye_range, "eye_range");
        in(health, "health");
        in(speed_least, "speed_least");
        in(speed_most, "speed_most");
        in(attack_speed, "attack_speed");
        in(pursues, "pursues");
        in(home, "home");
        in(hit_power, "hit_power");
        in(hit_interval, "hit_interval");
        in(hit_distance, "hit_distance");
        in(hit_angle, "hit_angle");
    }
};
const Tuning::Table<NewBeast> g_new_small_beast{"engine_new_small_beast"}, g_new_dead_man{"engine_new_dead_man"};

struct NewBeastMorale
{
    float hits, after_success, after_death, after_fear, restored, usual;
    u16 restored_every;
    Fvector2 within;

    void Read(const Tuning::Section& in)
    {
        in(hits, "hits");
        in(after_success, "after_success");
        in(after_death, "after_death");
        in(after_fear, "after_fear");
        in(restored, "restored");
        in(restored_every, "restored_every");
        in(within, "within", -1000000, 1000000);
        in(usual, "usual");
    }
};
const Tuning::Table<NewBeastMorale> g_new_small_beast_morale{"engine_new_small_beast_morale"};

// configs\engine\character_choice.ltx
struct CharacterChoice
{
    s32 near_enough;
    shared_str loners;

    void Read(const Tuning::Section& in)
    {
        in(near_enough, "near_enough", 1);
        in(loners, "loners");
    }
};
const Tuning::Table<CharacterChoice> g_character_choice{"engine_character_choice"};
} // namespace

void setup_location_types_section(GameGraph::TERRAIN_VECTOR& m_vertex_types, CInifile const* ini, LPCSTR section)
{
    VERIFY3(ini->section_exist(section), "cannot open section", section);
    GameGraph::STerrainPlace terrain_mask;
    terrain_mask.tMask.resize(GameGraph::LOCATION_TYPE_COUNT);

    CInifile::Sect& sect = ini->r_section(section);
    auto I = sect.Data.cbegin();
    auto E = sect.Data.cend();
    for (; I != E; ++I)
    {
        pcstr S = I->first.c_str();
        string16 I2;
        u32 N = _GetItemCount(S);

        if (N != GameGraph::LOCATION_TYPE_COUNT)
            continue;

        for (u32 j = 0; j < GameGraph::LOCATION_TYPE_COUNT; ++j)
            terrain_mask.tMask[j] = GameGraph::_LOCATION_ID(atoi(_GetItem(S, j, I2)));

        m_vertex_types.push_back(terrain_mask);
    }

    if (!m_vertex_types.empty())
        return;

    for (u32 j = 0; j < GameGraph::LOCATION_TYPE_COUNT; ++j)
        terrain_mask.tMask[j] = 255;

    m_vertex_types.push_back(terrain_mask);
}

void setup_location_types_line(GameGraph::TERRAIN_VECTOR& m_vertex_types, LPCSTR string)
{
    string16 I;
    GameGraph::STerrainPlace terrain_mask;
    terrain_mask.tMask.resize(GameGraph::LOCATION_TYPE_COUNT);

    u32 N = _GetItemCount(string) / GameGraph::LOCATION_TYPE_COUNT * GameGraph::LOCATION_TYPE_COUNT;

    if (!N)
    {
        for (u32 j = 0; j < GameGraph::LOCATION_TYPE_COUNT; ++j)
            terrain_mask.tMask[j] = 255;
        m_vertex_types.push_back(terrain_mask);
        return;
    }

    m_vertex_types.reserve(32);

    for (u32 i = 0; i < N;)
    {
        for (u32 j = 0; j < GameGraph::LOCATION_TYPE_COUNT; ++j, ++i)
            terrain_mask.tMask[j] = GameGraph::_LOCATION_ID(atoi(_GetItem(string, i, I)));
        m_vertex_types.push_back(terrain_mask);
    }
}

void setup_location_types(GameGraph::TERRAIN_VECTOR& m_vertex_types, CInifile const* ini, LPCSTR string)
{
    m_vertex_types.clear();
    if (ini->section_exist(string) && ini->line_count(string))
        setup_location_types_section(m_vertex_types, ini, string);
    else
        setup_location_types_line(m_vertex_types, string);
}

//////////////////////////////////////////////////////////////////////////

using namespace ALife;

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeTraderAbstract
////////////////////////////////////////////////////////////////////////////
CSE_ALifeTraderAbstract::CSE_ALifeTraderAbstract(LPCSTR caSection)
{
    m_dwMoney = 0;
    if (pSettings->line_exist(caSection, "money"))
        m_dwMoney = pSettings->r_u32(caSection, "money");
    m_fMaxItemMass = pSettings->r_float(caSection, "max_item_mass");

    m_sCharacterProfile = READ_IF_EXISTS(pSettings, r_string, caSection, "character_profile",
        g_new_creature->profile.c_str());

    m_community_index = NO_COMMUNITY_INDEX;
    m_rank = NO_RANK;
    m_reputation = NO_REPUTATION;
    m_deadbody_can_take = true;
    m_deadbody_closed = false;

    m_trader_flags.zero();
    m_trader_flags.set(eTraderFlagInfiniteAmmo, false);
}

CSE_Abstract* CSE_ALifeTraderAbstract::init()
{
    base()->m_ini_string = (xr_string(base()->m_ini_string.c_str()) + "\r\n[game_info]\r\n").c_str();

    return (base());
}

CSE_ALifeTraderAbstract::~CSE_ALifeTraderAbstract() {}
void CSE_ALifeTraderAbstract::STATE_Write(NET_Packet& tNetPacket)
{
    tNetPacket.w_u32(m_dwMoney);

    tNetPacket.w_stringZ(m_SpecificCharacter);
    tNetPacket.w_u32(m_trader_flags.get());
    //  tNetPacket.w_s32            (m_iCharacterProfile);
    tNetPacket.w_stringZ(m_sCharacterProfile);

    tNetPacket.w_s32(m_community_index);
    tNetPacket.w_s32(m_rank);
    tNetPacket.w_s32(m_reputation);
    save_data(m_character_name, tNetPacket);

    tNetPacket.w_u8((m_deadbody_can_take) ? 1 : 0);
    tNetPacket.w_u8((m_deadbody_closed) ? 1 : 0);
}

void CSE_ALifeTraderAbstract::STATE_Read(NET_Packet& tNetPacket, u16)
{
    // A script may put a packet over somebody who is there already.
    const bool is_known = m_rank != NO_RANK && m_community_index != NO_COMMUNITY_INDEX;
    const u32 had = m_dwMoney;
    const CHARACTER_RANK_VALUE was = m_rank;
    const CHARACTER_COMMUNITY_INDEX of = m_community_index;

    u16 m_wVersion = base()->m_wVersion;
    if (m_wVersion > 19)
    {
        if (m_wVersion < 108)
        {
            R_ASSERT(!tNetPacket.r_u32());
        }

        if (m_wVersion < 36)
        {
            xr_vector<u16> temp;
            load_data(temp, tNetPacket);
        }

        if (m_wVersion > 62)
            tNetPacket.r_u32(m_dwMoney);

        if ((m_wVersion > 75) && (m_wVersion < 98))
        {
            int tmp;
            tNetPacket.r_s32(tmp);
            m_SpecificCharacter = character_definitions().id_at(tmp);
        }
        else if (m_wVersion >= 98)
        {
            tNetPacket.r_stringZ(m_SpecificCharacter);
        }

        if (m_wVersion > 77)
            m_trader_flags.assign(tNetPacket.r_u32());

        if ((m_wVersion > 81) && (m_wVersion < 96))
        {
            int tmp;
            tNetPacket.r_s32(tmp);
            m_sCharacterProfile = profile_definitions().id_at(tmp);
            VERIFY(xr_strlen(m_sCharacterProfile));
        }
        else if (m_wVersion > 95)
            tNetPacket.r_stringZ(m_sCharacterProfile);

        if (m_wVersion > 85)
            tNetPacket.r_s32(m_community_index);
        if (m_wVersion > 86)
        {
            tNetPacket.r_s32(m_rank);
            tNetPacket.r_s32(m_reputation);
        }

        if (m_wVersion > 104)
        {
            load_data(m_character_name, tNetPacket);
        }
    }

    specific_character();

    if (m_wVersion > 124)
    {
        u8 temp;
        tNetPacket.r_u8(temp);
        m_deadbody_can_take = (temp == 1);
        tNetPacket.r_u8(temp);
        m_deadbody_closed = (temp == 1);
    }

    if (!is_known)
        return;
    LifeFacts::Paid(object_id(), had, m_dwMoney);
    LifeFacts::Ranked(object_id(), was, m_rank);
    if (m_community_index != of)
        LifeFacts::Joined(object_id(), m_community_index);
    if (IPlayedLevel* const level = played_level())
        level->TellPerson(*this, m_community_index != of);
}

namespace
{
// A name by chance out of the first and last names of a set.
xr_string random_name(pcstr set)
{
    string_path section;
    strconcat(sizeof(section), section, "stalker_names_", set);
    const auto pick = [set, &section](pcstr kind, pcstr count) {
        const u32 number = ::Random.randI(pSettings->r_u32(section, count));
        return StringTable().translate((xr_string(kind) + set + "_" + std::to_string(number).c_str()).c_str());
    };
    xr_string name = pick("name_", "name_cnt").c_str();
    name += " ";
    name += pick("lname_", "last_name_cnt").c_str();
    return name;
}

bool is_character_taken(const shared_str& character)
{
    return ai().get_alife() && ai().alife().registry<CSpecificCharacterRegistry>().object(character, true);
}

// How well a default character suits a class that no character has: 2 when the class names his community, 1 for a loner.
int default_fit(const CharacterDefinition& character, const shared_str& kind)
{
    const shared_str community = factions().communities.name(character.community);
    if (kind.size() && community.size() && strstr(kind.c_str(), community.c_str()))
        return 2;
    return community == g_character_choice->loners ? 1 : 0;
}

// Somebody of the profile's class nobody is yet, near its rank and reputation; else a default one of the class; else, for
// a class whose characters a mod took out, the default one that suits best.
shared_str choose_character(const ProfileDefinition& profile)
{
    const s32 near_enough = g_character_choice->near_enough;
    const auto suits = [near_enough](int wanted, int value) {
        return wanted == NO_RANK || _abs(value - wanted) < near_enough;
    };

    xr_vector<const CharacterDefinition*> suitable, defaults;
    for (const CharacterDefinition& character : character_definitions())
    {
        if (character.no_random || (profile.kind.size() && character.kind != profile.kind))
            continue;
        if (character.team_default)
            defaults.push_back(&character);
        if (suits(profile.rank, character.rank) && suits(profile.reputation, character.reputation) &&
            !is_character_taken(character.id))
            suitable.push_back(&character);
    }

    if (suitable.empty() && defaults.empty())
    {
        int best = 0;
        for (const CharacterDefinition& character : character_definitions())
        {
            const int fit = character.team_default ? default_fit(character, profile.kind) : -1;
            if (fit > best)
                defaults.clear();
            if (fit >= best)
                defaults.push_back(&character);
            best = std::max(best, fit);
        }
        Msg("! [character] profile [%s]: no character is of class [%s], a default one is taken", profile.id.c_str(),
            profile.kind.size() ? profile.kind.c_str() : "");
    }

    const auto& chosen = suitable.empty() ? defaults : suitable;
    return chosen.empty() ? shared_str() : ::Random.pick(chosen)->id;
}
} // namespace

shared_str CSE_ALifeTraderAbstract::specific_character()
{
    if (m_SpecificCharacter.size())
        return m_SpecificCharacter;

    shared_str character;
    if (const ProfileDefinition* profile = profile_definitions().find(m_sCharacterProfile))
        character = profile->character.size() ? profile->character : choose_character(*profile);
    else
        Msg("! There is no character profile [%s]", m_sCharacterProfile.c_str());

    set_specific_character(character.size() ? character : character_of(character).id);
    return m_SpecificCharacter;
}

void CSE_ALifeTraderAbstract::set_specific_character(shared_str id)
{
    R_ASSERT(id.size());
    if (ai().get_alife())
    {
        auto& taken = ai().alife().registry<CSpecificCharacterRegistry>();
        if (m_SpecificCharacter.size())
            taken.remove(m_SpecificCharacter, true);
        int mark = 1;
        taken.add(id, mark, true);
    }
    m_SpecificCharacter = id;

    const CharacterDefinition& character = character_of(id);
    if (character.visual.size())
    {
        CSE_Visual* visual = smart_cast<CSE_Visual*>(base());
        VERIFY(visual);
        visual->set_visual(character.visual.c_str());
    }

    if (NO_COMMUNITY_INDEX == m_community_index)
    {
        m_community_index = character.community;
        if (CSE_ALifeCreatureAbstract* creature = smart_cast<CSE_ALifeCreatureAbstract*>(base()))
            creature->s_team = u8(factions().communities.number(character.community));
    }
    if (NO_RANK == m_rank)
        m_rank = character.rank;
    if (NO_REPUTATION == m_reputation)
        m_reputation = character.reputation;

    CSE_ALifeMonsterAbstract* monster = smart_cast<CSE_ALifeMonsterAbstract*>(base());
    if (monster && character.terrain.size())
        setup_location_types_section(monster->m_tpaTerrain, pSettings, character.terrain.c_str());

    m_icon_name = character.icon;

    constexpr pcstr by_chance = "GENERATE_NAME_";
    m_character_name = StringTable().translate(character.name).c_str();
    if (strstr(m_character_name.c_str(), by_chance))
        m_character_name = random_name(m_character_name.c_str() + xr_strlen(by_chance));

    if (character.min_money && character.max_money)
    {
        m_dwMoney = character.min_money;
        if (character.min_money != character.max_money)
            m_dwMoney += ::Random.randI(character.max_money - character.min_money);
    }
}

const shared_str& CSE_ALifeTraderAbstract::icon()
{
    // a save does not hold it
    const shared_str character = specific_character();
    if (!m_icon_name.size())
        m_icon_name = character_of(character).icon;
    return m_icon_name;
}

void CSE_ALifeTraderAbstract::set_character_profile(shared_str new_profile) { m_sCharacterProfile = new_profile; }
shared_str CSE_ALifeTraderAbstract::character_profile() { return m_sCharacterProfile; }

//для работы с relation system
u16 CSE_ALifeTraderAbstract::object_id() const { return base()->ID; }
CHARACTER_COMMUNITY_INDEX CSE_ALifeTraderAbstract::Community() const { return m_community_index; }
LPCSTR CSE_ALifeTraderAbstract::CommunityName() const { return factions().communities.name(m_community_index).c_str(); }
CHARACTER_RANK_VALUE CSE_ALifeTraderAbstract::Rank()
{
    specific_character();
    return m_rank;
}

void CSE_ALifeTraderAbstract::SetRank(CHARACTER_RANK_VALUE val)
{
    specific_character();
    LifeFacts::Ranked(object_id(), m_rank, val);
    m_rank = val;
    if (IPlayedLevel* const level = played_level())
        level->TellPerson(*this, false);
}

void CSE_ALifeTraderAbstract::SetReputation(const CHARACTER_REPUTATION_VALUE reputation)
{
    specific_character();
    m_reputation = reputation;
    if (IPlayedLevel* const level = played_level())
        level->TellPerson(*this, false);
}

void CSE_ALifeTraderAbstract::SetCommunity(const CHARACTER_COMMUNITY_INDEX community)
{
    if (community != m_community_index)
        LifeFacts::Joined(object_id(), community);
    m_community_index = community;
    if (IPlayedLevel* const level = played_level())
        level->TellPerson(*this, true);
}

void CSE_ALifeTraderAbstract::SetMoney(const u32 money)
{
    LifeFacts::Paid(object_id(), m_dwMoney, money);
    m_dwMoney = money;
}

CHARACTER_REPUTATION_VALUE CSE_ALifeTraderAbstract::Reputation()
{
    specific_character();
    return m_reputation;
}

void CSE_ALifeTraderAbstract::UPDATE_Write(NET_Packet&) {}

void CSE_ALifeTraderAbstract::UPDATE_Read(NET_Packet&) {}

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeTrader
////////////////////////////////////////////////////////////////////////////

CSE_ALifeTrader::CSE_ALifeTrader(LPCSTR caSection)
    : CSE_ALifeDynamicObjectVisual(caSection), CSE_ALifeTraderAbstract(caSection)
{
    if (pSettings->section_exist(caSection) && pSettings->line_exist(caSection, "visual"))
        set_visual(pSettings->r_string(caSection, "visual"));
}

CSE_ALifeTrader::~CSE_ALifeTrader() {}

CSE_Abstract* CSE_ALifeTrader::init()
{
    inherited1::init();
    inherited2::init();
    return (base());
}

CSE_Abstract* CSE_ALifeTrader::base() { return (inherited1::base()); }
const CSE_Abstract* CSE_ALifeTrader::base() const { return (inherited1::base()); }
void CSE_ALifeTrader::STATE_Write(NET_Packet& tNetPacket)
{
    inherited1::STATE_Write(tNetPacket);
    inherited2::STATE_Write(tNetPacket);
}

void CSE_ALifeTrader::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited1::STATE_Read(tNetPacket, size);
    inherited2::STATE_Read(tNetPacket, size);
    if ((m_wVersion > 35) && (m_wVersion < 118))
        tNetPacket.r_u32();

    if ((m_wVersion > 29) && (m_wVersion < 118))
    {
        u32 l_dwCount = tNetPacket.r_u32();
        shared_str temp;
        for (int i = 0; i < (int)l_dwCount; ++i)
        {
            tNetPacket.r_stringZ(temp);
            tNetPacket.r_u32();
            for (int i2 = 0, n = tNetPacket.r_u32(); i2 < n; ++i2)
            {
                tNetPacket.r_stringZ(temp);
                tNetPacket.r_u32();
                tNetPacket.r_u32();
            }
        }
    }

    if ((m_wVersion > 30) && (m_wVersion < 118))
    {
        u32 count = tNetPacket.r_u32();
        shared_str temp;
        for (u32 i = 0; i < count; ++i)
        {
            tNetPacket.r_stringZ(temp);
            tNetPacket.r_u32();
            tNetPacket.r_float();
            tNetPacket.r_float();
        }
    }
}

void CSE_ALifeTrader::UPDATE_Write(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Write(tNetPacket);
    inherited2::UPDATE_Write(tNetPacket);
};

void CSE_ALifeTrader::UPDATE_Read(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Read(tNetPacket);
    inherited2::UPDATE_Read(tNetPacket);
};

bool CSE_ALifeTrader::interactive() const /* noexcept */ { return false; }

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeCustomZone
////////////////////////////////////////////////////////////////////////////
CSE_ALifeCustomZone::CSE_ALifeCustomZone(LPCSTR caSection) : CSE_ALifeSpaceRestrictor(caSection)
{
    m_owner_id = u32(-1);
    m_maxPower = pSettings->read_if_exists<float>(caSection, "min_start_power", 1.0f);
    if (pSettings->line_exist(caSection, "hit_type"))
        m_tHitType = ALife::g_tfString2HitType(pSettings->r_string(caSection, "hit_type"));
    else
        m_tHitType = ALife::eHitTypeMax;
    m_enabled_time = 0;
    m_disabled_time = 0;
    m_start_time_shift = 0;
}

CSE_ALifeCustomZone::~CSE_ALifeCustomZone() {}
void CSE_ALifeCustomZone::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited::STATE_Read(tNetPacket, size);

    tNetPacket.r_float(m_maxPower);

    if (m_wVersion < 113)
    {
        tNetPacket.r_float();
        tNetPacket.r_u32();
    }

    if ((m_wVersion > 66) && (m_wVersion < 118))
    {
        tNetPacket.r_u32();
    }

    if (m_wVersion > 102)
        tNetPacket.r_u32(m_owner_id);

    if (m_wVersion > 105)
    {
        tNetPacket.r_u32(m_enabled_time);
        tNetPacket.r_u32(m_disabled_time);
    }
    if (m_wVersion > 106)
    {
        tNetPacket.r_u32(m_start_time_shift);
    }
}

void CSE_ALifeCustomZone::STATE_Write(NET_Packet& tNetPacket)
{
    inherited::STATE_Write(tNetPacket);
    tNetPacket.w_float(m_maxPower);
    tNetPacket.w_u32(m_owner_id);
    tNetPacket.w_u32(m_enabled_time);
    tNetPacket.w_u32(m_disabled_time);
    tNetPacket.w_u32(m_start_time_shift);
}

void CSE_ALifeCustomZone::UPDATE_Read(NET_Packet& tNetPacket) { inherited::UPDATE_Read(tNetPacket); }
void CSE_ALifeCustomZone::UPDATE_Write(NET_Packet& tNetPacket) { inherited::UPDATE_Write(tNetPacket); }

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeAnomalousZone
////////////////////////////////////////////////////////////////////////////
CSE_ALifeAnomalousZone::CSE_ALifeAnomalousZone(LPCSTR caSection) : CSE_ALifeCustomZone(caSection)
{
    m_offline_interactive_radius = g_new_anomaly->reach;
    m_artefact_spawn_count = g_new_anomaly->artefacts;
    m_spawn_flags.set(flSpawnDestroyOnSpawn, true);
}

CSE_Abstract* CSE_ALifeAnomalousZone::init()
{
    inherited::init();
    return (base());
}

CSE_Abstract* CSE_ALifeAnomalousZone::base() { return (inherited::base()); }
const CSE_Abstract* CSE_ALifeAnomalousZone::base() const { return (inherited::base()); }
CSE_ALifeAnomalousZone::~CSE_ALifeAnomalousZone() {}
u32 CSE_ALifeAnomalousZone::ef_anomaly_type() const { return (pSettings->r_u32(name(), "ef_anomaly_type")); }
u32 CSE_ALifeAnomalousZone::ef_weapon_type() const { return (pSettings->r_u32(name(), "ef_weapon_type")); }
u32 CSE_ALifeAnomalousZone::ef_creature_type() const { return (inherited::ef_weapon_type()); }
void CSE_ALifeAnomalousZone::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited::STATE_Read(tNetPacket, size);

    if (m_wVersion > 21)
    {
        tNetPacket.r_float(m_offline_interactive_radius);
        if (m_wVersion < 113)
        {
            tNetPacket.r_float();

            shared_str temp;
            for (u16 i = 0, n = tNetPacket.r_u16(); i < n; ++i)
            {
                tNetPacket.r_stringZ(temp);

                if (m_wVersion > 26)
                    tNetPacket.r_float();
                else
                    tNetPacket.r_u32();
            }
        }
    }

    if (m_wVersion > 25)
    {
        tNetPacket.r_u16(m_artefact_spawn_count);
        tNetPacket.r_u32(m_artefact_position_offset);
    }

    if ((m_wVersion < 67) && (m_wVersion > 27))
    {
        tNetPacket.r_u32();
    }

    if ((m_wVersion > 38) && (m_wVersion < 113))
        tNetPacket.r_float();

    if ((m_wVersion > 78) && (m_wVersion < 113))
    {
        tNetPacket.r_float();
        tNetPacket.r_float();
        tNetPacket.r_float();
    }
    if (m_wVersion == 102)
    { // fuck
        u32 dummy;
        tNetPacket.r_u32(dummy);
    }
}

void CSE_ALifeAnomalousZone::STATE_Write(NET_Packet& tNetPacket)
{
    inherited::STATE_Write(tNetPacket);
    tNetPacket.w_float(m_offline_interactive_radius);
    tNetPacket.w_u16(m_artefact_spawn_count);
    tNetPacket.w_u32(m_artefact_position_offset);
}

void CSE_ALifeAnomalousZone::UPDATE_Read(NET_Packet& tNetPacket) { inherited::UPDATE_Read(tNetPacket); }
void CSE_ALifeAnomalousZone::UPDATE_Write(NET_Packet& tNetPacket) { inherited::UPDATE_Write(tNetPacket); }

//////////////////////////////////////////////////////////////////////////
// SE_ALifeTorridZone
//////////////////////////////////////////////////////////////////////////
CSE_ALifeTorridZone::CSE_ALifeTorridZone(LPCSTR caSection) : CSE_ALifeCustomZone(caSection), CSE_Motion() {}
CSE_ALifeTorridZone::~CSE_ALifeTorridZone() {}
CSE_Motion* CSE_ALifeTorridZone::motion() { return (this); }
void CSE_ALifeTorridZone::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited1::STATE_Read(tNetPacket, size);
    CSE_Motion::motion_read(tNetPacket);
}

void CSE_ALifeTorridZone::STATE_Write(NET_Packet& tNetPacket)
{
    inherited1::STATE_Write(tNetPacket);
    CSE_Motion::motion_write(tNetPacket);
}

void CSE_ALifeTorridZone::UPDATE_Read(NET_Packet& tNetPacket) { inherited1::UPDATE_Read(tNetPacket); }
void CSE_ALifeTorridZone::UPDATE_Write(NET_Packet& tNetPacket) { inherited1::UPDATE_Write(tNetPacket); }

//////////////////////////////////////////////////////////////////////////
// CSE_ALifeZoneVisual
//////////////////////////////////////////////////////////////////////////
CSE_ALifeZoneVisual::CSE_ALifeZoneVisual(LPCSTR caSection) : CSE_ALifeAnomalousZone(caSection), CSE_Visual(caSection)
{
    if (pSettings->line_exist(caSection, "visual"))
        set_visual(pSettings->r_string(caSection, "visual"));
}

CSE_ALifeZoneVisual::~CSE_ALifeZoneVisual() {}
CSE_Visual* CSE_ALifeZoneVisual::visual() { return static_cast<CSE_Visual*>(this); }
void CSE_ALifeZoneVisual::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited1::STATE_Read(tNetPacket, size);
    visual_read(tNetPacket, m_wVersion);
    tNetPacket.r_stringZ(startup_animation);
    tNetPacket.r_stringZ(attack_animation);
}

void CSE_ALifeZoneVisual::STATE_Write(NET_Packet& tNetPacket)
{
    inherited1::STATE_Write(tNetPacket);
    visual_write(tNetPacket);
    tNetPacket.w_stringZ(startup_animation);
    tNetPacket.w_stringZ(attack_animation);
}

void CSE_ALifeZoneVisual::UPDATE_Read(NET_Packet& tNetPacket) { inherited1::UPDATE_Read(tNetPacket); }
void CSE_ALifeZoneVisual::UPDATE_Write(NET_Packet& tNetPacket) { inherited1::UPDATE_Write(tNetPacket); }
//-------------------------------------------------------------------------
////////////////////////////////////////////////////////////////////////////
// CSE_ALifeCreatureAbstract
////////////////////////////////////////////////////////////////////////////
CSE_ALifeCreatureAbstract::CSE_ALifeCreatureAbstract(LPCSTR caSection) : CSE_ALifeDynamicObjectVisual(caSection)
{
    s_team = s_squad = s_group = 0;
    o_model = 0.f;
    o_torso.pitch = 0.f;
    o_torso.yaw = 0.f;
    o_torso.roll = 0.f;
    fHealth = 1;
    m_bDeathIsProcessed = false;
    m_fAccuracy = g_new_creature->accuracy;
    m_fIntelligence = g_new_creature->intelligence;
    m_fMorale = g_new_creature->morale;
    m_ef_creature_type = pSettings->r_u32(caSection, "ef_creature_type");
    m_ef_weapon_type = READ_IF_EXISTS(pSettings, r_u32, caSection, "ef_weapon_type", u32(-1));
    m_ef_detector_type = READ_IF_EXISTS(pSettings, r_u32, caSection, "ef_detector_type", u32(-1));
    m_killer_id = ALife::_OBJECT_ID(-1);
    m_game_death_time = 0;
}

CSE_ALifeCreatureAbstract::~CSE_ALifeCreatureAbstract() {}

u32 CSE_ALifeCreatureAbstract::ef_creature_type() const { return (m_ef_creature_type); }
u32 CSE_ALifeCreatureAbstract::ef_weapon_type() const
{
    VERIFY(m_ef_weapon_type != u32(-1));
    return (m_ef_weapon_type);
}

u32 CSE_ALifeCreatureAbstract::ef_detector_type() const
{
    VERIFY(m_ef_detector_type != u32(-1));
    return (m_ef_detector_type);
}

void CSE_ALifeCreatureAbstract::on_death(CSE_Abstract*)
{
    m_game_death_time = ai().get_alife() ? alife().time_manager().game_time() : played_level()->GetGameTime();
    fHealth = -1.f;
}

void CSE_ALifeCreatureAbstract::STATE_Write(NET_Packet& tNetPacket)
{
    inherited::STATE_Write(tNetPacket);
    tNetPacket.w_u8(s_team);
    tNetPacket.w_u8(s_squad);
    tNetPacket.w_u8(s_group);
    tNetPacket.w_float(fHealth);
    save_data(m_dynamic_out_restrictions, tNetPacket);
    save_data(m_dynamic_in_restrictions, tNetPacket);
    tNetPacket.w_u16(get_killer_id());
    tNetPacket.w_u64(m_game_death_time);
}

void CSE_ALifeCreatureAbstract::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited::STATE_Read(tNetPacket, size);
    tNetPacket.r_u8(s_team);
    tNetPacket.r_u8(s_squad);
    tNetPacket.r_u8(s_group);
    if (m_wVersion > 18)
        tNetPacket.r_float(fHealth);

    if (m_wVersion < 115)
        fHealth /= 100.0f;

    if (m_wVersion < 32)
        visual_read(tNetPacket, m_wVersion);
    o_model = o_torso.yaw;

    if (m_wVersion > 87)
    {
        load_data(m_dynamic_out_restrictions, tNetPacket);
        load_data(m_dynamic_in_restrictions, tNetPacket);
    }
    if (m_wVersion > 94)
        set_killer_id(tNetPacket.r_u16());

    o_torso.pitch = o_Angle.x;
    o_torso.yaw = o_Angle.y;

    if (m_wVersion > 115)
        tNetPacket.r_u64(m_game_death_time);
}

void CSE_ALifeCreatureAbstract::UPDATE_Write(NET_Packet& tNetPacket)
{
    inherited::UPDATE_Write(tNetPacket);

    tNetPacket.w_float(fHealth);

    tNetPacket.w_u32(timestamp);
    tNetPacket.w_u8(flags);
    tNetPacket.w_vec3(o_Position);
    tNetPacket.w_float /*w_angle8*/ (o_model);
    tNetPacket.w_float /*w_angle8*/ (o_torso.yaw);
    tNetPacket.w_float /*w_angle8*/ (o_torso.pitch);
    tNetPacket.w_float /*w_angle8*/ (o_torso.roll);
    tNetPacket.w_u8(s_team);
    tNetPacket.w_u8(s_squad);
    tNetPacket.w_u8(s_group);
};

void CSE_ALifeCreatureAbstract::UPDATE_Read(NET_Packet& tNetPacket)
{
    inherited::UPDATE_Read(tNetPacket);

    tNetPacket.r_float(fHealth);

    tNetPacket.r_u32(timestamp);
    tNetPacket.r_u8(flags);
    tNetPacket.r_vec3(o_Position);
    tNetPacket.r_float /*r_angle8*/ (o_model);
    tNetPacket.r_float /*r_angle8*/ (o_torso.yaw);
    tNetPacket.r_float /*r_angle8*/ (o_torso.pitch);
    tNetPacket.r_float /*r_angle8*/ (o_torso.roll);

    tNetPacket.r_u8(s_team);
    tNetPacket.r_u8(s_squad);
    tNetPacket.r_u8(s_group);
};

u8 CSE_ALifeCreatureAbstract::g_team() { return s_team; }
u8 CSE_ALifeCreatureAbstract::g_squad() { return s_squad; }
u8 CSE_ALifeCreatureAbstract::g_group() { return s_group; }

bool CSE_ALifeCreatureAbstract::used_ai_locations() const /* noexcept */ { return true; }
bool CSE_ALifeCreatureAbstract::can_switch_online() const /* noexcept */ { return inherited::can_switch_online(); }
bool CSE_ALifeCreatureAbstract::can_switch_offline() const /* noexcept */
{
    return (inherited::can_switch_offline() && (get_health() > 0.f));
}

void CSE_ALifeCreatureAbstract::set_health(float const health_value)
{
    VERIFY(!((get_killer_id() != u16(-1)) && (health_value > 0.f)));
    fHealth = health_value;
}

void CSE_ALifeCreatureAbstract::set_killer_id(ALife::_OBJECT_ID const killer_id) { m_killer_id = killer_id; }
////////////////////////////////////////////////////////////////////////////
// CSE_ALifeMonsterAbstract
////////////////////////////////////////////////////////////////////////////
CSE_ALifeMonsterAbstract::CSE_ALifeMonsterAbstract(LPCSTR caSection)
    : CSE_ALifeCreatureAbstract(caSection), CSE_ALifeSchedulable(caSection)
{
    m_group_id = 0xffff;

    m_tNextGraphID = m_tGraphID;
    m_tPrevGraphID = m_tGraphID;
    m_fCurSpeed = 0.0f;
    m_fDistanceFromPoint = 0.0f;
    m_fDistanceToPoint = 0.0f;
    m_fGoingSpeed = pSettings->r_float(caSection, "going_speed");
    m_fCurrentLevelGoingSpeed =
        READ_IF_EXISTS(pSettings, r_float, caSection, "current_level_going_speed", m_fGoingSpeed);

    setup_location_types(m_tpaTerrain, pSettings, pSettings->r_string(caSection, "terrain"));

    m_fMaxHealthValue = pSettings->r_float(caSection, "MaxHealthValue");
    if (pSettings->line_exist(caSection, "hit_power"))
    {
        m_fHitPower = pSettings->r_float(caSection, "hit_power");
        m_tHitType = ALife::g_tfString2HitType(pSettings->r_string(caSection, "hit_type"));
    }
    else
    {
        m_fHitPower = 0;
        m_tHitType = ALife::eHitTypeMax;
    }

    {
        string64 S;
        m_fpImmunityFactors.resize(ALife::eHitTypeMax);
        svector<float, ALife::eHitTypeMax>::iterator B = m_fpImmunityFactors.begin(), I = B;
        svector<float, ALife::eHitTypeMax>::iterator E = m_fpImmunityFactors.end();

        LPCSTR imm_section = caSection;
        if (pSettings->line_exist(caSection, "immunities_sect"))
            imm_section = pSettings->r_string(caSection, "immunities_sect");
        for (; I != E; ++I)
        {
            xr_strcpy(S, ALife::g_cafHitType2String(ALife::EHitType(I - B)));
            xr_strcat(S, "_immunity");
            *I = READ_IF_EXISTS(pSettings, r_float, imm_section, S, 1.f);
        }
    }

    if (pSettings->line_exist(caSection, "retreat_threshold"))
        m_fRetreatThreshold = pSettings->r_float(caSection, "retreat_threshold");
    else
        m_fRetreatThreshold = g_new_creature->retreats_at;

    m_fEyeRange = pSettings->r_float(caSection, "eye_range");

    m_brain = nullptr;
    m_smart_terrain_id = 0xffff;
    m_task_reached = false;

    m_rank = (pSettings->line_exist(caSection, "rank")) ? pSettings->r_s32(caSection, "rank") : 0;

    m_stay_after_death_time_interval =
        generate_time(1, 1, 1, pSettings->r_u32("monsters_common", "stay_after_death_time_interval"), 0, 0);
}

CSE_ALifeMonsterAbstract::~CSE_ALifeMonsterAbstract() { xr_delete(m_brain); }
CALifeMonsterBrain* CSE_ALifeMonsterAbstract::create_brain() { return (xr_new<CALifeMonsterBrain>(this)); }
CSE_Abstract* CSE_ALifeMonsterAbstract::init()
{
    inherited1::init();
    inherited2::init();

    if (spawn_ini().section_exist("alife") && spawn_ini().line_exist("alife", "terrain"))
        setup_location_types(m_tpaTerrain, &spawn_ini(), spawn_ini().r_string("alife", "terrain"));

    m_brain = create_brain();

    return (base());
}

CSE_Abstract* CSE_ALifeMonsterAbstract::base() { return (inherited1::base()); }
u32 CSE_ALifeMonsterAbstract::ef_creature_type() const { return (inherited1::ef_creature_type()); }
u32 CSE_ALifeMonsterAbstract::ef_weapon_type() const { return (inherited1::ef_weapon_type()); }
u32 CSE_ALifeMonsterAbstract::ef_detector_type() const { return (inherited1::ef_detector_type()); }
const CSE_Abstract* CSE_ALifeMonsterAbstract::base() const { return (inherited1::base()); }
void CSE_ALifeMonsterAbstract::STATE_Write(NET_Packet& tNetPacket)
{
    inherited1::STATE_Write(tNetPacket);
    tNetPacket.w_stringZ(m_out_space_restrictors);
    tNetPacket.w_stringZ(m_in_space_restrictors);
    tNetPacket.w_u16(m_smart_terrain_id);
    tNetPacket.w(&m_task_reached, sizeof(m_task_reached));
}

void CSE_ALifeMonsterAbstract::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited1::STATE_Read(tNetPacket, size);
    if (m_wVersion > 72)
    {
        tNetPacket.r_stringZ(m_out_space_restrictors);
        if (m_wVersion > 73)
            tNetPacket.r_stringZ(m_in_space_restrictors);
    }

    if (m_wVersion > 111)
        tNetPacket.r_u16(m_smart_terrain_id);

    if (m_wVersion > 113)
        tNetPacket.r(&m_task_reached, sizeof(m_task_reached));
}

void CSE_ALifeMonsterAbstract::UPDATE_Write(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Write(tNetPacket);

    tNetPacket.w_u16(m_tNextGraphID);
    tNetPacket.w_u16(m_tPrevGraphID);
    tNetPacket.w_float(m_fDistanceFromPoint);
    tNetPacket.w_float(m_fDistanceToPoint);
};

void CSE_ALifeMonsterAbstract::UPDATE_Read(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Read(tNetPacket);

    tNetPacket.r_u16(m_tNextGraphID);
    tNetPacket.r_u16(m_tPrevGraphID);
    tNetPacket.r_float(m_fDistanceFromPoint);
    tNetPacket.r_float(m_fDistanceToPoint);
};

bool CSE_ALifeMonsterAbstract::need_update(CSE_ALifeDynamicObject* object)
{
    return (CSE_ALifeSchedulable::need_update(object) && (get_health() > EPS_L));
}
void CSE_ALifeMonsterAbstract::kill()
{
    if (m_group_id != 0xffff)
        ai().alife().groups().object(m_group_id).unregister_member(ID);
    set_health(0.f);
}
bool CSE_ALifeMonsterAbstract::has_detector()
{
    OBJECT_IT I = this->children.begin();
    OBJECT_IT E = this->children.end();
    for (; I != E; ++I)
    {
        CSE_ALifeItemDetector* detector = smart_cast<CSE_ALifeItemDetector*>(ai().alife().objects().object(*I));
        if (detector)
            return true;
    };
    return false;
}

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeCreatureActor
////////////////////////////////////////////////////////////////////////////

CSE_ALifeCreatureActor::CSE_ALifeCreatureActor(LPCSTR caSection)
    : CSE_ALifeCreatureAbstract(caSection), CSE_ALifeTraderAbstract(caSection), CSE_PHSkeleton(caSection)
{
    if (pSettings->section_exist(caSection) && pSettings->line_exist(caSection, "visual"))
        set_visual(pSettings->r_string(caSection, "visual"));
    m_u16NumItems = 0;
    fRadiation = 0.f;
    accel.set(0.f, 0.f, 0.f);
    velocity.set(0.f, 0.f, 0.f);
    m_holderID = u16(-1);
    mstate = 0;
}

CSE_ALifeCreatureActor::~CSE_ALifeCreatureActor() {}

CSE_Abstract* CSE_ALifeCreatureActor::init()
{
    inherited1::init();
    inherited2::init();
    return (inherited1::base());
}

CSE_Abstract* CSE_ALifeCreatureActor::base() { return (inherited1::base()); }
const CSE_Abstract* CSE_ALifeCreatureActor::base() const { return (inherited1::base()); }
void CSE_ALifeCreatureActor::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    if (m_wVersion < 21)
    {
        CSE_ALifeDynamicObject::STATE_Read(tNetPacket, size);
        tNetPacket.r_u8(s_team);
        tNetPacket.r_u8(s_squad);
        tNetPacket.r_u8(s_group);
        if (m_wVersion > 18)
            set_health(tNetPacket.r_float());
        if (m_wVersion >= 3)
            visual_read(tNetPacket, m_wVersion);
    }
    else
    {
        inherited1::STATE_Read(tNetPacket, size);
        inherited2::STATE_Read(tNetPacket, size);
        if (m_wVersion < 32)
            visual_read(tNetPacket, m_wVersion);
    }
    if (m_wVersion > 91)
    {
        inherited3::STATE_Read(tNetPacket, size);
    }
    if (m_wVersion > 88)
    {
        m_holderID = tNetPacket.r_u16();
    }
};

void CSE_ALifeCreatureActor::STATE_Write(NET_Packet& tNetPacket)
{
    inherited1::STATE_Write(tNetPacket);
    inherited2::STATE_Write(tNetPacket);
    inherited3::STATE_Write(tNetPacket);
    tNetPacket.w_u16(m_holderID);
};

void CSE_ALifeCreatureActor::load(NET_Packet& tNetPacket)
{
    inherited1::load(tNetPacket);
    inherited3::load(tNetPacket);
    m_holderID = tNetPacket.r_u16();
}

BOOL CSE_ALifeCreatureActor::Net_Relevant()
{
    return TRUE; // this is a big question ;)
}

void CSE_ALifeCreatureActor::UPDATE_Read(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Read(tNetPacket);
    inherited2::UPDATE_Read(tNetPacket);
    tNetPacket.r_u16(mstate);
    tNetPacket.r_sdir(accel);
    tNetPacket.r_sdir(velocity);
    tNetPacket.r_float(fRadiation);
    tNetPacket.r_u8(weapon);
    ////////////////////////////////////////////////////
    tNetPacket.r_u16(m_u16NumItems);

    if (!m_u16NumItems)
        return;

    if (m_u16NumItems == 1)
    {
        tNetPacket.r_u8(*((u8*)&(m_AliveState.enabled)));

        tNetPacket.r_vec3(m_AliveState.angular_vel);
        tNetPacket.r_vec3(m_AliveState.linear_vel);

        tNetPacket.r_vec3(m_AliveState.force);
        tNetPacket.r_vec3(m_AliveState.torque);

        tNetPacket.r_vec3(m_AliveState.position);

        tNetPacket.r_float(m_AliveState.quaternion.x);
        tNetPacket.r_float(m_AliveState.quaternion.y);
        tNetPacket.r_float(m_AliveState.quaternion.z);
        tNetPacket.r_float(m_AliveState.quaternion.w);

        return;
    }
    ////////////// Import dead body ////////////////////
    Msg("A mi ni hera tut ne chitaem (m_u16NumItems == %d)", m_u16NumItems);
    {
        m_BoneDataSize = tNetPacket.r_u8();
        u32 BodyDataSize = 24 + m_BoneDataSize * m_u16NumItems;
        tNetPacket.r(m_DeadBodyData, BodyDataSize);
    }
};
void CSE_ALifeCreatureActor::UPDATE_Write(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Write(tNetPacket);
    inherited2::UPDATE_Write(tNetPacket);
    tNetPacket.w_u16(mstate);
    tNetPacket.w_sdir(accel);
    tNetPacket.w_sdir(velocity);
    tNetPacket.w_float(fRadiation);
    tNetPacket.w_u8(weapon);
    ////////////////////////////////////////////////////
    tNetPacket.w_u16(m_u16NumItems);
    if (!m_u16NumItems)
        return;

    if (m_u16NumItems == 1)
    {
        tNetPacket.w_u8(m_AliveState.enabled);

        tNetPacket.w_vec3(m_AliveState.angular_vel);
        tNetPacket.w_vec3(m_AliveState.linear_vel);

        tNetPacket.w_vec3(m_AliveState.force);
        tNetPacket.w_vec3(m_AliveState.torque);

        tNetPacket.w_vec3(m_AliveState.position);

        tNetPacket.w_float(m_AliveState.quaternion.x);
        tNetPacket.w_float(m_AliveState.quaternion.y);
        tNetPacket.w_float(m_AliveState.quaternion.z);
        tNetPacket.w_float(m_AliveState.quaternion.w);

        return;
    }
    ////////////// Export dead body ////////////////////
    {
        tNetPacket.w_u8(m_BoneDataSize);
        u32 BodyDataSize = 24 + m_BoneDataSize * m_u16NumItems;
        tNetPacket.w(m_DeadBodyData, BodyDataSize);
    }
}

void CSE_ALifeCreatureActor::spawn_supplies()
{
    inherited1::spawn_supplies();
    inherited2::spawn_supplies();
}

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeCreatureCrow
////////////////////////////////////////////////////////////////////////////
CSE_ALifeCreatureCrow::CSE_ALifeCreatureCrow(LPCSTR caSection) : CSE_ALifeCreatureAbstract(caSection)
{
    if (pSettings->section_exist(caSection) && pSettings->line_exist(caSection, "visual"))
        set_visual(pSettings->r_string(caSection, "visual"));
    m_flags.set(flUseSwitches, false);
    m_flags.set(flSwitchOffline, false);
}

CSE_ALifeCreatureCrow::~CSE_ALifeCreatureCrow() {}
void CSE_ALifeCreatureCrow::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    if (m_wVersion > 20)
    {
        inherited::STATE_Read(tNetPacket, size);
        if (m_wVersion < 32)
            visual_read(tNetPacket, m_wVersion);
    }
}

void CSE_ALifeCreatureCrow::STATE_Write(NET_Packet& tNetPacket) { inherited::STATE_Write(tNetPacket); }
void CSE_ALifeCreatureCrow::UPDATE_Read(NET_Packet& tNetPacket) { inherited::UPDATE_Read(tNetPacket); }
void CSE_ALifeCreatureCrow::UPDATE_Write(NET_Packet& tNetPacket) { inherited::UPDATE_Write(tNetPacket); }

bool CSE_ALifeCreatureCrow::used_ai_locations() const /* noexcept */ { return false; }
////////////////////////////////////////////////////////////////////////////
// CSE_ALifeCreaturePhantom
////////////////////////////////////////////////////////////////////////////
CSE_ALifeCreaturePhantom::CSE_ALifeCreaturePhantom(LPCSTR caSection) : CSE_ALifeCreatureAbstract(caSection)
{
    if (pSettings->section_exist(caSection) && pSettings->line_exist(caSection, "visual"))
        set_visual(pSettings->r_string(caSection, "visual"));
    m_flags.set(flUseSwitches, false);
    m_flags.set(flSwitchOffline, false);
}

CSE_ALifeCreaturePhantom::~CSE_ALifeCreaturePhantom() {}
void CSE_ALifeCreaturePhantom::STATE_Read(NET_Packet& tNetPacket, u16 size) { inherited::STATE_Read(tNetPacket, size); }
void CSE_ALifeCreaturePhantom::STATE_Write(NET_Packet& tNetPacket) { inherited::STATE_Write(tNetPacket); }
void CSE_ALifeCreaturePhantom::UPDATE_Read(NET_Packet& tNetPacket) { inherited::UPDATE_Read(tNetPacket); }
void CSE_ALifeCreaturePhantom::UPDATE_Write(NET_Packet& tNetPacket) { inherited::UPDATE_Write(tNetPacket); }

bool CSE_ALifeCreaturePhantom::used_ai_locations() const /* noexcept */ { return false; }
////////////////////////////////////////////////////////////////////////////
// CSE_ALifeMonsterRat
////////////////////////////////////////////////////////////////////////////
CSE_ALifeMonsterRat::CSE_ALifeMonsterRat(LPCSTR caSection)
    : CSE_ALifeMonsterAbstract(caSection), CSE_ALifeInventoryItem(caSection)
{
    if (pSettings->section_exist(caSection) && pSettings->line_exist(caSection, "visual"))
        set_visual(pSettings->r_string(caSection, "visual"));
    const NewBeast& fresh = *g_new_small_beast;
    // personal charactersitics
    fEyeFov = fresh.eye_angle;
    fEyeRange = fresh.eye_range;
    set_health(fresh.health);
    fMinSpeed = fresh.speed_least;
    fMaxSpeed = fresh.speed_most;
    fAttackSpeed = fresh.attack_speed;
    fMaxPursuitRadius = fresh.pursues;
    fMaxHomeRadius = fresh.home;
    // morale
    const NewBeastMorale& morale = *g_new_small_beast_morale;
    fMoraleSuccessAttackQuant = morale.after_success;
    fMoraleDeathQuant = morale.after_death;
    fMoraleFearQuant = morale.after_fear;
    fMoraleRestoreQuant = morale.restored;
    u16MoraleRestoreTimeInterval = morale.restored_every;
    fMoraleMinValue = morale.within.x;
    fMoraleMaxValue = morale.within.y;
    fMoraleNormalValue = morale.usual;
    // attack
    fHitPower = fresh.hit_power;
    u16HitInterval = fresh.hit_interval;
    fAttackDistance = fresh.hit_distance;
    fAttackAngle = fresh.hit_angle;
    fAttackSuccessProbability = morale.hits;
}

CSE_ALifeMonsterRat::~CSE_ALifeMonsterRat() {}
void CSE_ALifeMonsterRat::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited1::STATE_Read(tNetPacket, size);
    tNetPacket.r_float(fEyeFov);
    tNetPacket.r_float(fEyeRange);
    if (m_wVersion <= 5)
        set_health(tNetPacket.r_float());

    tNetPacket.r_float(fMinSpeed);
    tNetPacket.r_float(fMaxSpeed);
    tNetPacket.r_float(fAttackSpeed);
    tNetPacket.r_float(fMaxPursuitRadius);
    tNetPacket.r_float(fMaxHomeRadius);
    // morale
    tNetPacket.r_float(fMoraleSuccessAttackQuant);
    tNetPacket.r_float(fMoraleDeathQuant);
    tNetPacket.r_float(fMoraleFearQuant);
    tNetPacket.r_float(fMoraleRestoreQuant);
    tNetPacket.r_u16(u16MoraleRestoreTimeInterval);
    tNetPacket.r_float(fMoraleMinValue);
    tNetPacket.r_float(fMoraleMaxValue);
    tNetPacket.r_float(fMoraleNormalValue);
    // attack
    tNetPacket.r_float(fHitPower);
    tNetPacket.r_u16(u16HitInterval);
    tNetPacket.r_float(fAttackDistance);
    tNetPacket.r_float(fAttackAngle);
    tNetPacket.r_float(fAttackSuccessProbability);
    inherited2::STATE_Read(tNetPacket, size);
}

void CSE_ALifeMonsterRat::STATE_Write(NET_Packet& tNetPacket)
{
    inherited1::STATE_Write(tNetPacket);
    tNetPacket.w_float(fEyeFov);
    tNetPacket.w_float(fEyeRange);
    tNetPacket.w_float(fMinSpeed);
    tNetPacket.w_float(fMaxSpeed);
    tNetPacket.w_float(fAttackSpeed);
    tNetPacket.w_float(fMaxPursuitRadius);
    tNetPacket.w_float(fMaxHomeRadius);
    // morale
    tNetPacket.w_float(fMoraleSuccessAttackQuant);
    tNetPacket.w_float(fMoraleDeathQuant);
    tNetPacket.w_float(fMoraleFearQuant);
    tNetPacket.w_float(fMoraleRestoreQuant);
    tNetPacket.w_u16(u16MoraleRestoreTimeInterval);
    tNetPacket.w_float(fMoraleMinValue);
    tNetPacket.w_float(fMoraleMaxValue);
    tNetPacket.w_float(fMoraleNormalValue);
    // attack
    tNetPacket.w_float(fHitPower);
    tNetPacket.w_u16(u16HitInterval);
    tNetPacket.w_float(fAttackDistance);
    tNetPacket.w_float(fAttackAngle);
    tNetPacket.w_float(fAttackSuccessProbability);
    inherited2::STATE_Write(tNetPacket);
}

void CSE_ALifeMonsterRat::UPDATE_Read(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Read(tNetPacket);
    inherited2::UPDATE_Read(tNetPacket);
}

void CSE_ALifeMonsterRat::UPDATE_Write(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Write(tNetPacket);
    inherited2::UPDATE_Write(tNetPacket);
}

CSE_Abstract* CSE_ALifeMonsterRat::init()
{
    inherited1::init();
    inherited2::init();
    return (base());
}

CSE_Abstract* CSE_ALifeMonsterRat::base() { return (inherited1::base()); }
const CSE_Abstract* CSE_ALifeMonsterRat::base() const { return (inherited1::base()); }

bool CSE_ALifeMonsterRat::bfUseful() { return (!smart_cast<CSE_ALifeGroupAbstract*>(this) && (get_health() <= EPS_L)); }
////////////////////////////////////////////////////////////////////////////
// CSE_ALifeMonsterZombie
////////////////////////////////////////////////////////////////////////////
CSE_ALifeMonsterZombie::CSE_ALifeMonsterZombie(LPCSTR caSection) : CSE_ALifeMonsterAbstract(caSection)
{
    if (pSettings->section_exist(caSection) && pSettings->line_exist(caSection, "visual"))
        set_visual(pSettings->r_string(caSection, "visual"));
    const NewBeast& fresh = *g_new_dead_man;
    // personal charactersitics
    fEyeFov = fresh.eye_angle;
    fEyeRange = fresh.eye_range;
    set_health(fresh.health);
    fMinSpeed = fresh.speed_least;
    fMaxSpeed = fresh.speed_most;
    fAttackSpeed = fresh.attack_speed;
    fMaxPursuitRadius = fresh.pursues;
    fMaxHomeRadius = fresh.home;
    // attack
    fHitPower = fresh.hit_power;
    u16HitInterval = fresh.hit_interval;
    fAttackDistance = fresh.hit_distance;
    fAttackAngle = fresh.hit_angle;
}

CSE_ALifeMonsterZombie::~CSE_ALifeMonsterZombie() {}
void CSE_ALifeMonsterZombie::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    // inherited properties
    inherited::STATE_Read(tNetPacket, size);
    // personal characteristics
    tNetPacket.r_float(fEyeFov);
    tNetPacket.r_float(fEyeRange);
    if (m_wVersion <= 5)
        set_health(tNetPacket.r_float());

    tNetPacket.r_float(fMinSpeed);
    tNetPacket.r_float(fMaxSpeed);
    tNetPacket.r_float(fAttackSpeed);
    tNetPacket.r_float(fMaxPursuitRadius);
    tNetPacket.r_float(fMaxHomeRadius);
    // attack
    tNetPacket.r_float(fHitPower);
    tNetPacket.r_u16(u16HitInterval);
    tNetPacket.r_float(fAttackDistance);
    tNetPacket.r_float(fAttackAngle);
}

void CSE_ALifeMonsterZombie::STATE_Write(NET_Packet& tNetPacket)
{
    // inherited properties
    inherited::STATE_Write(tNetPacket);
    // personal characteristics
    tNetPacket.w_float(fEyeFov);
    tNetPacket.w_float(fEyeRange);
    tNetPacket.w_float(fMinSpeed);
    tNetPacket.w_float(fMaxSpeed);
    tNetPacket.w_float(fAttackSpeed);
    tNetPacket.w_float(fMaxPursuitRadius);
    tNetPacket.w_float(fMaxHomeRadius);
    // attack
    tNetPacket.w_float(fHitPower);
    tNetPacket.w_u16(u16HitInterval);
    tNetPacket.w_float(fAttackDistance);
    tNetPacket.w_float(fAttackAngle);
}

void CSE_ALifeMonsterZombie::UPDATE_Read(NET_Packet& tNetPacket) { inherited::UPDATE_Read(tNetPacket); }
void CSE_ALifeMonsterZombie::UPDATE_Write(NET_Packet& tNetPacket) { inherited::UPDATE_Write(tNetPacket); }

//////////////////////////////////////////////////////////////////////////
// CSE_ALifeMonsterBase
//////////////////////////////////////////////////////////////////////////
CSE_ALifeMonsterBase::CSE_ALifeMonsterBase(LPCSTR caSection)
    : CSE_ALifeMonsterAbstract(caSection), CSE_PHSkeleton(caSection)
{
    set_visual(pSettings->r_string(caSection, "visual"));
    m_spec_object_id = 0xffff;
}

CSE_ALifeMonsterBase::~CSE_ALifeMonsterBase() {}
void CSE_ALifeMonsterBase::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited1::STATE_Read(tNetPacket, size);
    if (m_wVersion >= 68)
        inherited2::STATE_Read(tNetPacket, size);

    if (m_wVersion >= 109)
        tNetPacket.r_u16(m_spec_object_id);
}

void CSE_ALifeMonsterBase::STATE_Write(NET_Packet& tNetPacket)
{
    inherited1::STATE_Write(tNetPacket);
    inherited2::STATE_Write(tNetPacket);

    tNetPacket.w_u16(m_spec_object_id);
}

void CSE_ALifeMonsterBase::UPDATE_Read(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Read(tNetPacket);
    inherited2::UPDATE_Read(tNetPacket);
}

void CSE_ALifeMonsterBase::UPDATE_Write(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Write(tNetPacket);
    inherited2::UPDATE_Write(tNetPacket);
}

void CSE_ALifeMonsterBase::load(NET_Packet& tNetPacket)
{
    inherited1::load(tNetPacket);
    inherited2::load(tNetPacket);
}

//////////////////////////////////////////////////////////////////////////
// CSE_ALifePsyDogPhantom
//////////////////////////////////////////////////////////////////////////
CSE_ALifePsyDogPhantom::CSE_ALifePsyDogPhantom(LPCSTR caSection) : CSE_ALifeMonsterBase(caSection) {}
CSE_ALifePsyDogPhantom::~CSE_ALifePsyDogPhantom() {}
void CSE_ALifePsyDogPhantom::STATE_Read(NET_Packet& tNetPacket, u16 size) { inherited::STATE_Read(tNetPacket, size); }
void CSE_ALifePsyDogPhantom::STATE_Write(NET_Packet& tNetPacket) { inherited::STATE_Write(tNetPacket); }
void CSE_ALifePsyDogPhantom::UPDATE_Read(NET_Packet& tNetPacket) { inherited::UPDATE_Read(tNetPacket); }
void CSE_ALifePsyDogPhantom::UPDATE_Write(NET_Packet& tNetPacket) { inherited::UPDATE_Write(tNetPacket); }

//////////////////////////////////////////////////////////////////////////
// CSE_ALifeHumanAbstract
//////////////////////////////////////////////////////////////////////////
CSE_ALifeHumanAbstract::CSE_ALifeHumanAbstract(LPCSTR caSection)
    : CSE_ALifeTraderAbstract(caSection), CSE_ALifeMonsterAbstract(caSection)
{
}

CSE_ALifeHumanAbstract::~CSE_ALifeHumanAbstract() {}
CALifeMonsterBrain* CSE_ALifeHumanAbstract::create_brain()
{
    m_brain = xr_new<CALifeHumanBrain>(this);
    return (m_brain);
}

CSE_Abstract* CSE_ALifeHumanAbstract::init()
{
    inherited1::init();
    inherited2::init();

    return (base());
}

CSE_Abstract* CSE_ALifeHumanAbstract::base() { return (inherited2::base()); }
const CSE_Abstract* CSE_ALifeHumanAbstract::base() const { return (inherited2::base()); }
void CSE_ALifeHumanAbstract::STATE_Write(NET_Packet& tNetPacket)
{
    inherited1::STATE_Write(tNetPacket);
    inherited2::STATE_Write(tNetPacket);
    brain().on_state_write(tNetPacket);
}

void CSE_ALifeHumanAbstract::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited1::STATE_Read(tNetPacket, size);
    inherited2::STATE_Read(tNetPacket, size);
    brain().on_state_read(tNetPacket);
    if ((m_wVersion >= 110) && (m_wVersion < 112))
        tNetPacket.r(&m_smart_terrain_id, sizeof(m_smart_terrain_id));
}

void CSE_ALifeHumanAbstract::UPDATE_Write(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Write(tNetPacket);
    inherited2::UPDATE_Write(tNetPacket);
};

void CSE_ALifeHumanAbstract::UPDATE_Read(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Read(tNetPacket);
    inherited2::UPDATE_Read(tNetPacket);

    if (m_wVersion < 110)
    {
        tNetPacket.r_u32();
        tNetPacket.r_u32();
        tNetPacket.r_u32();
    }
};

//////////////////////////////////////////////////////////////////////////
// CSE_ALifeHumanStalker
//////////////////////////////////////////////////////////////////////////
CSE_ALifeHumanStalker::CSE_ALifeHumanStalker(LPCSTR caSection)
    : CSE_ALifeHumanAbstract(caSection), CSE_PHSkeleton(caSection)
{
    m_trader_flags.set(eTraderFlagInfiniteAmmo, true);
}

CSE_ALifeHumanStalker::~CSE_ALifeHumanStalker() {}
void CSE_ALifeHumanStalker::STATE_Write(NET_Packet& tNetPacket)
{
    inherited1::STATE_Write(tNetPacket);
    inherited2::STATE_Write(tNetPacket);
}

void CSE_ALifeHumanStalker::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited1::STATE_Read(tNetPacket, size);

    if (m_wVersion > 67)
        inherited2::STATE_Read(tNetPacket, size);

    if ((m_wVersion > 90) && (m_wVersion < 111))
        tNetPacket.r_u8();
}

void CSE_ALifeHumanStalker::UPDATE_Write(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Write(tNetPacket);
    inherited2::UPDATE_Write(tNetPacket);
    tNetPacket.w_stringZ(m_start_dialog);
}

void CSE_ALifeHumanStalker::UPDATE_Read(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Read(tNetPacket);
    inherited2::UPDATE_Read(tNetPacket);
    tNetPacket.r_stringZ(m_start_dialog);
}

void CSE_ALifeHumanStalker::load(NET_Packet& tNetPacket)
{
    inherited1::load(tNetPacket);
    inherited2::load(tNetPacket);
}

//////////////////////////////////////////////////////////////////////////
// CSE_ALifeOnlineOfflineGroup
//////////////////////////////////////////////////////////////////////////

CSE_ALifeOnlineOfflineGroup::CSE_ALifeOnlineOfflineGroup(LPCSTR caSection)
    : CSE_ALifeDynamicObject(caSection), CSE_ALifeSchedulable(caSection)
{
}

CSE_Abstract* CSE_ALifeOnlineOfflineGroup::base() { return (this); }
const CSE_Abstract* CSE_ALifeOnlineOfflineGroup::base() const { return (this); }
CSE_Abstract* CSE_ALifeOnlineOfflineGroup::init()
{
    inherited1::init();
    inherited2::init();

    m_brain = xr_new<CALifeOnlineOfflineGroupBrain>(this);

    VERIFY(m_members.empty());
    m_flags.set(flUsedAI_Locations, false);

    return (this);
}

CSE_ALifeOnlineOfflineGroup::~CSE_ALifeOnlineOfflineGroup()
{
    while (!m_members.empty())
        unregister_member((*m_members.begin()).first);
    xr_delete(m_brain);
}
CALifeSmartTerrainTask* CSE_ALifeOnlineOfflineGroup::get_current_task() { return nullptr; }

void CSE_ALifeOnlineOfflineGroup::STATE_Write(NET_Packet& tNetPacket)
{
    inherited1::STATE_Write(tNetPacket);

    tNetPacket.w_u32(u32(m_members.size()));

    MEMBERS::iterator I = m_members.begin();
    MEMBERS::iterator E = m_members.end();
    for (; I != E; ++I)
        save_data((*I).first, tNetPacket);
}

void CSE_ALifeOnlineOfflineGroup::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited1::STATE_Read(tNetPacket, size);

    u32 container_size = tNetPacket.r_u32();

    // The count comes straight from the save and used to be applied unchecked: a corrupt or
    // misaligned packet puts any u32 here and the loop faithfully inserts billions of pairs.
    // Members are u16 IDs, so the bytes left in the packet give a hard upper bound; beyond
    // that, a squad of more than 1024 members is certainly garbage. Better to lose one
    // squad's roster than the session.
    const u32 max_members = tNetPacket.r_elapsed() / u32(sizeof(ALife::_OBJECT_ID));
    constexpr u32 sane_member_limit = 1024;
    if (container_size > max_members || container_size > sane_member_limit)
    {
        Msg("! Squad [%d]: saved member count %u exceeds packet payload (%u) or sanity limit, "
            "roster not restored",
            ID, container_size, max_members);
        return;
    }

    for (u32 i = 0; i < container_size; ++i)
    {
        MEMBERS::value_type pair;
        load_data(pair.first, tNetPacket);
        // The member pointer is unknown here and stays null until register_member; readers
        // of the roster must tolerate that window (see alife_online_offline_group.cpp).
        pair.second = nullptr;
        m_members.insert(pair);
    }
}

void CSE_ALifeOnlineOfflineGroup::UPDATE_Write(NET_Packet& tNetPacket) { inherited1::UPDATE_Write(tNetPacket); }
void CSE_ALifeOnlineOfflineGroup::UPDATE_Read(NET_Packet& tNetPacket) { inherited1::UPDATE_Read(tNetPacket); }

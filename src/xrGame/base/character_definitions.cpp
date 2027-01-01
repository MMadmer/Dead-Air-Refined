// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "base/character_definitions.h"

#include "base/factions.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\characters.ltx.
struct UsualCharacter
{
    shared_str icon, stand_in;

    void Read(const Tuning::Section& in)
    {
        in(icon, "icon");
        in(stand_in, "stand_in");
    }
};
const Tuning::Table<UsualCharacter> g_usual{"engine_character"};

Definitions<CharacterDefinition> g_characters;
Definitions<ProfileDefinition> g_character_profiles;
xr_flat_hash_set<shared_str> g_unknown_characters; // the ones the log has

shared_str lower_case(pcstr text)
{
    if (!text)
        return {};
    xr_string lowered = text;
    xr_strlwr(lowered);
    return lowered.c_str();
}

// Supplies are written on one line of the file, with \n between the lines they mean.
xr_string read_supplies(pcstr text)
{
    xr_string supplies = text;
    for (size_t at = 0; (at = supplies.find("\\n", at)) != xr_string::npos; ++at)
        supplies.replace(at, 2, "\n");
    return supplies;
}

// Who he is among the others is not to be guessed: without it the character cannot be used.
bool read_standing(CharacterDefinition& character, const XMLDocument& xml, CONST_XML_NODE node)
{
    const shared_str community = lower_case(xml.Read(node, "community", 0, nullptr));
    character.community = factions().communities.find(community);
    character.rank = xml.ReadInt(node, "rank", 0, NO_RANK);
    character.reputation = xml.ReadInt(node, "reputation", 0, NO_REPUTATION);

    if (character.community == NO_COMMUNITY_INDEX)
        Msg("! The character [%s] is of the community [%s], which is not there; he is left out", character.id.c_str(),
            community.size() ? community.c_str() : "");
    else if (character.rank == NO_RANK || character.reputation == NO_REPUTATION)
        Msg("! The character [%s] has no rank or no reputation, he is left out", character.id.c_str());
    else
        return true;
    return false;
}

bool read_character(CharacterDefinition& character, const XMLDocument& xml, CONST_XML_NODE node)
{
    if (!read_standing(character, xml, node))
        return false;

    character.name = xml.Read(node, "name", 0, "");
    character.bio = xml.Read(node, "bio", 0, "");
    character.icon = xml.Read(node, "icon", 0, g_usual->icon.c_str());
    character.visual = xml.Read(node, "visual", 0, "");

    character.kind = lower_case(xml.Read(node, "class", 0, nullptr));
    character.no_random = xml.ReadAttribInt(node, "no_random", 0) == 1;
    character.team_default = xml.ReadAttribInt(node, "team_default", 0) == 1;
    if (character.no_random && character.team_default)
    {
        Msg("! The character [%s] is both 'no_random' and 'team_default', only the first counts", character.id.c_str());
        character.team_default = false;
    }

    character.start_dialog = xml.Read(node, "start_dialog", 0, nullptr);
    character.actor_dialogs = read_texts(xml, node, "actor_dialog");

    character.supplies = read_supplies(xml.Read(node, "supplies", 0, ""));
    if (CONST_XML_NODE money = node->FirstChild("money"))
    {
        character.min_money = xml.ReadAttribInt(money, "min", 0);
        character.max_money = std::max(character.min_money, u32(xml.ReadAttribInt(money, "max", 0)));
        character.endless_money = xml.ReadAttribInt(money, "infinitive", 0) != 0;
    }
    character.mechanic = xml.ReadInt(node, "mechanic_mode", 0, 0) == 1;
    character.barter = xml.ReadInt(node, "barter_mode", 0, 0) == 1;

    character.voice = xml.Read(node, "snd_config", 0, "");
    character.terrain = xml.Read(node, "terrain_sect", 0, "");
    character.critical_wound_weights = xml.Read(node, "critical_wound_weights", 0, "1");
    character.panic_threshold = xml.ReadFlt(node, "panic_threshold", 0, 0.f);
    character.hit_probability_factor = xml.ReadFlt(node, "hit_probability_factor", 0, 1.f);
    character.crouch_type = xml.ReadInt(node, "crouch_type", 0, 0);
    return true;
}

bool read_profile(ProfileDefinition& profile, const XMLDocument& xml, CONST_XML_NODE node)
{
    profile.character = xml.Read(node, "specific_character", 0, nullptr);
    if (profile.character.size())
        return true;
    profile.kind = lower_case(xml.Read(node, "class", 0, nullptr));
    profile.rank = xml.ReadInt(node, "rank", 0, NO_RANK);
    profile.reputation = xml.ReadInt(node, "reputation", 0, NO_REPUTATION);
    return true;
}
} // namespace

const Definitions<CharacterDefinition>& character_definitions() { return g_characters; }
const Definitions<ProfileDefinition>& profile_definitions() { return g_character_profiles; }

void read_characters()
{
    read_definitions(g_characters,
        {.names = pSettings->r_string("profiles", "specific_characters_files"), .tag = "specific_character", .needed = true},
        read_character);
    read_definitions(
        g_character_profiles, {.names = pSettings->r_string("profiles", "files"), .tag = "character", .needed = true}, read_profile);
}

void forget_characters()
{
    g_characters.clear();
    g_character_profiles.clear();
    xr_release(g_unknown_characters);
}

const CharacterDefinition& character_of(const shared_str& id)
{
    if (const CharacterDefinition* character = g_characters.find(id))
        return *character;

    R_ASSERT2(g_characters.size(), "the configs describe no characters");
    const int community = factions().communities.find(g_usual->stand_in);
    const auto usual = std::ranges::find_if(g_characters,
        [community](const CharacterDefinition& character) { return character.team_default && character.community == community; });
    const CharacterDefinition& stand_in = usual == g_characters.end() ? g_characters[0] : *usual;
    if (g_unknown_characters.insert(id).second)
        Msg("! No file describes the character [%s], [%s] stands in", id.size() ? id.c_str() : "", stand_in.id.c_str());
    return stand_in;
}

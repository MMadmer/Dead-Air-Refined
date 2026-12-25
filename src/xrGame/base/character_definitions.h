// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "base/character_info_defs.h"
#include "base/definitions.h"

// A character: who a person of the world is. Several persons may be the same character.
struct CharacterDefinition
{
    shared_str id;
    shared_str name; // GENERATE_NAME_<set> for a name by chance
    shared_str bio;
    shared_str icon;
    shared_str visual; // none for the model of the spawn section

    CHARACTER_COMMUNITY_INDEX community{NO_COMMUNITY_INDEX};
    CHARACTER_RANK_VALUE rank{};
    CHARACTER_REPUTATION_VALUE reputation{};
    shared_str kind; // the class a profile asks for, in lower case
    bool no_random{}; // only for a profile that names him
    bool team_default{}; // for a person of his class when nobody suits better

    shared_str start_dialog;
    xr_vector<shared_str> actor_dialogs; // the topics the actor can begin with him alone

    xr_string supplies; // what he comes with, as the lines of an ini file
    u32 min_money{};
    u32 max_money{}; // not less than the least
    bool endless_money{};
    bool mechanic{};
    bool barter{}; // he takes goods, not money

    shared_str voice; // the prefix of his sounds
    shared_str terrain; // the section with the places he goes to; none for those of the spawn section
    shared_str critical_wound_weights;
    float panic_threshold{}; // 0 for the one of the spawn section
    float hit_probability_factor{1.f};
    int crouch_type{};
};

// What a spawn section asks for: one character, or whoever suits.
struct ProfileDefinition
{
    shared_str id;
    shared_str character;
    shared_str kind; // in lower case; none for any
    CHARACTER_RANK_VALUE rank{NO_RANK}; // NO_* for any
    CHARACTER_REPUTATION_VALUE reputation{NO_REPUTATION};
};

const Definitions<CharacterDefinition>& character_definitions();
const Definitions<ProfileDefinition>& profile_definitions();
void read_characters(); // after the factions
void forget_characters();

// The character of the id. When no file describes it - the module it came from is gone - another stands in, and the log
// says so once.
const CharacterDefinition& character_of(const shared_str& id);

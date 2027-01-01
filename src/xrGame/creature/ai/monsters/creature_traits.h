// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The habits of a creature, its senses, its mind and its parts, as rows of data:
//
//   mind            = <a mind: brains.h>: the states it has and the skills it chooses between
//   sense.<sense>   = on | off: sight, hearing and scent, which tells an enemy near by; all are on
//   part.<part>     = on: does what the part does (creature_part.h)
//   made_of         = <part>[, <another>]...: does what these do and no others, in the order they are made and asked;
//                     the rows of single parts go over it, for they come after it in the order of the names
//   drive           = <a drive>[, <another>]...: how its body moves, by the first one to begin with (creature_drive.h)
//
//   drags_corpses   = on: takes a corpse to a quiet place before it eats
//   lies_in_wait    = on: may wait for an enemy in cover
//   keeps_level     = on: does not lean with the slope it stands on
//   aimed_at_centre = on: others aim at its middle, not at its head
//   stands_ground   = on: does not go home from an enemy it cannot reach
//   controllable    = on: a controller may take it
//   walks_only      = on: goes at a walk where others run
//   charges         = on: may choose to run at its enemy and strike (RunAttack_PathDistance, RunAttack_StartDistance)
//   guards_home     = on: an enemy at hand rouses its pack to defend the home
//   unseen_corpse   = on: whom the part `unseen` hides stays hidden when he dies
//   strength        = <number>: how strong people take it to be, instead of the strength of its class
//   snow            = <what it leaves in the snow: da_snow_profile.h>, instead of what its class leaves
//   remembers       = <ms>: so long it knows of an enemy it hears nothing more of
//   repath          = <ms>: for each metre to its enemy it goes by a found way so much longer
#pragma once

#include "object/creature_drive.h"
#include "creature/ai/monsters/creature_part.h"
#include "level/da_snow_profile.h"
#include "creature/ai/monsters/row_text.h"

struct CreatureTraits
{
    shared_str mind;
    xr_vector<const CreatureParts::Kind*> parts;
    xr_vector<const CreatureDrives::Kind*> drives{CreatureDrives::find("walk")};

    bool sight{true};
    bool hearing{true};
    bool scent{true};

    bool drags_corpses{};
    bool lies_in_wait{};
    bool keeps_level{};
    bool aimed_at_centre{};
    bool stands_ground{};
    bool controllable{};
    bool walks_only{};
    bool charges{};
    bool guards_home{};
    bool unseen_corpse{};

    std::optional<float> strength;
    std::optional<SnowProfile> snow;
    u32 remembers; // ms
    float repath; // ms

    CreatureTraits();

    RowText::Reading read(const RowText::Row& row, xr_string& mistake);

private:
    bool read_part(std::string_view name, std::string_view words, xr_string& mistake);
    bool read_made_of(std::string_view words, xr_string& mistake);
    bool read_drives(std::string_view words, xr_string& mistake);
};

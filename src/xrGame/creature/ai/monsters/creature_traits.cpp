// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/creature_traits.h"
#include "creature/ai/monsters/brains.h"
#include "creature/ai/monsters/creature_part.h"
#include "level/da_snow_profile.h"
#include "xrCore/Tuning.h"
#include "xrNet/Text.h"

using namespace std::string_view_literals;

namespace
{
// configs\engine\species.ltx: what a creature is of which its rows say nothing.
struct Usual
{
    u32 remembers;
    float repath;

    void Read(const Tuning::Section& in)
    {
        in(remembers, "remembers");
        in(repath, "repath");
    }
};
const Tuning::Table<Usual> g_usual{"engine_species"};

struct Habit
{
    std::string_view name;
    bool CreatureTraits::*is;
};

constexpr Habit habits[] = {
    {"sense.sight", &CreatureTraits::sight},
    {"sense.hearing", &CreatureTraits::hearing},
    {"sense.scent", &CreatureTraits::scent},
    {"drags_corpses", &CreatureTraits::drags_corpses},
    {"lies_in_wait", &CreatureTraits::lies_in_wait},
    {"keeps_level", &CreatureTraits::keeps_level},
    {"aimed_at_centre", &CreatureTraits::aimed_at_centre},
    {"stands_ground", &CreatureTraits::stands_ground},
    {"controllable", &CreatureTraits::controllable},
    {"walks_only", &CreatureTraits::walks_only},
    {"charges", &CreatureTraits::charges},
    {"guards_home", &CreatureTraits::guards_home},
    {"unseen_corpse", &CreatureTraits::unseen_corpse},
};

constexpr std::string_view part_row = "part.";

const CreatureParts::Kind* part_of(std::string_view name, xr_string& mistake)
{
    const CreatureParts::Kind* const part = CreatureParts::find(name);
    if (!part)
        mistake = RowText::sentence("there is no part \"", name, "\"");
    return part;
}
} // namespace

CreatureTraits::CreatureTraits() : remembers(g_usual->remembers), repath(g_usual->repath) {}

RowText::Reading CreatureTraits::read(const RowText::Row& row, xr_string& mistake)
{
    const auto taken = [](bool read) { return read ? RowText::Reading::Taken : RowText::Reading::Mistaken; };

    const std::string_view name = row.name;
    const std::string_view words = row.words ? row.words : "";
    if (const auto habit = std::ranges::find(habits, name, &Habit::name); habit != std::end(habits))
        return taken(RowText::switched(words, this->*habit->is, mistake));

    if (name.starts_with(part_row))
        return taken(read_part(name.substr(part_row.size()), words, mistake));

    if (name == "made_of"sv)
        return taken(read_made_of(words, mistake));

    if (name == "drive"sv)
        return taken(read_drives(words, mistake));

    if (name == "mind"sv)
    {
        if (!Brains::known(words))
        {
            mistake = RowText::sentence("there is no mind \"", words, "\"");
            return RowText::Reading::Mistaken;
        }
        mind._set(words);
        return RowText::Reading::Taken;
    }

    if (name == "strength"sv)
    {
        float read;
        if (!Net::ReadNumber(words, read) || read < 0.f)
        {
            mistake = RowText::sentence("a strength is wanted, not \"", words, "\"");
            return RowText::Reading::Mistaken;
        }
        strength = read;
        return RowText::Reading::Taken;
    }

    if (name == "snow"sv)
    {
        const std::optional<SnowProfile> read = SnowProfile::read(row.words ? row.words : "", SnowProfile::usual());
        if (!read)
        {
            mistake = RowText::sentence("three to five numbers or \"none\" are wanted, not \"", words, "\"");
            return RowText::Reading::Mistaken;
        }
        snow = read;
        return RowText::Reading::Taken;
    }

    const bool of_memory = name == "remembers"sv;
    if (of_memory || name == "repath"sv)
    {
        if (of_memory ? Net::ReadNumber(words, remembers) : Net::ReadNumber(words, repath))
            return RowText::Reading::Taken;
        mistake = RowText::sentence("a number of milliseconds is wanted, not \"", words, "\"");
        return RowText::Reading::Mistaken;
    }
    return RowText::Reading::Foreign;
}

bool CreatureTraits::read_part(std::string_view name, std::string_view words, xr_string& mistake)
{
    const CreatureParts::Kind* const part = part_of(name, mistake);
    if (!part)
        return false;

    bool has;
    if (!RowText::switched(words, has, mistake))
        return false;
    std::erase(parts, part);
    if (has)
        parts.push_back(part);
    return true;
}

bool CreatureTraits::read_made_of(std::string_view words, xr_string& mistake)
{
    xr_vector<const CreatureParts::Kind*> read;
    while (!words.empty())
    {
        const CreatureParts::Kind* const part = part_of(RowText::next(words, ','), mistake);
        if (!part)
            return false;
        if (std::ranges::find(read, part) == read.end())
            read.push_back(part);
    }
    parts = std::move(read);
    return true;
}

bool CreatureTraits::read_drives(std::string_view words, xr_string& mistake)
{
    xr_vector<const CreatureDrives::Kind*> read;
    do
    {
        const std::string_view name = RowText::next(words, ',');
        const CreatureDrives::Kind* const drive = CreatureDrives::find(name);
        if (!drive)
        {
            mistake = RowText::sentence("there is no drive \"", name, "\"");
            return false;
        }
        if (std::ranges::find(read, drive) == read.end())
            read.push_back(drive);
    } while (!words.empty());
    drives = std::move(read);
    return true;
}

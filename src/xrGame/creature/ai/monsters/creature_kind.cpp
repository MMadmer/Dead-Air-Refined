// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/creature_kind.h"
#include "creature/ai/monsters/creature_rows.h"
#include "base/section_defs.h"
#include "creature/ai/monsters/row_text.h"

namespace
{
constexpr pcstr key_like = "like";
constexpr pcstr key_creature = "creature";

struct KnownKind
{
    std::string_view species;
    CreatureKind kind;
};

using KnownKinds = xr_node_hash_map<shared_str, KnownKind>;

// The section may tell which of the species that are like the named one is meant.
std::string_view told_by(const shared_str& section, std::string_view species)
{
    for (const CreatureRows::Species& other : CreatureRows::all())
    {
        if (other.key && other.like == species && pSettings->line_exist(section, other.key) &&
            other.word == pSettings->r_string(section, other.key))
        {
            return other.name;
        }
    }
    return species;
}

KnownKinds& known_kinds()
{
    static KnownKinds& kinds = []() -> KnownKinds& {
        static KnownKinds known;
        section_rereads().push_back([] {
            for (auto& [section, of_section] : known)
            {
                if (pSettings->section_exist(section))
                    of_section.kind = CreatureKind(of_section.species, section);
            }
        });
        return known;
    }();
    return kinds;
}
} // namespace

const CreatureKind& creature_kind(std::string_view species, const shared_str& section)
{
    KnownKinds& kinds = known_kinds();
    const auto known = kinds.find(section);
    if (known != kinds.end())
        return known->second.kind;
    return kinds.emplace(section, KnownKind{species, CreatureKind(species, section)}).first->second.kind;
}

CreatureKind::CreatureKind(std::string_view species, const shared_str& section)
{
    const pcstr own = pSettings->read_if_exists<pcstr>(section, key_creature, nullptr);
    const bool another = own &&
        (CreatureRows::find(own) || (pSettings->section_exist(own) && pSettings->line_exist(own, key_like)));
    if (!another)
        take(told_by(section, species), 0);
    if (own)
        take(told_by(section, own), 0);
}

void CreatureKind::take(std::string_view name, u32 depth)
{
    if (const CreatureRows::Species* const species = CreatureRows::find(name))
    {
        if (!species->like.empty())
            take(species->like, depth);
        for (const RowText::Row& row : species->rows)
            read(species->name.data(), row);

        string128 changed;
        xr_sprintf(changed, "creature_%s", species->name.data());
        if (pSettings->section_exist(changed))
            take_section(changed);
        return;
    }

    shared_str section;
    section._set(name);
    if (!pSettings->section_exist(section))
    {
        Msg("! creature: there is neither a species nor a section \"%s\"", section.c_str());
        return;
    }

    constexpr u32 deepest = 8;
    if (pSettings->line_exist(section, key_like))
    {
        if (depth < deepest)
            take(pSettings->r_string(section, key_like), depth + 1);
        else
            Msg("! [%s] %s: a creature cannot be like itself", section.c_str(), key_like);
    }
    take_section(section);
}

void CreatureKind::take_section(const shared_str& section)
{
    for (const CInifile::Item& item : pSettings->r_section(section).Data)
    {
        if (xr_strcmp(item.first.c_str(), key_like) != 0)
            read(section.c_str(), {item.first.c_str(), item.second.empty() ? "" : item.second.c_str()});
    }
}

void CreatureKind::read(pcstr from, const RowText::Row& row)
{
    xr_string mistake;
    RowText::Reading reading = motions.read(row, mistake);
    if (reading == RowText::Reading::Foreign)
        reading = moves.read(row, mistake);
    if (reading == RowText::Reading::Foreign)
        reading = traits.read(row, mistake);

    switch (reading)
    {
    case RowText::Reading::Taken: break;
    case RowText::Reading::Mistaken: Msg("! [%s] %s = %s: %s", from, row.name, row.words, mistake.c_str()); break;
    case RowText::Reading::Foreign: Msg("! [%s] %s: a creature has no such row", from, row.name); break;
    }
}

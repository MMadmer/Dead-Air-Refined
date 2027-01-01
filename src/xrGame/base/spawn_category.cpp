// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "base/object_factory_spawner.h"

#include "xrCommon/xr_map.h"
#include "xrCore/Tuning.h"

#include <algorithm>
#include <iterator>

namespace xray
{
namespace
{
// In the order of SpawnCategory.
constexpr pcstr names[] = {
    "artefacts", "artefact_containers", "items_food", "items_drink", "items_medicine", "items_devices", "items_tools",
    "items_repair", "items_parts", "items_miscellaneous", "items_notes", "items_quest", "items_upgrades", "helmets",
    "outfits_attachments", "outfits_light", "outfits_medium", "outfits_heavy", "weapons_ammo", "weapons_melee",
    "weapons_pistols", "weapons_shotguns", "weapons_smg", "weapons_rifles", "weapons_sniper_rifles",
    "weapons_explosives", "weapons_miscellaneous", "vehicles", "physics", "creatures_stalkers", "creatures_mutants",
    "creatures_phantoms", "squads_stalkers", "squads_mutants", "zones",
};
static_assert(std::size(names) == size_t(SpawnCategory::CategoriesCount));

SpawnCategory category_named(const pcstr text)
{
    const auto* const name = std::ranges::find_if(names, [&](const pcstr known) { return !xr_strcmp(text, known); });
    return name == std::end(names) ? SpawnCategory::Unknown : SpawnCategory(name - names);
}

// A list of configs\engine\spawner.ltx.
template <typename Key, Key (*Of)(pcstr)>
struct Groups
{
    xr_map<Key, SpawnCategory> of;

    void Read(const Tuning::Section& in)
    {
        in.each([&](const pcstr name, const pcstr value) {
            const SpawnCategory category = category_named(value);
            if (category == SpawnCategory::Unknown)
                Msg("! [%s] %s: the spawner has no group %s", in.name().c_str(), name, value);
            else
                of.insert_or_assign(Of(name), category);
        });
    }

    SpawnCategory find(const Key& key) const
    {
        const auto it = of.find(key);
        return it == of.end() ? SpawnCategory::Unknown : it->second;
    }
};

xr_string name_of(const pcstr text) { return text; }

const Tuning::Table<Groups<xr_string, name_of>> g_kinds{"engine_spawn_kinds"};
const Tuning::Table<Groups<xr_string, name_of>> g_weapon_classes{"engine_spawn_weapon_classes"};
const Tuning::Table<Groups<CLASS_ID, TEXT2CLSID>> g_classes{"engine_spawn_classes"};
} // namespace

SpawnCategory try_detect_spawn_category(const pcstr kind, const pcstr wpclass, const CLASS_ID clsid)
{
    SpawnCategory category = kind ? g_kinds->find(kind) : SpawnCategory::Unknown;
    if (wpclass && category == SpawnCategory::Unknown)
        category = g_weapon_classes->find(wpclass);
    if (clsid && category == SpawnCategory::Unknown)
        category = g_classes->find(clsid);
    return category;
}
} // namespace xray

#pragma once

#include "base/clsid_game.h"

namespace xray
{
enum class SpawnCategory : u8
{
    Artefacts,
    ArtefactContainers,

    ItemsFood,
    ItemsDrink,
    ItemsMedicine,
    ItemsDevices,
    ItemsTools,
    ItemsRepair,
    ItemsParts,
    ItemsMiscellaneous,
    ItemsNotes,
    ItemsQuest,
    ItemsUpgrades,

    Helmets,
    OutfitsAttachments,
    OutfitsLight,
    OutfitsMedium,
    OutfitsHeavy,

    WeaponsAmmo,
    WeaponsMelee,
    WeaponsPistols,
    WeaponsShotguns,
    WeaponsSMG,
    WeaponsRifles,
    WeaponsSniperRifles,
    WeaponsExplosives,
    WeaponsMiscellaneous,

    Vehicles,
    Physics,

    CreaturesStalkers,
    CreaturesMutants,
    CreaturesPhantoms,
    SquadsStalkers,
    SquadsMutants,

    Zones,

    CategoriesCount,
    Unknown = u8(-1)
};

constexpr pcstr spawn_category_to_text(SpawnCategory category)
{
    switch (category)
    {
    case SpawnCategory::Artefacts:            return "Artefacts";
    case SpawnCategory::ArtefactContainers:   return "Artefact containers";

    case SpawnCategory::ItemsFood:            return "Items (Food)";
    case SpawnCategory::ItemsDrink:           return "Items (Drink)";
    case SpawnCategory::ItemsMedicine:        return "Items (Medicine)";
    case SpawnCategory::ItemsDevices:         return "Items (Devices)";
    case SpawnCategory::ItemsTools:           return "Items (Tools)";
    case SpawnCategory::ItemsRepair:          return "Items (Repair)";
    case SpawnCategory::ItemsParts:           return "Items (Parts)";
    case SpawnCategory::ItemsMiscellaneous:   return "Items (Misc.)";
    case SpawnCategory::ItemsNotes:           return "Items (Notes)";
    case SpawnCategory::ItemsQuest:           return "Items (Quest)";
    case SpawnCategory::ItemsUpgrades:        return "Items (Upgrades)";

    case SpawnCategory::Helmets:              return "Helmets";
    case SpawnCategory::OutfitsAttachments:   return "Outfits (Attachments)";
    case SpawnCategory::OutfitsLight:         return "Outfits (Light)";
    case SpawnCategory::OutfitsMedium:        return "Outfits (Medium)";
    case SpawnCategory::OutfitsHeavy:         return "Outfits (Heavy)";

    case SpawnCategory::WeaponsAmmo:          return "Weapons (Ammo)";
    case SpawnCategory::WeaponsMelee:         return "Weapons (Melee)";
    case SpawnCategory::WeaponsPistols:       return "Weapons (Pistols)";
    case SpawnCategory::WeaponsShotguns:      return "Weapons (Shotguns)";
    case SpawnCategory::WeaponsSMG:           return "Weapons (SMG)";
    case SpawnCategory::WeaponsRifles:        return "Weapons (Rifles)";
    case SpawnCategory::WeaponsSniperRifles:  return "Weapons (Sniper)";
    case SpawnCategory::WeaponsExplosives:    return "Weapons (Explosives)";
    case SpawnCategory::WeaponsMiscellaneous: return "Weapons (Misc.)";

    case SpawnCategory::Vehicles:             return "Vehicles";
    case SpawnCategory::Physics:              return "Physic (Misc.)";

    case SpawnCategory::CreaturesStalkers:    return "NPC (Stalkers)";
    case SpawnCategory::CreaturesMutants:     return "NPC (Mutants)";
    case SpawnCategory::CreaturesPhantoms:    return "Phantoms";
    case SpawnCategory::SquadsStalkers:       return "Squads (Stalkers)";
    case SpawnCategory::SquadsMutants:        return "Squads (Mutants)";

    case SpawnCategory::Zones:                return "Anomalies";

    default:
    case SpawnCategory::Unknown:              return "Unknown";
    } // switch (category)
}

// By what configs\engine\spawner.ltx says of the kind, or else of the weapon class, or else of the class. Each of them
// may be absent.
SpawnCategory try_detect_spawn_category(pcstr kind, pcstr wpclass, CLASS_ID clsid);
} // namespace xray

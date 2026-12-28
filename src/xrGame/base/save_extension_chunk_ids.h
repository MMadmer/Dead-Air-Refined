// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <array>

namespace SaveExtensionChunkIds
{
inline constexpr u32 ActorAdrenaline = 0x31524441;
inline constexpr u32 HelmetFilters = 0x31544648;
inline constexpr u32 ArtefactOverrides = 0x314F4641;
inline constexpr u32 WeaponExtended = 0x31584557;
// WFL1: the weapon fault accumulators (fouling, stress, wear, cleaning-cycle stage).
inline constexpr u32 WeaponFouling = 0x314C4657;
inline constexpr u32 EnvironmentSeason = 0x31414553;
// NQ quest-graph runtime state: an opaque marshal blob owned by the xms_nq Lua
// runtime (xms.save_data("xms.nq", ...)). Lives on the XMS per-module data
// channel 0x584D0000|ns under the core pseudo-namespace 0xFF01; the range
// 0xFF00-0xFFFF is reserved for such engine-owned blobs and is never handed to
// a module by the ns registry.
inline constexpr u32 XmsNqState = 0x584DFF01;
// AIK1: per-NPC beliefs of the human NPC AI (target, estimated position and error, age, source).
inline constexpr u32 AiKnowledge = 0x314B4941;
// AIT1: per-NPC traits rolled once per lifetime (the radio), bound by object id and section CRC.
inline constexpr u32 AiTraits = 0x31544941;
// AIS1: what each NPC remembers of the player's manner with a weapon, for some hours of the game.
inline constexpr u32 AiSocial = 0x31534941;
// XMK1: the modules absent from the game that this save keeps content of (id, version, ns, spawn
// range). The module chunk families it names are ranges of their own, by the high word, never
// handed to a fixed id: 0x584D|ns per-module data, 0x584C|ns spawn ledger, 0x584F|ns the module's
// objects, 0x5845|ns the game's objects' state that names the module's data (xms_game.h).
inline constexpr u32 XmsKeptModules = 0x314B4D58;
// IDS1: the ids that were given back last, which are to be handed out last after a load too.
inline constexpr u32 GivenBackIds = 0x31534449;
// REL1: the communities of this save by name, in the order the base game's records count them, and what a game has changed of
// their relations with each other (SavedCommunities, factions.h).
inline constexpr u32 CommunityNames = 0x314C4552;
// The life of the world (src/xrLife/Record.h): LFZ1 its clock, regions, relations and options, LFW1 the people, squads
// and places with what is still to be entered and carried out, LFJ1 the journal. All three or none.
inline constexpr u32 LifeZone = 0x315A464C;
inline constexpr u32 LifeWorld = 0x3157464C;
inline constexpr u32 LifeJournal = 0x314A464C;
// The edits of the voxel terrains the player has been to: one chunk a level, 0x56580000|n, the level's name in front of
// what xrVoxel writes (docs/dead-air/VOXEL_TERRAIN.md, "Saves").
inline constexpr u32 TerrainEditsFamily = 0x56580000;
// The wetness of the ground of the levels the player has been to: one chunk a level, 0x57470000|n, the level's name in
// front of what level/ground_water_game.h writes (docs/dead-air/WEATHER.md, "The ground").
inline constexpr u32 GroundWetFamily = 0x57470000;
// The state of the game's objects beside the base game's records: one chunk a component, 0x4F430000|id (save_components.h).
inline constexpr u32 ComponentFamily = 0x4F430000;

inline constexpr std::array registered{ActorAdrenaline, HelmetFilters, ArtefactOverrides, WeaponExtended,
    WeaponFouling, EnvironmentSeason, XmsNqState, AiKnowledge, AiTraits, AiSocial, XmsKeptModules, GivenBackIds,
    CommunityNames, LifeZone, LifeWorld, LifeJournal};

// No fixed id may fall into a module family.
consteval bool registered_ids_outside_families()
{
    for (const u32 id : registered)
    {
        const u32 family = id & 0xFFFF0000;
        if (id != XmsNqState && (family == 0x584D0000 || family == 0x584C0000 || family == 0x584F0000 ||
            family == 0x58450000 || family == TerrainEditsFamily || family == GroundWetFamily || family == ComponentFamily))
            return false;
    }
    return true;
}

static_assert(registered_ids_outside_families());

consteval bool registered_ids_are_unique()
{
    for (size_t left = 0; left < registered.size(); ++left)
    {
        for (size_t right = left + 1; right < registered.size(); ++right)
        {
            if (registered[left] == registered[right])
                return false;
        }
    }
    return true;
}

static_assert(registered_ids_are_unique());
}

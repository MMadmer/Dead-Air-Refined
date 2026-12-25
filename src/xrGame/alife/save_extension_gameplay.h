// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "base/save_extension_container.h"

#include <functional>
#include <span>

class CALifeObjectRegistry;
class CSE_Abstract;
struct SWeaponExtendedSaveState;
struct SWeaponFoulingSaveState;
struct SActorAdrenalineSaveState;
struct SHelmetFilterSaveState;
struct SArtefactOverrideSaveState;

namespace SaveExtensionGameplay
{
struct ChunkMutation
{
    SaveExtensionContainer::Chunk chunk;
    u16 newestSupportedVersion{};
    bool erase{};
    // Makes the payload where the save is written, out of what it holds as it was at the capture. False: the loaded
    // save's chunk stays.
    std::function<bool(xr_vector<u8>&)> write{};
};

using ChunkMutationList = xr_vector<ChunkMutation>;

// What the living objects hold beside the base game's records. (Who makes one includes the headers of the records.)
struct ObjectRecords
{
    xr_vector<SWeaponExtendedSaveState> weapons;
    xr_vector<SWeaponFoulingSaveState> fouling;
    xr_vector<SActorAdrenalineSaveState> actors;
    xr_vector<SHelmetFilterSaveState> helmets;
    xr_vector<SArtefactOverrideSaveState> artefacts;
};

// A chunk for each kind of the records. False when they cannot be saved whole.
[[nodiscard]] bool encode(const ObjectRecords& records, ChunkMutationList& mutations);
// What the game keeps beside the base game's records of this world, as it is now. False when it cannot be saved whole.
[[nodiscard]] bool capture(const CALifeObjectRegistry& world, ChunkMutationList& mutations);
[[nodiscard]] bool apply_mutations(
    SaveExtensionContainer::ChunkList& chunks, ChunkMutationList mutations);
void stage_chunks(const SaveExtensionContainer::ChunkList& chunks);
void clear_state();
void forget_object(const CSE_Abstract& serverObject);

// The ids the loaded save says were given back last, in the order they were.
[[nodiscard]] std::span<const u16> given_back_ids();
}

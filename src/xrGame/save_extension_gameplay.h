// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "save_extension_container.h"

#include <functional>

class CSE_Abstract;
struct SActorAdrenalineSaveState;
struct SArtefactOverrideSaveState;
struct SHelmetFilterSaveState;
struct SWeaponExtendedSaveState;
struct SWeaponFoulingSaveState;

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

// What the game keeps beside the base game's records, as it is now. False when it cannot be saved whole.
[[nodiscard]] bool capture(ChunkMutationList& mutations);
// The chunks of the objects' records. False when a record cannot be written.
[[nodiscard]] bool write_records(ChunkMutationList& mutations, const xr_vector<SWeaponExtendedSaveState>& weapons,
    const xr_vector<SWeaponFoulingSaveState>& fouling, const xr_vector<SActorAdrenalineSaveState>& actors,
    const xr_vector<SHelmetFilterSaveState>& helmets, const xr_vector<SArtefactOverrideSaveState>& artefacts);
[[nodiscard]] bool apply_mutations(
    SaveExtensionContainer::ChunkList& chunks, ChunkMutationList mutations);
void stage_chunks(const SaveExtensionContainer::ChunkList& chunks);
void clear_state();
void forget_object(const CSE_Abstract& serverObject);
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The wetness of the ground in the extension save (docs/dead-air/WEATHER.md, "The ground"; SAVE_COMPATIBILITY.md): a chunk
// for every level the player has been to, 0x57470000 | n. The levels left behind keep theirs with the time they were
// left, and dry or are rained on for as long as he was away once he comes back.
#pragma once

#include "alife/save_extension_gameplay.h"
#include "base/save_extension_container.h"

#include "xrEngine/env/GroundWater.h"

#include <span>

namespace GroundGame
{
// The level is there - it was loaded, or a save of the level that is up already: its ground begins as the save has it.
void OnLevelLoaded();

void ClearSaved();
void StageSaved(const SaveExtensionContainer::ChunkList& chunks);
// The ground as it is now; it is packed where the save is written.
void CaptureSaved(SaveExtensionGameplay::ChunkMutationList& mutations);

// What stands in a chunk behind the level's name.
void Write(const env::SavedGround& ground, xr_vector<u8>& payload);
// False: the bytes are damaged, and nothing of them is to be used.
[[nodiscard]] bool Read(std::span<const u8> payload, env::SavedGround& ground);
} // namespace GroundGame

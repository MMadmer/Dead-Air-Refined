// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the game does about its voxel terrain (docs/dead-air/VOXEL_TERRAIN.md): the bodies over a changed place wake up,
// the AI map follows the ground, the edits of every level the player has been to live in the extension save, and the
// scripts dig and fill.
#pragma once

#include "alife/save_extension_gameplay.h"
#include "base/save_extension_container.h"

namespace VoxelGame
{
// The level's terrain and AI map are there - the level was loaded, or a save of the level that is up already (that keeps
// the terrain and reads the AI map again): the ground of the save, then the AI map over it.
void OnLevelLoaded();
void OnLevelUnload();
void OnFrame();
void OnChanged(const Fbox& box);

// ---- the AI map (voxel_terrain_ai.cpp) ----
namespace Nav
{
void Reset();
// The nodes over `box` are to be looked at again; `edited_only` leaves out the tiles that are the level's own still.
void Queue(const Fbox& box, bool edited_only);
// True when nothing is left to do.
bool Process(float budget_milliseconds);
// All that is left, as the level is loaded.
void Finish();
} // namespace Nav

// ---- the extension save (chunks 0x5658'0000 | n, one per level) ----
void ClearSaved();
void StageSaved(const SaveExtensionContainer::ChunkList& chunks);
// The ground as it is now; its edits are written out where the save is.
void CaptureSaved(SaveExtensionGameplay::ChunkMutationList& mutations);

// ---- scripts (xms.terrain, registered by xms_game.cpp) ----
bool ScriptExists();
luabind::object ScriptHeight(lua_State* L, float x, float z);
luabind::object ScriptMaterial(lua_State* L, float x, float z);
bool ScriptSolid(float x, float y, float z);
luabind::object ScriptMaterials(lua_State* L);
luabind::object ScriptEdit(lua_State* L, luabind::object edits);
} // namespace VoxelGame

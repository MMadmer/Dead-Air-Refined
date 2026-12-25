// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "pch_script.h"
#include "level/voxel_terrain_game.h"

#include "object/CharacterPhysicsSupport.h"
#include "object/entity_alive.h"
#include "object/PhysicsShellHolder.h"
#include "level/da_shells.h"
#include "object/debris.h"
#include "level/level_air.h"
#include "level/level_surfaces.h"
#include "base/save_extension_chunk_ids.h"
#include "xrEngine/VoxelTerrain.h"
#include "xrEngine/VoxelTerrainEdits.h"
#include "xrPhysics/IPHWorld.h"
#include "xrScriptEngine/script_engine.hpp"

#include <memory>
#include "object/PHMovementControl.h"
#include "xrCore/XMS/xms_luadata.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "xrVoxel/xrVoxel.h"

namespace
{
constexpr float kNavBudget = 0.75f; // milliseconds a frame
constexpr u16 kChunkVersion = 1;
constexpr size_t kChunkLimit = 16u << 20; // SAVE_COMPATIBILITY.md: a chunk's most

// What a save keeps of one level's ground.
struct SavedLevel
{
    u16 number;
    xr_vector<u8> edits; // the save's, until the level takes them
};
xr_map<shared_str, SavedLevel> s_saved;
xr_vector<u16> s_taken; // the numbers of the save's chunks, those this game does not read among them
bool s_loading{};

// The terrain the game may read and change now.
CVoxelTerrain* terrain_of_level()
{
    return g_pGameLevel && voxel_terrain(*g_pGameLevel).Exists() ? &voxel_terrain(*g_pGameLevel) : nullptr;
}

// A script's plain table as the data of a module's text is read.
XMS::LuaValue value_of(lua_State* L, int at, u32 depth = 0)
{
    XMS::LuaValue v;
    switch (lua_type(L, at))
    {
    case LUA_TBOOLEAN: v.type = XMS::LuaValue::Bool, v.b = lua_toboolean(L, at) != 0; break;
    case LUA_TNUMBER: v.type = XMS::LuaValue::Number, v.n = lua_tonumber(L, at); break;
    case LUA_TSTRING: v.type = XMS::LuaValue::String, v.s = lua_tostring(L, at); break;
    case LUA_TTABLE:
        v.type = XMS::LuaValue::Table;
        if (depth == 4)
            break;
        for (int i = 1, n = int(lua_objlen(L, at)); i <= n; ++i)
        {
            lua_rawgeti(L, at, i);
            v.arr.push_back(value_of(L, lua_gettop(L), depth + 1));
            lua_pop(L, 1);
        }
        for (lua_pushnil(L); lua_next(L, at); lua_pop(L, 1))
            if (lua_type(L, -2) == LUA_TSTRING)
                v.set(lua_tostring(L, -2), value_of(L, lua_gettop(L), depth + 1));
        break;
    default: break;
    }
    return v;
}
} // namespace

namespace VoxelGame
{
void OnLevelLoaded()
{
    CVoxelTerrain* terrain = terrain_of_level();
    if (!terrain)
        return;
    // the AI map is level.ai's again
    Nav::Reset();
    if (terrain->LaidOver().is_valid())
        Nav::Queue(terrain->LaidOver(), false);
    const auto it = s_saved.find(g_pGameLevel->name());
    s_loading = true;
    if (it != s_saved.end())
        terrain->ReadEdits(it->second.edits.data(), it->second.edits.size());
    else
        terrain->ReadEdits(nullptr, 0);
    s_loading = false;
    // The save's own chunks hold the edits of every other level.
    for (auto& [name, level] : s_saved)
        level.edits = {};
    Nav::Finish();
}

void OnLevelUnload()
{
    Nav::Reset();
}

void OnFrame() { Nav::Process(kNavBudget); }

void OnChanged(const Fbox& box)
{
    const CVoxelTerrain& terrain = voxel_terrain(*g_pGameLevel);
    Nav::Queue(box, s_loading);
    LevelAir::changed(box);
    LevelSurfaces::changed(box);
    if (s_loading)
        return;
    GEnv.Render->remove_static_wallmarks(box);
    debris::ground_changed(box);
    da_shells::ground_changed(box);
    // What lay on the ground or in it finds its place again.
    physics_world()->level_changed(box);
    constexpr float reach = 1.f;
    CObjectList& objects = g_pGameLevel->Objects;
    for (u32 i = 0; i < objects.o_count(); ++i)
    {
        IGameObject* object = objects.o_get_by_iterator(i);
        const Fvector& c = object->Position();
        const float r = object->Radius() + reach;
        if (object->getDestroy() || c.x + r < box.vMin.x || c.x - r > box.vMax.x || c.z + r < box.vMin.z || c.z - r > box.vMax.z ||
            c.y + r < box.vMin.y || c.y - r > box.vMax.y + terrain.Desc().voxel)
            continue;
        if (CEntityAlive* creature = object->cast_entity_alive(); creature && creature->character_physics_support())
            creature->character_physics_support()->movement()->EnableCharacter();
    }
}

// ---- the extension save -----------------------------------------------------------------------------------------

void ClearSaved()
{
    s_saved.clear();
    s_taken.clear();
}

void StageSaved(const SaveExtensionContainer::ChunkList& chunks)
{
    for (const SaveExtensionContainer::Chunk& chunk : chunks)
    {
        if ((chunk.type & 0xFFFF0000) != SaveExtensionChunkIds::TerrainEditsFamily)
            continue;
        s_taken.push_back(u16(chunk.type & 0xFFFF));
        if (chunk.version != kChunkVersion || chunk.flags)
            continue;
        const auto end = std::find(chunk.payload.begin(), chunk.payload.end(), u8(0));
        if (end == chunk.payload.end() || end == chunk.payload.begin())
        {
            Msg("! Save-extension chunk 'VX' %u has no level's name and is left as it is", chunk.type & 0xFFFF);
            continue;
        }
        SavedLevel& level = s_saved[reinterpret_cast<pcstr>(chunk.payload.data())];
        level.number = u16(chunk.type & 0xFFFF);
        level.edits.assign(end + 1, chunk.payload.end());
    }
}

void CaptureSaved(SaveExtensionGameplay::ChunkMutationList& mutations)
{
    const CVoxelTerrain* terrain = terrain_of_level();
    if (!terrain || !terrain->Edited())
        return;
    const shared_str name = g_pGameLevel->name();
    auto it = s_saved.find(name);
    if (it == s_saved.end())
    {
        u16 number = 0;
        while (std::find(s_taken.begin(), s_taken.end(), number) != s_taken.end())
            ++number;
        s_taken.push_back(number);
        it = s_saved.emplace(name, SavedLevel{number, {}}).first;
    }
    const std::shared_ptr<const vox_field> field(terrain->Acquire(), vox_release);
    mutations.push_back({{SaveExtensionChunkIds::TerrainEditsFamily | it->second.number, kChunkVersion, 0, {}}, kChunkVersion,
        false, [field, name](xr_vector<u8>& payload) {
            payload.assign(name.c_str(), name.c_str() + name.size() + 1);
            if (CVoxelTerrain::WriteEdits(field.get(), payload) && payload.size() <= kChunkLimit)
                return true;
            Msg("! [voxel terrain] the edits of [%s] take %.1f MB, more than a save holds: it keeps the last ones that fitted",
                name.c_str(), float(payload.size()) / 1048576.f);
            return false;
        }});
}

// ---- scripts ----------------------------------------------------------------------------------------------------

bool ScriptExists() { return terrain_of_level() != nullptr; }

luabind::object ScriptHeight(lua_State* L, float x, float z)
{
    float y;
    const CVoxelTerrain* terrain = terrain_of_level();
    return terrain && terrain->Height(x, z, y) ? luabind::object(L, y) : luabind::object();
}

luabind::object ScriptMaterial(lua_State* L, float x, float z)
{
    const CVoxelTerrain* terrain = terrain_of_level();
    const CVoxelTerrain::Material* material = terrain ? terrain->TopMaterial(x, z) : nullptr;
    return material ? luabind::object(L, material->name.c_str()) : luabind::object();
}

bool ScriptSolid(float x, float y, float z)
{
    const CVoxelTerrain* terrain = terrain_of_level();
    const float p[3]{x, y, z};
    return terrain && terrain->Inside(x, z) && vox_density_at(terrain->Field(), p) < 0.f;
}

luabind::object ScriptMaterials(lua_State* L)
{
    luabind::object names = luabind::newtable(L);
    if (const CVoxelTerrain* terrain = terrain_of_level())
        for (size_t i = 0; i < terrain->Materials().size(); ++i)
            names[int(i + 1)] = terrain->Materials()[i].name.c_str();
    return names;
}

// `edits`: a list as VOXEL_TERRAIN.md, "Edits as text", has it; nil for a mistake, with a line in the log, or
// { removed, added, of = { material = m3 } }.
luabind::object ScriptEdit(lua_State* L, luabind::object edits)
{
    CVoxelTerrain* terrain = terrain_of_level();
    if (!terrain || luabind::type(edits) != LUA_TTABLE)
        return luabind::object();
    edits.push(L);
    const XMS::LuaValue list = value_of(L, lua_gettop(L));
    lua_pop(L, 1);
    CVoxelTerrainEdits read;
    xr_string why;
    for (size_t i = 0; i < list.arr.size(); ++i)
        if (!read.Add(list.arr[i], terrain->Field(), why))
        {
            Msg("! [voxel terrain] edit %u of a script %s", u32(i + 1), why.c_str());
            return luabind::object();
        }
    vox_edit_info info{};
    if (!read.ops.empty() && !terrain->Edit(read.ops.data(), u32(read.ops.size()), &info))
        return luabind::object();
    luabind::object result = luabind::newtable(L);
    luabind::object of = luabind::newtable(L);
    for (size_t i = 0; i < terrain->Materials().size(); ++i)
        if (info.removed_of[i] > 0.f)
            of[terrain->Materials()[i].name.c_str()] = info.removed_of[i];
    result["removed"] = info.removed;
    result["added"] = info.added;
    result["of"] = of;
    return result;
}
} // namespace VoxelGame

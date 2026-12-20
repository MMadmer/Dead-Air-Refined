// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "pch_script.h"
#include "voxel_terrain_game.h"

#include "CharacterPhysicsSupport.h"
#include "entity_alive.h"
#include "Level.h"
#include "PhysicsShellHolder.h"
#include "save_extension_chunk_ids.h"
#include "xrCore/Threading/TaskManager.hpp"
#include "xrEngine/VoxelTerrainEdits.h"
#include "xrPhysics/PhysicsShell.h"
#include "xrScriptEngine/script_engine.hpp"

#include <atomic>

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

// The current level's edits as a worker writes them out.
struct Encoding
{
    u32 serial;
    const vox_field* field;
    xr_vector<u8> payload;
    bool written{};
    std::atomic<bool> done{};

    void run(pcstr level)
    {
        const size_t name = xr_strlen(level) + 1;
        payload.assign(reinterpret_cast<const u8*>(level), reinterpret_cast<const u8*>(level) + name);
        written = CVoxelTerrain::WriteEdits(field, payload);
        vox_release(field);
        done.store(true, std::memory_order_release);
    }
};
std::shared_ptr<Encoding> s_encoding;
u32 s_failed_serial{};

std::shared_ptr<Encoding> encoding_of(const CVoxelTerrain& terrain)
{
    auto encoding = std::make_shared<Encoding>();
    encoding->serial = terrain.Serial();
    encoding->field = terrain.Acquire();
    return encoding;
}

// The terrain the game may read and change now.
CVoxelTerrain* terrain_of_level()
{
    return g_pGameLevel && g_pGameLevel->Terrain.Exists() ? &g_pGameLevel->Terrain : nullptr;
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
    Nav::Process(flt_max);
}

void OnLevelUnload()
{
    Nav::Reset();
    s_encoding.reset();
    s_failed_serial = 0;
}

void OnFrame() { Nav::Process(kNavBudget); }

void OnChanged(const Fbox& box)
{
    const CVoxelTerrain& terrain = g_pGameLevel->Terrain;
    Nav::Queue(box, s_loading);
    if (s_loading)
        return;
    // What lay on the ground or in it finds its place again.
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
        CPhysicsShellHolder* holder = object->cast_physics_shell_holder();
        if (!holder)
            continue;
        if (CPhysicsShell* shell = holder->PPhysicsShell(); shell && shell->isActive())
            shell->Enable();
        else if (CEntityAlive* creature = object->cast_entity_alive(); creature && creature->character_physics_support())
            creature->character_physics_support()->movement()->EnableCharacter();
    }
}

// ---- the extension save -----------------------------------------------------------------------------------------

void ClearSaved()
{
    s_saved.clear();
    s_taken.clear();
    s_encoding.reset();
    s_failed_serial = 0;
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

bool CaptureSaved(SaveExtensionGameplay::ChunkMutationList& mutations, u32& serial, bool wait)
{
    CVoxelTerrain* terrain = terrain_of_level();
    if (!terrain || !terrain->Edited())
        return true;
    if (!serial)
        serial = terrain->Serial();
    const shared_str name = g_pGameLevel->name();
    if (!s_encoding || (s_encoding->serial < serial && s_encoding->done.load(std::memory_order_acquire)))
    {
        s_encoding = encoding_of(*terrain);
        if (wait)
            s_encoding->run(name.c_str());
        else
            TaskScheduler->AddTask([encoding = s_encoding, name] { encoding->run(name.c_str()); });
    }
    while (!s_encoding->done.load(std::memory_order_acquire))
    {
        if (!wait)
            return false;
        Sleep(0);
    }
    if (s_encoding->serial < serial)
        return CaptureSaved(mutations, serial, wait);
    if (!s_encoding->written || s_encoding->payload.size() > kChunkLimit)
    {
        if (s_failed_serial != s_encoding->serial)
            Msg("! [voxel terrain] the edits of [%s] take %.1f MB, more than a save holds: it keeps the last ones that fitted",
                name.c_str(), float(s_encoding->payload.size()) / 1048576.f);
        s_failed_serial = s_encoding->serial;
        return true;
    }
    auto it = s_saved.find(name);
    if (it == s_saved.end())
    {
        u16 number = 0;
        while (std::find(s_taken.begin(), s_taken.end(), number) != s_taken.end())
            ++number;
        s_taken.push_back(number);
        it = s_saved.emplace(name, SavedLevel{number, {}}).first;
    }
    mutations.push_back({{SaveExtensionChunkIds::TerrainEditsFamily | it->second.number, kChunkVersion, 0, s_encoding->payload},
        kChunkVersion, false});
    return true;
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

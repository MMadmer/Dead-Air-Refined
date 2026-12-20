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

constexpr struct
{
    pcstr name;
    u32 kind;
} kOps[] = {{"raise", VOX_RAISE}, {"level", VOX_LEVEL}, {"smooth", VOX_SMOOTH}, {"noise", VOX_NOISE}, {"ramp", VOX_RAMP},
    {"paint", VOX_PAINT}, {"dig", VOX_DIG}, {"fill", VOX_FILL}, {"coat", VOX_COAT}, {"soften", VOX_SOFTEN}};
} // namespace

namespace VoxelGame
{
void OnLevelLoaded()
{
    CVoxelTerrain* terrain = terrain_of_level();
    if (!terrain)
        return;
    const auto it = s_saved.find(g_pGameLevel->name());
    if (it != s_saved.end() && !it->second.edits.empty())
        terrain->ReadEdits(it->second.edits.data(), it->second.edits.size());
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
    const bool loading = !g_pGameLevel->bReady;
    Nav::Queue(box, loading);
    if (loading)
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
    s_encoding.reset();
    s_failed_serial = 0;
}

void StageSaved(const SaveExtensionContainer::ChunkList& chunks)
{
    for (const SaveExtensionContainer::Chunk& chunk : chunks)
    {
        if ((chunk.type & 0xFFFF0000) != SaveExtensionChunkIds::TerrainEditsFamily || chunk.version != kChunkVersion || chunk.flags)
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
        while (std::any_of(s_saved.begin(), s_saved.end(), [number](const auto& level) { return level.second.number == number; }))
            ++number;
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

// `ops`: a list of { op, x, y, z, to_x, to_y, to_z, size_x, size_y, size_z, box, heading, edge, value, strength, wave,
// seed, material }; nil for a mistake, with a line in the log, or { removed, added, of = { material = m3 } }.
luabind::object ScriptEdit(lua_State* L, luabind::object ops)
{
    CVoxelTerrain* terrain = terrain_of_level();
    if (!terrain || luabind::type(ops) != LUA_TTABLE)
        return luabind::object();
    xr_vector<vox_op> list;
    ops.push(L);
    const int table = lua_gettop(L);
    pcstr wrong = nullptr;
    const auto number = [&](pcstr key, float other) {
        lua_getfield(L, -1, key);
        const float value = lua_isnumber(L, -1) ? float(lua_tonumber(L, -1)) : other;
        lua_pop(L, 1);
        if (!_valid(value))
            wrong = key;
        return value;
    };
    for (int i = 1; !wrong; ++i)
    {
        lua_rawgeti(L, table, i);
        if (!lua_istable(L, -1))
            break;
        vox_op op{};
        lua_getfield(L, -1, "op");
        const pcstr kind = lua_tostring(L, -1);
        const auto known = std::find_if(std::begin(kOps), std::end(kOps), [&](const auto& o) { return kind && 0 == xr_strcmp(o.name, kind); });
        lua_pop(L, 1);
        if (known == std::end(kOps))
        {
            wrong = "op";
            break;
        }
        op.kind = known->kind;
        lua_getfield(L, -1, "box");
        op.shape = lua_toboolean(L, -1) ? VOX_RECT : VOX_ROUND;
        lua_pop(L, 1);
        op.a[0] = number("x", 0.f), op.a[1] = number("y", 0.f), op.a[2] = number("z", 0.f);
        op.b[0] = number("to_x", op.a[0]), op.b[1] = number("to_y", op.a[1]), op.b[2] = number("to_z", op.a[2]);
        op.size[0] = number("size_x", 1.f), op.size[1] = number("size_y", op.size[0]), op.size[2] = number("size_z", op.size[0]);
        op.heading = number("heading", 0.f), op.edge = number("edge", 0.f), op.value = number("value", 0.f);
        op.strength = number("strength", 1.f), op.wave = number("wave", 4.f), op.seed = u32(number("seed", 0.f));
        op.material = VOX_NO_MATERIAL;
        lua_getfield(L, -1, "material");
        if (const pcstr name = lua_tostring(L, -1))
        {
            const auto& materials = terrain->Materials();
            const auto it = std::find_if(materials.begin(), materials.end(), [name](const CVoxelTerrain::Material& m) { return m.name == name; });
            if (it == materials.end())
                wrong = "material";
            else
                op.material = u32(it - materials.begin());
        }
        lua_pop(L, 2);
        list.push_back(op);
    }
    lua_settop(L, table - 1);
    if (wrong)
    {
        Msg("! [voxel terrain] operation %u of a script's edit: [%s] is not one the terrain knows", u32(list.size()) + (xr_strcmp(wrong, "op") ? 0 : 1), wrong);
        return luabind::object();
    }
    vox_edit_info info{};
    if (!list.empty())
        terrain->Edit(list.data(), u32(list.size()), &info);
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

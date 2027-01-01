// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The bytes of the world's records: what a save of the game holds is read into server objects and written again. The
// installation given by --game is only read; its saves are taken from there, or skipped. The file compiles against the
// engine as released too, whose bytes the goldens are.
#include "xrCore/xrCore.h"
#include "xrEngine/stdafx.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrScriptEngine/script_space_forward.hpp"
#include "xrScriptEngine/script_engine.hpp"
class CSE_Abstract;

// The game's headers name their neighbours by the file alone.
#pragma include_alias("xrServer_Objects_ALife.h", "xrGame/alife/xrServer_Objects_ALife.h")
#pragma include_alias("ai_space.h", "xrGame/base/ai_space.h")

#include "xrCore/Compression/rt_compressor.h"
#include "xrCore/Tuning.h"
#include "xrGame/base/xrMessages.h"
#include "xrGame/alife/xrServer_Objects_ALife.h"
#include "xrGame/alife/xrServer_Objects_ALife_Monsters.h"
#include "xrGame/alife/xrServer_Objects_Alife_Smartcovers.h"
#include "xrGame/base/ai_space.h"
#include "xrGame/alife/alife_object_registry.h"

#include "check.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>

namespace
{
// The scripts and the settings of the installation, with an app data of the test's own. Started once: the class
// factory and the script engine live as long as the program.
struct Installation
{
    bool ready{};

    Installation()
    {
        const char* game = tests::game_folder();
        if (!game || !std::filesystem::exists(std::filesystem::path(game) / "database"))
            return;
        const std::filesystem::path own = std::filesystem::temp_directory_path() / "grizzly_tests_world_records";
        std::filesystem::create_directories(own / "appdata");
        const std::string config = (own / "fsgame.ltx").string();
        const std::string root = std::filesystem::absolute(game).string() + "\\";
        std::ofstream(config, std::ios::binary)
            << "$app_data_root$ = false| false| $fs_root$| appdata\\\r\n"
            << "$arch_dir$ = false| false| " << root << "| database\\\r\n"
            << "$arch_dir_config$ = false| false| $arch_dir$| .\\\r\n"
            << "$arch_dir_patches$ = false| false| $arch_dir$| .\\\r\n"
            << "$game_data$ = true| false| $fs_root$| gamedata\\\r\n"
            << "$game_ai$ = true| false| $game_data$| ai\\\r\n"
            << "$game_spawn$ = true| false| $game_data$| spawns\\\r\n"
            << "$game_levels$ = true| false| $game_data$| levels\\\r\n"
            << "$game_meshes$ = true| false| $game_data$| meshes\\\r\n"
            << "$game_anims$ = true| false| $game_data$| anims\\\r\n"
            << "$game_sounds$ = true| false| $game_data$| sounds\\\r\n"
            << "$game_textures$ = true| false| $game_data$| textures\\\r\n"
            << "$game_config$ = true| false| $game_data$| configs\\\r\n"
            << "$level$ = false| false| $game_levels$\r\n"
            << "$game_scripts$ = true| false| $game_data$| scripts\\| *.script\r\n"
            << "$logs$ = false| false| $app_data_root$| logs\\\r\n"
            << "$game_saves$ = false| false| $app_data_root$| savedgames\\\r\n";
        // A script that misses the game around it fails, as it would in the game with this switch, and the test goes on.
        xrDebug::Initialize("-silent_error_mode");
        FS._initialize(config.c_str());

        const auto settings = [](pcstr name)
        {
            string_path path;
            FS.update_path(path, "$game_config$", name);
            return xr_new<CInifile>(path, true, true, false);
        };
        CInifile* system = settings("system.ltx");
        for (pcstr overlay : {"dead_air_x64_ai.ltx", "dead_air_x64_animals.ltx", "dead_air_x64_pda3d_items.ltx",
                 "dead_air_x64_animations.ltx", "dead_air_x64_life.ltx"})
        {
            if (IReader* source = FS.exist("$game_config$", overlay) ? FS.r_open("$game_config$", overlay) : nullptr)
            {
                string_path folder;
                FS.update_path(folder, "$game_config$", "");
                system->xms_load_overlay(source, overlay, folder);
                FS.r_close(source);
            }
        }
        Tuning::Compose(*system);
        pSettings = system;
        pSettingsGrizzly = settings(GRIZZLY_INI_FILE);
        pGameIni = settings("game.ltx");
        Console = xr_new<CConsole>();
        ai();
        if (!GEnv.ScriptEngine)
            return;
        // There is no level and no simulation: whatever the scripts ask of them has no answer. Nothing is
        // left to chance.
        ready = !luaL_dostring(GEnv.ScriptEngine->lua(),
            "local nothing = {__index = function() return function() end end}\n"
            "rawset(_G, 'level', setmetatable({}, nothing))\n"
            "rawset(_G, 'game', setmetatable({CTime = game.CTime}, nothing))\n"
            "rawset(_G, 'alife', function() end)\n"
            "math.random = function(low) return low or 0 end\n");
    }

    static bool start()
    {
        static Installation installation;
        if (!installation.ready)
            tests::skip("no game folder (--game)");
        return installation.ready;
    }
};

// The world part of a save as the game writes it under its compression.
bool read_payload(pcstr name, xr_vector<u8>& payload)
{
    const std::filesystem::path path =
        std::filesystem::path(tests::game_folder()) / "appdata" / "savedgames" / (std::string(name) + ".scop");
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return false;
    const std::string bytes(std::istreambuf_iterator<char>(file), {});
    const auto word = [&bytes](size_t at) { return *reinterpret_cast<const u32*>(bytes.data() + at); };
    if (bytes.size() <= 12 || word(0) != u32(-1))
        return false;
    payload.resize(word(8));
    return rtc_decompress(payload.data(), payload.size(), bytes.data() + 12, bytes.size() - 12) == payload.size();
}

struct Tally
{
    u32 count{};
    size_t bytes{};
    u32 crc{};

    void add(const u8* data, size_t size)
    {
        ++count;
        bytes += size;
        crc = crc32(data, u32(size), crc);
    }
};

std::string text_of(const std::map<std::string, Tally>& tallies)
{
    std::string text;
    for (const auto& [name, tally] : tallies)
    {
        char line[256];
        xr_sprintf(line, "%s: %u, %zu bytes, %08x\n", name.c_str(), tally.count, tally.bytes, tally.crc);
        text += line;
    }
    return text;
}

// The objects of a save's world, each with what it holds.
struct SavedWorld
{
    CALifeObjectRegistry registry{""};

    // False when the installation has no such save.
    bool read(pcstr name)
    {
        xr_vector<u8> payload;
        if (!read_payload(name, payload))
            return tests::skip("the installation has no such save"), false;
        forget_the_last_world();
        IReader source(payload.data(), payload.size());
        registry.load(source);
        join();
        return true;
    }

    // The same, every object on its own.
    void read_one_by_one(xr_vector<u8>& payload)
    {
        forget_the_last_world();
        IReader source(payload.data(), payload.size());
        source.find_chunk(OBJECT_CHUNK_DATA);
        for (u32 left = source.r_u32(); left; --left)
            if (CSE_ALifeDynamicObject* object = CALifeObjectRegistry::get_object(source))
                registry.add(object);
        join();
    }

    // The game starts its scripts anew for every world; here they would write of an object what another world said of its id.
    static void forget_the_last_world()
    {
        CHECK(!luaL_dostring(GEnv.ScriptEngine->lua(), "db.offline_objects = {}"));
    }

    void join()
    {
        for (const auto& [id, object] : registry.objects())
        {
            if (object->ID_Parent == 0xffff)
                continue;
            if (CSE_ALifeDynamicObject* parent = registry.object(object->ID_Parent, true))
                parent->children.push_back(id);
        }
        // How long somebody has been dead is asked of the simulation's clock.
        for (const auto& [id, object] : registry.objects())
            if (CSE_ALifeCreatureAbstract* creature = object->cast_creature_abstract())
                creature->m_game_death_time = 0;
    }

    // (A group lets its members go through the simulation, which is not here: it stays.)
    ~SavedWorld()
    {
        for (const auto& [id, object] : registry.objects())
            if (CSE_Abstract* entity = object; !object->cast_online_offline_group())
                F_entity_Destroy(entity);
        registry.objects().clear();
    }
};

// The world of a save read again and written again: a line per class of objects, and one for the whole chunk with the
// order of its records.
void rewrite(pcstr name)
{
    if (!Installation::start())
        return;
    SavedWorld world;
    if (!world.read(name))
        return;
    CALifeObjectRegistry& registry = world.registry;

    std::map<std::string, Tally> tallies;
    NET_Packet packet;
    for (const auto& [id, object] : registry.objects())
    {
        Tally& tally = tallies[pSettings->r_string(object->s_name, "class")];
        packet.r_pos = 0;
        object->Spawn_Write(packet, TRUE);
        tally.add(packet.B.data, packet.B.count);
        packet.w_begin(M_UPDATE);
        object->UPDATE_Write(packet);
        tally.add(packet.B.data, packet.B.count);
    }
    CMemoryWriter written;
    registry.save(written);
    tallies["(the objects' chunk)"].add(written.pointer(), written.size());

    tests::golden((std::string("world_records/") + name + ".txt").c_str(), text_of(tallies));
}

// The released engine writes these of a fresh object as the memory was.
void set_what_was_left_to_the_memory(CSE_ALifeDynamicObject* object)
{
    if (auto* creature = smart_cast<CSE_ALifeCreatureAbstract*>(object))
        creature->timestamp = creature->flags = 0;
    if (auto* physic = smart_cast<CSE_ALifeObjectPhysic*>(object))
        physic->m_u8NumItems = 0;
    if (auto* zone = smart_cast<CSE_ALifeAnomalousZone*>(object))
        zone->m_artefact_position_offset = 0;
    if (auto* cover = smart_cast<CSE_SmartCover*>(object))
        cover->m_hold_position_time = 0.f;
}
} // namespace

TEST(world_records, world_of_an_inventory_full_of_items) { rewrite("qa_inv"); }
TEST(world_records, world_of_escape) { rewrite("bugreport_font_0919"); }
TEST(world_records, world_of_pripyat) { rewrite("pripyat"); }

// What the threads read at once is what is read object by object.
TEST(world_records, a_world_read_at_once)
{
    if (!Installation::start())
        return;
    SavedWorld world, slow;
    if (!world.read("pripyat"))
        return;
    xr_vector<u8> payload;
    read_payload("pripyat", payload);
    slow.read_one_by_one(payload);
    CMemoryWriter written, expected;
    world.registry.save(written);
    slow.registry.save(expected);
    CHECK(written.size() == expected.size() && !std::memcmp(written.pointer(), expected.pointer(), written.size()),
        "the worlds are written as %zu and %zu bytes", size_t(written.size()), size_t(expected.size()));
}

// How long the objects of the world take of a load.
TEST(world_records_bench, the_objects_of_a_load)
{
    if (!Installation::start())
        return;
    for (const pcstr name : {"qa_inv", "bugreport_font_0919", "pripyat"})
    {
        xr_vector<u8> payload;
        if (!read_payload(name, payload))
            continue;
        double first = 0., best = 1e9;
        size_t count = 0;
        for (u32 i = 0; i < 5; ++i)
        {
            SavedWorld world;
            IReader source(payload.data(), payload.size());
            const tests::Stopwatch watch;
            world.registry.load(source);
            const double ms = watch.ms();
            if (!i)
                first = ms;
            best = std::min(best, ms);
            count = world.registry.objects().size();
        }
        printf("    %s: %zu objects, %.1f ms the first time, %.1f ms the best of five\n", name, count, first, best);
    }
}

// How long the frame of a save stands still for the objects of the world.
TEST(world_records_bench, the_objects_of_a_save)
{
    if (!Installation::start())
        return;
    for (const pcstr name : {"qa_inv", "bugreport_font_0919", "pripyat"})
    {
        SavedWorld world;
        if (!world.read(name))
            continue;
        double first = 0., best = 1e9;
        for (u32 i = 0; i < 20; ++i)
        {
            CMemoryWriter written;
            const tests::Stopwatch watch;
            world.registry.save(written);
            const double ms = watch.ms();
            if (!i)
                first = ms;
            best = std::min(best, ms);
        }
        printf("    %s: %zu objects, %.1f ms the first time, %.1f ms the best of twenty\n", name,
            world.registry.objects().size(), first, best);
    }
}

// Every class the scripts register, as it is when it is made. A person is left out: who he is, his name, his money and
// what he prefers are drawn as he is made, and the worlds hold many of them.
TEST(world_records, fresh_objects)
{
    if (!Installation::start())
        return;
    std::map<std::string, Tally> tallies;
    std::map<std::string, u32> made;
    // An item without a weight is none the engine can make: a section others are derived from.
    std::set<std::string> items;
    for (const CInifile::Sect* section : pSettings->sections())
    {
        if (pSettings->line_exist(section->Name, "class") && pSettings->line_exist(section->Name, "inv_weight"))
            items.emplace(pSettings->r_string(section->Name, "class"));
    }
    NET_Packet packet;
    for (const CInifile::Sect* section : pSettings->sections())
    {
        if (!pSettings->line_exist(section->Name, "class") || !pSettings->line_exist(section->Name, "$spawn"))
            continue;
        const std::string name = pSettings->r_string(section->Name, "class");
        if (made[name] == 8 || (items.contains(name) && !pSettings->line_exist(section->Name, "inv_weight")))
            continue;
        CSE_Abstract* entity = F_entity_Create(section->Name.c_str(), true);
        CSE_ALifeDynamicObject* object = smart_cast<CSE_ALifeDynamicObject*>(entity);
        if (!object)
            continue;
        ++made[name];
        if (entity->cast_trader_abstract())
        {
            F_entity_Destroy(entity);
            continue;
        }
        set_what_was_left_to_the_memory(object);
        object->ID = 77;
        object->o_Position.set(1.f, 2.f, 3.f);
        Tally& tally = tallies[name];
        packet.r_pos = 0;
        object->Spawn_Write(packet, TRUE);
        tally.add(packet.B.data, packet.B.count);
        packet.w_begin(M_UPDATE);
        object->UPDATE_Write(packet);
        tally.add(packet.B.data, packet.B.count);
        F_entity_Destroy(entity);
    }
    tests::golden("world_records/fresh_objects.txt", text_of(tallies));
}

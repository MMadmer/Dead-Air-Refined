// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The bytes of the world's records: what a save of the game holds is read into server objects and written again. The
// installation given by --game is only read; its saves are taken from there, or skipped.
#include "xrCore/xrCore.h"
#include "xrEngine/stdafx.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrScriptEngine/script_space_forward.hpp"
#include "xrScriptEngine/script_engine.hpp"
class CSE_Abstract;

// The game's headers name their neighbours by the file alone.
#pragma include_alias("xrServer_Objects_ALife.h", "xrServerEntities/xrServer_Objects_ALife.h")
#pragma include_alias("ai_space.h", "xrGame/ai_space.h")

#include "xrCore/Compression/rt_compressor.h"
#include "xrServerEntities/PHNetState.h"
#include "xrServerEntities/xrMessages.h"
#include "xrServerEntities/xrServer_Objects_ALife.h"
#include "xrServerEntities/xrServer_Objects_ALife_Monsters.h"
#include "xrGame/ai_space.h"
#include "xrGame/alife_object_registry.h"
#include "xrGame/save_components.h"
#include "xrGame/save_extension_chunk_ids.h"

#include "check.h"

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
        const std::filesystem::path own = std::filesystem::temp_directory_path() / "grizzly_tests_saves";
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
        FS._initialize(config.c_str());

        const auto settings = [](pcstr name)
        {
            string_path path;
            FS.update_path(path, "$game_config$", name);
            return xr_new<CInifile>(path, true, true, false);
        };
        CInifile* system = settings("system.ltx");
        for (pcstr overlay : {"dead_air_x64_ai.ltx", "dead_air_x64_pda3d_items.ltx", "dead_air_x64_animations.ltx"})
        {
            if (IReader* source = FS.exist("$game_config$", overlay) ? FS.r_open("$game_config$", overlay) : nullptr)
            {
                string_path folder;
                FS.update_path(folder, "$game_config$", "");
                system->xms_load_overlay(source, overlay, folder);
                FS.r_close(source);
            }
        }
        pSettings = system;
        pSettingsGrizzly = settings(GRIZZLY_INI_FILE);
        pGameIni = settings("game.ltx");
        Console = xr_new<CConsole>();
        // A script that misses the game around it fails, as it would in the game with this switch, and the test goes on.
        xrDebug::Initialize("-silent_error_mode");
        ai();
        if (!GEnv.ScriptEngine)
            return;
        // There is no level and no simulation: whatever the scripts ask of them has no answer.
        ready = !luaL_dostring(GEnv.ScriptEngine->lua(),
            "local nothing = {__index = function() return function() end end}\n"
            "rawset(_G, 'level', setmetatable({}, nothing))\n"
            "rawset(_G, 'game', setmetatable({CTime = game.CTime}, nothing))\n"
            "rawset(_G, 'alife', function() end)\n");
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

// The world of a save read again and written again: a line per class of objects, and one for the whole chunk with the
// order of its records.
void rewrite(pcstr name)
{
    if (!Installation::start())
        return;
    xr_vector<u8> payload;
    if (!read_payload(name, payload))
        return tests::skip("the installation has no such save");

    CALifeObjectRegistry registry("");
    IReader source(payload.data(), payload.size());
    registry.load(source);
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

    tests::golden((std::string("saves/") + name + ".txt").c_str(), text_of(tallies));
    // (A group lets its members go through the simulation, which is not here: it stays.)
    for (const auto& [id, object] : registry.objects())
        if (CSE_Abstract* entity = object; !object->cast_online_offline_group())
            F_entity_Destroy(entity);
    registry.objects().clear();
}
} // namespace

TEST(saves, world_of_an_inventory_full_of_items) { rewrite("qa_inv"); }
TEST(saves, world_of_escape) { rewrite("bugreport_font_0919"); }
TEST(saves, world_of_pripyat) { rewrite("pripyat"); }

// What an object keeps beside the base game's record is its own while it is there, waits for it while it is away, and
// is taken by no other object. What this build cannot read stays as it was.
TEST(saves, a_component_belongs_to_its_object)
{
    using namespace SaveComponents;
    struct Tank final : State
    {
        float fuel{40.f};
        void save_state(Writer& record) const override { record.write(fuel); }
        void load_state(Reader& record, u16) override
        {
            const float value = record.read<float>();
            if (record.good())
                fuel = value;
        }
    };
    const auto save = [] {
        SaveExtensionGameplay::ChunkMutationList mutations;
        SaveComponents::capture(mutations);
        SaveExtensionContainer::ChunkList chunks;
        CHECK(SaveExtensionGameplay::apply_mutations(chunks, std::move(mutations)));
        return chunks;
    };

    clear();
    CHECK(save().empty());

    SaveExtensionContainer::ChunkList chunks;
    {
        Tank first, second;
        attach(Vehicle, 7, "vehicle_niva", first);
        attach(Vehicle, 9, "vehicle_btr", second);
        CHECK(first.fuel == 40.f);
        first.fuel = 12.5f;
        second.fuel = 3.f;
        detach(first);
        first.fuel = 1.f;
        chunks = save();
        forget(9);
        detach(second);
    }
    CHECK(chunks.size() == 1 && chunks.front().type == (SaveExtensionChunkIds::ComponentFamily | 1));
    CHECK(save().front().payload.size() < chunks.front().payload.size());

    clear();
    stage(chunks);
    CHECK(save().front().payload == chunks.front().payload);
    Tank same, other;
    attach(Vehicle, 7, "vehicle_niva", same);
    attach(Vehicle, 9, "vehicle_niva", other);
    CHECK(same.fuel == 12.5f);
    CHECK(other.fuel == 40.f);

    // The first record's version: behind the count, the object and the section.
    SaveExtensionContainer::ChunkList later = chunks;
    later.front().payload[sizeof(u32) + sizeof(u16) + sizeof(u32)] = 200;
    clear();
    stage(later);
    Tank older;
    attach(Vehicle, 7, "vehicle_niva", older);
    CHECK(older.fuel == 40.f);
    older.fuel = 5.f;
    CHECK(save().front().payload == later.front().payload);

    for (size_t size = 0; size < chunks.front().payload.size(); ++size)
    {
        SaveExtensionContainer::ChunkList cut = chunks;
        cut.front().payload.resize(size);
        clear();
        stage(cut);
        CHECK(save().empty());
    }
    clear();
}

// The parts of a saved body stand to each other as they stood, wherever it is put, in memory and in its record.
TEST(saves, a_body_is_moved_as_a_whole)
{
    const auto pose_of = [](const SPHNetState& bone) {
        Fmatrix pose;
        pose.mk_xform(bone.quaternion, bone.position);
        return pose;
    };
    const auto same = [](const Fmatrix& a, const Fmatrix& b, float tolerance) {
        return a.i.similar(b.i, tolerance) && a.j.similar(b.j, tolerance) && a.k.similar(b.k, tolerance) &&
            a.c.similar(b.c, tolerance);
    };

    SPHBonesData body;
    for (const Fvector& place : {Fvector{120.f, 3.f, -40.f}, Fvector{121.5f, 2.6f, -38.f}, Fvector{118.f, 2.5f, -41.f}})
    {
        SPHNetState bone{};
        Fmatrix pose;
        pose.setHPB(place.x, 0.2f, -0.1f * place.y);
        bone.position = place;
        bone.quaternion.set(pose);
        body.bones.push_back(bone);
    }
    const PHNETSTATE_VECTOR before = body.bones;

    Fmatrix motion;
    motion.setHPB(2.1f, 0.f, 0.f);
    motion.c.set(-300.f, 12.f, 75.f);
    body.move(motion);

    NET_Packet record;
    record.w_begin(0);
    const u32 start = record.B.count;
    body.net_Save(record);
    record.r_seek(start);
    SPHBonesData loaded;
    loaded.net_Load(record);
    CHECK(loaded.bones.size() == before.size());
    for (size_t i = 0; i < before.size(); ++i)
    {
        Fmatrix expected = pose_of(before[i]);
        expected.mulA_43(motion);
        CHECK(same(expected, pose_of(body.bones[i]), 0.001f));
        CHECK(same(expected, pose_of(loaded.bones[i]), 0.03f));
    }
}

// What an object that is not in the save held goes with all it held itself; the rest stays.
TEST(saves, the_held_of_a_lost_object_go_with_it)
{
    if (!Installation::start())
        return;
    constexpr u16 none = 0xffff;
    CALifeObjectRegistry registry("");
    for (const auto& [id, parent] : {std::pair<u16, u16>{1, none}, {2, 1}, {3, 99}, {4, 5}, {5, 3}, {6, 2}, {7, 99}})
    {
        CSE_Abstract* entity = F_entity_Create("bread");
        entity->ID = id;
        entity->ID_Parent = parent;
        registry.add(smart_cast<CSE_ALifeDynamicObject*>(entity));
    }
    CHECK(registry.remove_orphans() == 4);
    CHECK(registry.remove_orphans() == 0);
    CHECK(registry.objects().size() == 3);
    for (const u16 id : {1, 2, 6})
        CHECK(registry.object(id, true));
    for (const auto& [id, object] : registry.objects())
    {
        CSE_Abstract* entity = object;
        F_entity_Destroy(entity);
    }
    registry.objects().clear();
}

// Every class the scripts register, as it is when it is made.
TEST(saves, fresh_objects)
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
        ::Random.seed(1);
        CSE_Abstract* entity = F_entity_Create(section->Name.c_str(), true);
        CSE_ALifeDynamicObject* object = smart_cast<CSE_ALifeDynamicObject*>(entity);
        if (!object)
            continue;
        ++made[name];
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
    tests::golden("saves/fresh_objects.txt", text_of(tallies));
}

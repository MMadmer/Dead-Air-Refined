// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The parts of a save (docs/dead-air/SAVE_COMPATIBILITY.md is the contract; the original game reads what .scop holds): each
// is made of a known state, its bytes are the golden, and a part that is read is written the same.
#include "xrGame/StdAfx.h"

#include "xrGame/level/GameTask.h"
#include "xrGame/base/ai_space.h"
#include "xrGame/alife/alife_object_registry.h"
#include "xrGame/alife/alife_registry_container.h"
#include "xrGame/alife/alife_simulator_header.h"
#include "xrGame/alife/alife_spawn_registry.h"
#include "xrGame/alife/alife_time_manager.h"
#include "xrGame/creature/da_ai_knowledge.h"
#include "xrGame/creature/da_ai_profile.h"
#include "xrGame/creature/da_ai_social.h"
#include "xrGame/alife/game_news.h"
#include "xrGame/base/save_extension_container.h"
#include "xrGame/alife/save_extension_gameplay.h"
#include "xrGame/base/save_transaction_marker.h"
#include "xrGame/base/object_factory.h"
#include "xrGame/alife/xrServer_Objects_ALife_All.h"

#include "check.h"

#include <array>
#include <bit>
#include <cstring>
#include <format>
#include <span>

namespace
{
constexpr char settings[] = R"([script]
current_server_entity_version = 9
[story_ids]
[spawn_story_ids]
[alife]
start_time = 09:30:15
start_date = 01.05.2012
time_factor = 10
normal_time_factor = 12
[box]
$spawn = box
class = O_INVBOX
visual = a_box
cform = skeleton
[rounds]
$spawn = rounds
class = AMMO
visual = some_rounds
cost = 10
inv_weight = 0.5
box_size = 30
[mag]
$spawn = mag
class = AMMO
visual = some_rounds
cost = 10
inv_weight = 0.5
box_size = 30
)";

void start()
{
    static const bool started = [] {
        tests::make_evaluation_functions();
        tests::start_file_system();
        g_object_factory = xr_new<CObjectFactory>();
        tests::set_settings(settings);
        ai();
        return true;
    }();
    (void)started;
}

std::string hex(std::span<const u8> bytes)
{
    std::string text;
    for (const u8 byte : bytes)
        text += std::format("{:02x}", byte);
    return text;
}

// One line for a chunk: its id, its size and its bytes.
std::string chunks(const CMemoryWriter& written)
{
    std::string text;
    IReader file(written.pointer(), written.size());
    while (!file.eof())
    {
        const u32 id = file.r_u32();
        const u32 size = file.r_u32();
        text += std::format("  chunk {:#06x}, {} bytes: {}\n", id, size, hex({static_cast<const u8*>(file.pointer()), size}));
        file.advance(size);
    }
    return text;
}

template <typename Part>
std::string saved(Part& part)
{
    CMemoryWriter file;
    part.save(file);
    return chunks(file);
}

template <typename Part>
void load(Part& part, const CMemoryWriter& written)
{
    IReader file(written.pointer(), written.size());
    part.load(file);
}

template <typename Registry>
void add(CALifeRegistryContainer& container, u16 id, typename Registry::_data data)
{
    container.get<Registry>().add(id, data);
}

// (What it holds of the game's is let go of by the simulator alone, which is not here.)
CALifeRegistryContainer& registries()
{
    CALifeRegistryContainer& made = *xr_new<CALifeRegistryContainer>();
    KnownInfos infos;
    infos.Add("first_info");
    infos.Add("second_info");
    add<CInfoPortionRegistry>(made, 0, infos);
    made.get<Relations>().set_person(0, 7, -1000);
    made.get<Relations>().set_community(2, 0, 500);
    GAME_NEWS_DATA news;
    news.m_type = GAME_NEWS_DATA::eTalk;
    news.news_caption = "a_caption";
    news.news_text = "a_text";
    news.texture_name = "a_texture";
    news.receive_time = 0x1122334455667788;
    NewsLog log;
    log.Add(news);
    add<CGameNewsRegistry>(made, 0, log);
    int character = 1;
    made.get<CSpecificCharacterRegistry>().add("a_character", character);
    add<CMapLocationRegistry>(made, 0, {});

    const SGameTaskKey task(xr_new<CGameTask>());
    CGameTask& t = *task.game_task;
    t.m_ID = "a_task";
    t.SetType_script(eTaskTypeAdditional);
    t.m_Title = "a_title";
    t.m_Description = "a_description";
    t.m_icon_texture_name = "an_icon";
    t.m_map_hint = "a_hint";
    t.m_map_location = "a_spot";
    t.m_map_object_id = 5;
    t.m_priority = 6;
    t.m_ReceiveTime = 1;
    t.m_FinishTime = 2;
    t.m_TimeToComplete = 3;
    t.m_timer_finish = 4;
    add<CGameTaskRegistry>(made, 0, {task});
    g_active_task_id[eTaskTypeStoryline] = "an_active_task";

    SStatSectionData statistics;
    statistics.key = "a_section";
    SStatDetailBData detail;
    detail.key = "a_detail";
    detail.int_count = 3;
    detail.int_points = 30;
    detail.str_value = "a_value";
    statistics.data = {detail};
    add<CActorStatisticRegistry>(made, 0, {statistics});
    return made;
}

template <typename Entity>
Entity& object(const char* section, u16 id)
{
    Entity& made = *smart_cast<Entity*>(F_entity_Create(section));
    made.ID = id;
    made.set_name_replace(std::format("object_{}", id).c_str());
    made.o_Position.set(1.f, 2.f, 3.f);
    made.m_tGraphID = 4;
    made.m_tNodeID = 5;
    made.m_story_id = 6;
    return made;
}

// The record of one object in a save: its spawn packet and its update packet, each behind its length.
std::string record_of(CSE_ALifeDynamicObject& object)
{
    CALifeObjectRegistry& alone = *xr_new<CALifeObjectRegistry>("alife");
    alone.add(&object);
    CMemoryWriter written;
    alone.save(written);
    constexpr size_t head = 3 * sizeof(u32); // the chunk's id and its size, the number of the objects
    return {reinterpret_cast<pcstr>(written.pointer()) + head, written.size() - head};
}

CSE_ALifeItemAmmo* rounds_of(std::string record)
{
    IReader file(record.data(), record.size());
    return smart_cast<CSE_ALifeItemAmmo*>(CALifeObjectRegistry::get_object(file));
}

struct SpawnPoints : CALifeSpawnRegistry
{
    SpawnPoints() : CALifeSpawnRegistry("alife") {}
    using CALifeSpawnRegistry::load_spawns;
};

SaveExtensionContainer::Chunk chunk(u32 type, u16 version, u16 flags, std::initializer_list<u8> payload)
{
    SaveExtensionContainer::Chunk made;
    made.type = type;
    made.version = version;
    made.flags = flags;
    made.payload.assign(payload.begin(), payload.end());
    return made;
}
} // namespace

TEST(save_parts, what_the_world_is_written_as)
{
    start();
    CALifeSimulatorHeader header("alife");
    CALifeTimeManager time("alife");
    CALifeRegistryContainer& made = registries();
    CMemoryWriter written;
    made.save(written);

    std::string text = "header\n" + saved(header) + "time\n" + saved(time) + "registries\n" + chunks(written) + "nothing in the registries\n";
    CALifeRegistryContainer& empty = *xr_new<CALifeRegistryContainer>();
    g_active_task_id[eTaskTypeStoryline] = nullptr;
    text += saved(empty);

    // A box with rounds in it, more rounds on the ground and those that are not to be saved.
    CALifeObjectRegistry& objects = *xr_new<CALifeObjectRegistry>("alife");
    auto& box = object<CSE_ALifeInventoryBox>("box", 300);
    auto& inside = object<CSE_ALifeItemAmmo>("rounds", 2);
    auto& outside = object<CSE_ALifeItemAmmo>("rounds", 9);
    auto& unsaved = object<CSE_ALifeItemAmmo>("rounds", 4);
    inside.ID_Parent = box.ID;
    box.children.push_back(inside.ID);
    unsaved.m_flags.set(CSE_ALifeObject::flCanSave, FALSE);
    for (CSE_ALifeDynamicObject* each : {static_cast<CSE_ALifeDynamicObject*>(&box), static_cast<CSE_ALifeDynamicObject*>(&inside),
             static_cast<CSE_ALifeDynamicObject*>(&outside), static_cast<CSE_ALifeDynamicObject*>(&unsaved)})
        objects.add(each);
    CMemoryWriter world;
    objects.save(world);
    text += "objects\n" + chunks(world);

    // No spawn file is read: the name and the GUID are empty, and no spawn has news.
    static CALifeSpawnRegistry spawns("alife");
    text += "spawns\n" + saved(spawns);
    tests::golden("save_parts/world.txt", text);

    CALifeObjectRegistry& read = *xr_new<CALifeObjectRegistry>("alife");
    load(read, world);
    CHECK(read.objects().size() == 3, "%zu objects read", read.objects().size());
    CHECK(read.object(inside.ID, true) && read.object(inside.ID, true)->ID_Parent == box.ID, "what is in the box stays in it");
}

TEST(save_parts, a_part_read_is_written_the_same)
{
    start();
    CALifeTimeManager time("alife"), time_read("alife");
    time.change_game_time(3600 * 1000);
    CMemoryWriter written;
    time.save(written);
    load(time_read, written);
    CHECK(saved(time_read) == saved(time), "the time of the world");
}

// A factor is held over the usual one until it is let go, whatever ends first; the save keeps the one that runs.
TEST(save_parts, a_time_factor_is_held_over_the_usual_one)
{
    start();
    CALifeTimeManager time("alife");
    time.hold_time_factor("storm", time.time_factor());
    time.set_time_factor(20.f);
    time.hold_time_factor("surge", time.time_factor());
    time.set_time_factor(30.f);
    time.set_usual_time_factor(4.f);
    CHECK(time.time_factor() == 30.f && time.usual_time_factor() == 4.f);

    CMemoryWriter written;
    time.save(written);
    CALifeTimeManager time_read("alife");
    load(time_read, written);
    CHECK(time_read.time_factor() == 30.f);

    time.release_time_factor("storm");
    CHECK(time.time_factor() == 30.f);
    time.set_game_time(time.start_game_time() + 1000);
    time.release_time_factor("surge");
    CHECK(time.time_factor() == 4.f && time.game_time() == time.start_game_time() + 1000);
}

// More objects than one thread takes at a time.
TEST(save_parts, a_world_read_is_written_the_same)
{
    start();
    CALifeObjectRegistry& made = *xr_new<CALifeObjectRegistry>("alife");
    for (u16 id = 1; id <= 3000; ++id)
    {
        if (id % 3 == 0)
        {
            made.add(&object<CSE_ALifeInventoryBox>("box", id));
            continue;
        }
        auto& rounds = object<CSE_ALifeItemAmmo>("rounds", id);
        rounds.a_elapsed = u16(id % 31);
        made.add(&rounds);
    }
    CMemoryWriter written, again;
    made.save(written);
    CALifeObjectRegistry& read = *xr_new<CALifeObjectRegistry>("alife");
    load(read, written);
    read.save(again);
    CHECK(read.objects().size() == 3000, "%zu objects read", read.objects().size());
    CHECK(chunks(again) == chunks(written), "the objects are written as they were read");
}

TEST(save_parts, a_record_its_class_cannot_read)
{
    start();
    auto& rounds = object<CSE_ALifeItemAmmo>("rounds", 7);
    rounds.a_elapsed = 12;
    const std::string whole = record_of(rounds);
    const CSE_ALifeItemAmmo* read = rounds_of(whole);
    CHECK(read && read->ID == 7 && read->a_elapsed == 12, "a whole record is read");

    std::string unknown = whole;
    unknown.replace(unknown.find("rounds"), 6, "absent");
    CHECK(!rounds_of(unknown), "an object of a section the game lacks is left out");

    // The update packet - its length, its id, the number of physical items, the rounds - without its last byte.
    std::string cut = whole;
    cut.pop_back();
    cut[cut.size() - 6] = 4;
    cut.back() = 0x1f;
    read = rounds_of(cut);
    CHECK(read && read->ID == 7 && read->a_elapsed == 12, "an object with another class's update is made from its spawn data");

    std::string other = record_of(object<CSE_ALifeInventoryBox>("box", 8));
    other.replace(other.find("box"), 3, "mag");
    CHECK(!rounds_of(other), "an object with another class's spawn data is left out");

    // The spawn packet's length, its id, the section.
    std::string nameless = whole;
    nameless[sizeof(u16)] ^= 0x40;
    CHECK(!rounds_of(nameless), "a spawn packet of another kind is no object");
    std::string without_update = whole;
    const size_t spawn = *reinterpret_cast<const u16*>(whole.data());
    without_update[sizeof(u16) + spawn + sizeof(u16)] ^= 0x40;
    read = rounds_of(without_update);
    CHECK(read && read->a_elapsed == 12, "an object with no update is made from its spawn data");
    for (u16 size = 0; size < spawn; ++size)
    {
        std::string cut_spawn = whole;
        cut_spawn.erase(sizeof(u16) + size, spawn - size);
        std::memcpy(cut_spawn.data(), &size, sizeof(size));
        CHECK(!rounds_of(cut_spawn), "spawn data cut to %u bytes", size);
    }
}

// The number of an object is what its place in the world and its children go by.
TEST(save_parts, objects_of_one_number)
{
    start();
    const std::string rounds = record_of(object<CSE_ALifeItemAmmo>("rounds", 7));
    const std::string last = record_of(object<CSE_ALifeInventoryBox>("box", 8));
    const std::string other = record_of(object<CSE_ALifeItemAmmo>("mag", 9));
    // Behind the name: two bytes, the place and the angles, the time of a respawn.
    const size_t number = other.find("object_9") + sizeof("object_9") + 2 * sizeof(u8) + 2 * sizeof(Fvector) + sizeof(u16);
    const auto with_number = [&](const u16 id) {
        std::string record = other;
        std::memcpy(record.data() + number, &id, sizeof(id));
        return record;
    };
    const CSE_ALifeItemAmmo* const moved = rounds_of(with_number(10));
    CHECK(moved && moved->ID == 10);

    CMemoryWriter world;
    world.open_chunk(OBJECT_CHUNK_DATA);
    world.w_u32(4);
    for (const std::string& record : {rounds, with_number(7), with_number(u16(-1)), last})
        world.w(record.data(), record.size());
    world.close_chunk();
    CALifeObjectRegistry& read = *xr_new<CALifeObjectRegistry>("alife");
    IReader file(world.pointer(), world.size());
    CHECK(read.load(file) == 2, "the second of a number and the one without are left out");
    CHECK(read.objects().size() == 2 && read.object(8, true));
    CHECK(read.object(7, true) && !xr_strcmp(read.object(7, true)->s_name, "rounds"), "the first keeps its number");
}

TEST(save_parts, the_points_of_a_spawn_file)
{
    start();
    constexpr u16 count = 1000;
    CMemoryWriter file;
    file.open_chunk(1);
    for (u16 index = 0; index < count; ++index)
    {
        auto& rounds = object<CSE_ALifeItemAmmo>("rounds", index);
        rounds.a_elapsed = u16(index % 31);
        const std::string record = record_of(rounds);
        const size_t spawn = sizeof(u16) + *reinterpret_cast<const u16*>(record.data());
        file.open_chunk(index);
        file.open_chunk(0);
        file.w_u16(u16(index * 2 + 1));
        file.close_chunk();
        file.open_chunk(1);
        file.open_chunk(0);
        file.w(record.data(), spawn);
        file.close_chunk();
        file.open_chunk(1);
        file.w(record.data() + spawn, record.size() - spawn);
        file.close_chunk();
        file.close_chunk();
        file.close_chunk();
    }
    file.close_chunk();
    // The first point brings two others.
    file.open_chunk(2);
    file.w_u16(1);
    file.w_u32(2);
    file.w_u16(3);
    file.w_float(.25f);
    file.w_u16(5);
    file.w_float(.75f);
    file.close_chunk();

    SpawnPoints& read = *xr_new<SpawnPoints>();
    IReader bytes(file.pointer(), file.size());
    read.load_spawns(bytes);
    const auto& points = read.spawns();
    CHECK(points.vertex_count() == count && points.edge_count() == 2, "%u points and %u links", points.vertex_count(),
        points.edge_count());
    u32 right = 0;
    for (u16 index = 0; index < count; ++index)
    {
        const auto* point = points.vertex(u16(index * 2 + 1));
        const auto* rounds = point ? smart_cast<CSE_ALifeItemAmmo*>(&point->data()->object()) : nullptr;
        right += rounds && rounds->ID == index && rounds->a_elapsed == index % 31;
    }
    CHECK(right == count, "%u points hold the entity of their record", right);
    const auto* link = points.edge(1, 5);
    CHECK(link && link->weight() == .75f, "a link and its weight");
}

TEST(save_parts, the_extension_file)
{
    using namespace SaveExtensionContainer;
    std::string text;
    for (const u32 id : SaveExtensionChunkIds::registered)
    {
        text += std::format("chunk {:#010x} ", id);
        for (const u8 letter : std::bit_cast<std::array<u8, 4>>(id))
            text += letter > ' ' && letter < 0x7f ? char(letter) : '.';
        text += '\n';
    }

    Binding binding;
    binding.saveId = 0x1122334455667788;
    binding.sourceSize = 1000;
    binding.compressedSize = 500;
    const u8 scop[] = {1, 2, 3}, scoc[] = {4, 5};
    binding.scop = make_signature(scop);
    binding.scoc = make_signature(scoc);
    ChunkList list;
    list.push_back(chunk(SaveExtensionChunkIds::ActorAdrenaline, 1, 0, {1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0x80, 0x3f}));
    list.push_back(chunk(0x584D0001, 1, 0, {'a', 'b', 'c'}));
    list.push_back(chunk(0x12345678, 7, 0, {}));
    xr_vector<u8> bytes;
    CHECK(build(binding, list, bytes), "a sound list of chunks is a file");
    text += std::format("file, {} bytes: {}\n", bytes.size(), hex(bytes));

    xr_vector<u8> marker;
    SaveTransactionMarker::build({binding.saveId, SaveTransactionMarker::customDataExpected | SaveTransactionMarker::previousMainPresent}, marker);
    text += std::format("marker, {} bytes: {}\n", marker.size(), hex(marker));
    tests::golden("save_parts/extension.txt", text);

    Container read;
    CHECK(load(bytes, binding.scop, binding.scoc, read) == LoadResult::Valid, "the file is read");
    CHECK(read.chunks.size() == 3 && read.binding.saveId == binding.saveId && read.binding.sourceSize == 1000, "%zu chunks", read.chunks.size());
    xr_vector<u8> again;
    CHECK(build(read.binding, read.chunks, again) && again == bytes, "what is read is written the same, the chunks nobody knows among it");
    CHECK(load(bytes, binding.scoc, binding.scoc, read) == LoadResult::SignatureMismatch, "the file of another save is refused");

    // A file that was cut is refused; of one that was changed no chunk is taken for a sound one.
    for (size_t size = 0; size < bytes.size(); ++size)
        CHECK(load(std::span(bytes).first(size), binding.scop, binding.scoc, read) == LoadResult::Invalid, "cut to %zu bytes", size);
    for (size_t at = 0; at < bytes.size(); ++at)
    {
        xr_vector<u8> changed = bytes;
        changed[at] ^= 0x10;
        CHECK(load(changed, binding.scop, binding.scoc, read) != LoadResult::Valid || read.skippedChunks, "byte %zu changed", at);
    }
}

// The records of the NPCs are written of living ones; what is read of them has one size.
TEST(save_parts, the_records_of_the_npcs_have_one_size)
{
    const auto payload_of = [](size_t size, u8 fill) {
        xr_vector<u8> payload(4 + size, fill);
        payload[0] = 1, payload[1] = payload[2] = payload[3] = 0;
        return payload;
    };
    CHECK(DaAi::Know::stage(payload_of(32, 1)) && !DaAi::Know::stage(payload_of(31, 1)) && !DaAi::Know::stage(payload_of(33, 1)), "a belief is 32 bytes");
    CHECK(DaAi::Traits::stage(payload_of(7, 1)) && !DaAi::Traits::stage(payload_of(6, 1)) && !DaAi::Traits::stage(payload_of(8, 1)), "a trait is 7 bytes");
    CHECK(DaAi::Social::stage(payload_of(12, 1)) && !DaAi::Social::stage(payload_of(11, 1)) && !DaAi::Social::stage(payload_of(13, 1)), "a manner is 12 bytes");
    SaveExtensionGameplay::clear_state();
}

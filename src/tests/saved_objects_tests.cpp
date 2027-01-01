// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What becomes of an object between a save and a load: its state beside the base game's record, its body on another
// place, and those an object that is gone has left behind.
#include "xrGame/StdAfx.h"

#include "xrGame/base/ai_space.h"
#include "xrPhysics/PHNetState.h"
#include "xrGame/base/object_factory.h"
#include "xrGame/alife/xrServer_Objects_ALife.h"
#include "xrGame/alife/xrServer_Objects_ALife_Monsters.h"
#include "xrGame/alife/xrServer_Objects_Alife_Smartcovers.h"
#include "xrGame/player/Actor.h"
#include "xrGame/player/LessonsTold.h"
#include "xrInterface/Model/Lessons.h"
#include "xrGame/item/ActorHelmet.h"
#include "xrGame/item/Artefact.h"
#include "xrGame/item/Weapon.h"
#include "xrGame/item/WeaponMagazined.h"
#include "xrGame/item/WeaponMagazinedWGrenade.h"
#include "xrGame/item/eatable_item.h"
#include "xrGame/alife/alife_object_registry.h"
#include "xrGame/alife/save_components.h"
#include "xrGame/base/save_extension_chunk_ids.h"
#include "xrGame/alife/save_extension_gameplay.h"
#include "xrGame/alife/saved_value.h"

#include "check.h"

#include <algorithm>
#include <cstring>
#include <format>
#include <initializer_list>
#include <optional>
#include <string>
#include <utility>

namespace
{
// Everything a server object is made of, without the game: its settings, and the scripts' machine its class is asked of.
void start()
{
    static const bool started = [] {
        tests::make_evaluation_functions();
        tests::start_file_system();
        g_object_factory = xr_new<CObjectFactory>();
        tests::set_settings(R"([story_ids]
[spawn_story_ids]
[a_zone]
class = SPACE_RS
[an_anomaly]
class = Z_MBALD
[a_phantom]
class = AI_PHANT
ef_creature_type = 0
[a_thing]
class = O_PHYSIC
[a_cover]
class = SMRTCOVR
enter_min_enemy_distance = 1
exit_min_enemy_distance = 1
is_combat_cover = true
)");
        ai();
        return true;
    }();
    (void)started;
}

constexpr u16 NobodysObject = 0xffff;

// A world of bare zones, each with its id and its owner's.
struct World
{
    CALifeObjectRegistry objects{""};

    World(std::initializer_list<std::pair<u16, u16>> zones)
    {
        start();
        for (const auto& [id, parent] : zones)
        {
            CSE_ALifeDynamicObject* object = xr_new<CSE_ALifeSpaceRestrictor>("a_zone");
            object->ID = id;
            object->ID_Parent = parent;
            objects.add(object);
        }
    }
    ~World()
    {
        for (const auto& [id, object] : objects.objects())
        {
            CSE_Abstract* entity = object;
            F_entity_Destroy(entity);
        }
        objects.objects().clear();
    }
};
} // namespace

// The records of the kinds of objects, as the released engine writes them.
TEST(saved_objects, the_records_beside_the_objects)
{
    using namespace SaveExtensionGameplay;
    constexpr u32 section = 0x1a2b3c4d;
    ObjectRecords records;
    records.weapons = {{0x0102, 0, section, u32(eWeaponConditionExtendedSaveMask)},
        {0x0203, 0, ~section, u32(eWeaponConditionChamberCycle)}};
    records.fouling = {{0x0102, 0, section, 1, 2, 3, 4}, {0x0203, 0, ~section, 0, 0, 0xffff, 0}};
    records.actors = {{section, 12.5f, 0}};
    records.helmets = {{0x0304, 0, section}, {0x0305, 600, ~section}};
    SArtefactOverrideSaveState artefact{
        .sectionChecksum = section, .changedMask = 0b1000000000000101, .objectId = 0x0405};
    for (u32 i = 0; i < artefactOverrideValueCount; ++i)
        artefact.values[i] = 0.5f * float(i) - 1.f;
    records.artefacts = {artefact};

    ChunkMutationList mutations;
    CHECK(encode(records, mutations));
    std::string text;
    for (const ChunkMutation& change : mutations)
    {
        text += std::format("{:#010x} version {}{}: ", change.chunk.type, change.chunk.version, change.erase ? ", none" : "");
        for (const u8 byte : change.chunk.payload)
            text += std::format("{:02x}", byte);
        text += '\n';
    }
    tests::golden("saved_objects/records.txt", text);

    SaveExtensionContainer::ChunkList chunks;
    CHECK(apply_mutations(chunks, std::move(mutations)) && chunks.size() == 5);
    xr_vector<SWeaponExtendedSaveState> weapons;
    const auto* chunk = SaveExtensionContainer::find_chunk(chunks, SaveExtensionChunkIds::WeaponExtended);
    CHECK(chunk && CWeapon::DecodeExtendedSaveState(chunk->payload, weapons) && weapons.size() == 2 &&
        weapons[1].sectionChecksum == ~section);

    // What nobody holds leaves no chunk, and what is not in order is not written at all.
    mutations.clear();
    CHECK(encode({}, mutations) && apply_mutations(chunks, std::move(mutations)) && chunks.empty());
    std::swap(records.helmets[0], records.helmets[1]);
    mutations.clear();
    CHECK(!encode(records, mutations));
}

// What an object keeps beside the base game's record is its own while it is there, waits for it while it is away, and
// is taken by no other object. What this build cannot read stays as it was, what the world does not hold is not saved.
TEST(saved_objects, a_component_belongs_to_its_object)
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
    const World world{{7, NobodysObject}, {9, NobodysObject}};
    const auto save = [&world] {
        SaveExtensionGameplay::ChunkMutationList mutations;
        SaveComponents::capture(world.objects, mutations);
        SaveExtensionContainer::ChunkList chunks;
        CHECK(SaveExtensionGameplay::apply_mutations(chunks, std::move(mutations)));
        return chunks;
    };

    clear();
    CHECK(save().empty());

    SaveExtensionContainer::ChunkList chunks;
    {
        Tank first, second, strange;
        attach(Vehicle, 7, "vehicle_niva", first);
        attach(Vehicle, 9, "vehicle_btr", second);
        attach(Vehicle, 11, "vehicle_btr", strange);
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
    CHECK(chunks.front().payload.front() == 2);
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

    // One with nothing to say has no record, there or away, and takes none of an earlier one with it.
    struct Silent final : State
    {
        void save_state(Writer&) const override {}
        void load_state(Reader& record, u16) override { record.read<float>(); }
    };
    clear();
    stage(chunks);
    Silent silent;
    attach(Vehicle, 7, "vehicle_niva", silent);
    CHECK(save().front().payload.front() == 1);
    detach(silent);
    CHECK(save().front().payload.front() == 1);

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

// A weapon that has left the level, or gone into a save, comes back with the scope that was on it.
TEST(saved_objects, a_weapon_keeps_the_scope_chosen_for_it)
{
    const ScopeMount mount{};
    WeaponFit three_scopes, one_scope;
    three_scopes.scopes = {&mount, &mount, &mount};
    one_scope.scopes = {&mount};

    const World world{{7, NobodysObject}};
    // The weapon comes to the level, may be given another scope there, and leaves it. Answers the scope it came with.
    const auto visit = [](const WeaponFit& fit, const std::optional<u8> chosen = {}) {
        u8 place = 0;
        ScopeOnWeapon kept(place, fit);
        SaveComponents::attach(SaveComponents::Scope, 7, "wpn_m60", kept);
        const u8 came_with = place;
        place = chosen.value_or(place);
        SaveComponents::detach(kept);
        return came_with;
    };
    const auto saved = [&world] {
        SaveExtensionGameplay::ChunkMutationList mutations;
        SaveComponents::capture(world.objects, mutations);
        SaveExtensionContainer::ChunkList chunks;
        CHECK(SaveExtensionGameplay::apply_mutations(chunks, std::move(mutations)));
        return chunks;
    };

    SaveComponents::clear();
    CHECK(visit(three_scopes) == 0 && saved().empty());
    CHECK(visit(three_scopes, u8(2)) == 0);
    CHECK(visit(three_scopes) == 2);

    const SaveExtensionContainer::ChunkList save = saved();
    CHECK(save.size() == 1 && save.front().type == (SaveExtensionChunkIds::ComponentFamily | SaveComponents::Scope.id));
    SaveComponents::clear();
    SaveComponents::stage(save);
    CHECK(visit(three_scopes) == 2);

    // The list has become shorter; the first scope needs no record.
    CHECK(visit(one_scope) == 0);
    CHECK(saved().empty());
    SaveComponents::clear();
}

// What the entity of a thing has no field for is kept beside it while the thing is away: the uses an eatable has left, the
// mode of fire, the magazine of a weapon with a launcher that is not in use. What is as on a new thing leaves no record.
TEST(saved_objects, a_thing_comes_back_as_it_was_left)
{
    const auto visit = [](const SaveComponents::Component& component, pcstr section, SaveComponents::State& state) {
        SaveComponents::attach(component, 7, section, state);
        SaveComponents::detach(state);
    };
    SaveComponents::clear();

    const u8 most = 4;
    u8 left = most;
    UsesLeft uses(left, most);
    left = 3;
    visit(SaveComponents::Uses, "medkit", uses);
    left = most;
    visit(SaveComponents::Uses, "medkit", uses);
    CHECK(left == 3);
    u8 few = 2;
    const u8 fewer = 2;
    UsesLeft changed(few, fewer);
    visit(SaveComponents::Uses, "medkit", changed);
    CHECK(few == 2, "more uses than the section gives");

    WeaponFit fit;
    fit.fire_modes = {1, 3, -1};
    int mode = 0;
    ChosenFireMode chosen(mode, fit);
    visit(SaveComponents::FireMode, "wpn_ak74", chosen);
    mode = 2;
    visit(SaveComponents::FireMode, "wpn_ak74", chosen);
    CHECK(mode == 0);
    SaveComponents::forget(7);
    mode = 2;
    visit(SaveComponents::FireMode, "wpn_ak74", chosen);
    CHECK(mode == 2, "the last mode, as on a new weapon");

    u8 type = 0;
    xr_vector<CCartridge> rounds(100);
    rounds.back().m_LocalAmmoType = 1;
    MagazineAside aside(type, rounds);
    visit(SaveComponents::SecondMagazine, "wpn_pkm", aside);
    rounds.clear();
    visit(SaveComponents::SecondMagazine, "wpn_pkm", aside);
    CHECK(type == 1 && rounds.size() == 100);
    SaveComponents::clear();
}

// A new game teaches from the beginning, a save knows what its own playthrough has told.
TEST(saved_objects, a_playthrough_keeps_the_lessons_it_has_told)
{
    ui::Lessons& lessons = ui::lessons();
    const World world{{0, NobodysObject}};
    SaveComponents::clear();
    SaveExtensionContainer::ChunkList save;
    {
        lessons.Remember("roll", 1);
        const LessonsTold player(0, "actor");
        CHECK(lessons.Shown().empty());
        lessons.Remember("climb", 2);
        lessons.Learn("torch");
        SaveExtensionGameplay::ChunkMutationList mutations;
        SaveComponents::capture(world.objects, mutations);
        CHECK(SaveExtensionGameplay::apply_mutations(save, std::move(mutations)));
    }
    SaveComponents::clear();
    {
        const LessonsTold another(0, "actor");
        CHECK(lessons.Shown().empty());
    }
    SaveComponents::clear();
    SaveComponents::stage(save);
    {
        const LessonsTold loaded(0, "actor");
        CHECK(lessons.Shown().size() == 2 && lessons.Learnt("torch") && !lessons.Learnt("climb"));
        CHECK(lessons.Shown().front().id == "climb" && lessons.Shown().front().shown == 2);
    }
    SaveComponents::clear();
    lessons.Forget();
}

// Records of any size and version, of components this build knows and of one it does not, come back from a file as they went
// into it; a file with any bit of it changed gives whole records or none.
TEST(saved_objects, records_of_components_survive_a_file)
{
    using namespace SaveComponents;
    const World world{{7, NobodysObject}, {8, NobodysObject}, {9, NobodysObject}};
    u32 state = 1;
    const auto random = [&state](u32 below) {
        state = state * 1664525u + 1013904223u;
        return (state >> 8) % below;
    };
    const auto saved = [&world](SaveExtensionContainer::ChunkList chunks) {
        SaveExtensionGameplay::ChunkMutationList mutations;
        SaveComponents::capture(world.objects, mutations);
        CHECK(SaveExtensionGameplay::apply_mutations(chunks, std::move(mutations)));
        std::ranges::sort(chunks, {}, &SaveExtensionContainer::Chunk::type);
        return chunks;
    };

    for (u32 round = 0; round < 50; ++round)
    {
        SaveExtensionContainer::ChunkList chunks(registered.size() + 1);
        for (size_t i = 0; i < chunks.size(); ++i)
        {
            // The last one is a component of a later game.
            const u16 id = i < registered.size() ? registered[i].id : u16(0x7000);
            chunks[i].type = SaveExtensionChunkIds::ComponentFamily | id;
            chunks[i].version = 1;
            Writer writer(chunks[i].payload);
            writer.write<u32>(3);
            for (const u16 object : {7, 8, 9})
            {
                xr_vector<u8> record(random(40));
                for (u8& byte : record)
                    byte = u8(random(256));
                writer.write(object);
                writer.write(random(0x10000));
                writer.write(u16(1 + random(9)));
                writer.write(u32(record.size()));
                writer.write(std::span<const u8>(record));
            }
        }
        xr_vector<u8> file;
        SaveExtensionContainer::Container read;
        CHECK(SaveExtensionContainer::build({.scop = {.present = true}}, chunks, file));
        CHECK(SaveExtensionContainer::load_detached(file, read) == SaveExtensionContainer::LoadResult::Valid);
        clear();
        stage(read.chunks);
        const SaveExtensionContainer::ChunkList again = saved(read.chunks);
        CHECK(again.size() == chunks.size());
        for (size_t i = 0; i < std::min(again.size(), chunks.size()); ++i)
            CHECK(again[i].type == chunks[i].type && again[i].payload == chunks[i].payload, "round %u, chunk %zu", round, i);

        xr_vector<u8> changed = file;
        changed[random(u32(file.size()))] ^= u8(1 << random(8));
        if (SaveExtensionContainer::load_detached(changed, read) != SaveExtensionContainer::LoadResult::Valid)
            continue;
        clear();
        stage(read.chunks);
        for (const SaveExtensionContainer::Chunk& chunk : saved(read.chunks))
            CHECK(std::ranges::any_of(chunks, [&](const auto& whole) { return whole.payload == chunk.payload; }));
    }
    clear();
}

// The parts of a saved body stand to each other as they stood, wherever it is put, in memory and in its record.
TEST(saved_objects, a_body_is_moved_as_a_whole)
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

namespace
{
// The record of a fresh object that is made in memory full of a byte.
template <typename Object>
std::string fresh_record(pcstr section, int byte)
{
    alignas(64) static std::byte memory[sizeof(Object)];
    std::memset(memory, byte, sizeof(memory));
    Object* object = new (memory) Object(section);
    object->ID = 77;
    NET_Packet packet;
    packet.w_begin(0);
    object->STATE_Write(packet);
    object->UPDATE_Write(packet);
    object->~Object();
    return {reinterpret_cast<const char*>(packet.B.data), packet.B.count};
}
} // namespace

// An object is made whole: nothing of its record is what the memory held before.
TEST(saved_objects, a_fresh_object_owes_nothing_to_the_memory)
{
    start();
    CHECK(fresh_record<CSE_ALifeCreaturePhantom>("a_phantom", 0) ==
        fresh_record<CSE_ALifeCreaturePhantom>("a_phantom", 0xcd));
    CHECK(fresh_record<CSE_ALifeObjectPhysic>("a_thing", 0) == fresh_record<CSE_ALifeObjectPhysic>("a_thing", 0xcd));
    CHECK(fresh_record<CSE_ALifeAnomalousZone>("an_anomaly", 0) == fresh_record<CSE_ALifeAnomalousZone>("an_anomaly", 0xcd));
    CHECK(fresh_record<CSE_SmartCover>("a_cover", 0) == fresh_record<CSE_SmartCover>("a_cover", 0xcd));
}

// What an object that is not in the save held goes with all it held itself; the rest stays.
TEST(saved_objects, the_held_of_a_lost_object_go_with_it)
{
    World world{{1, NobodysObject}, {2, 1}, {3, 99}, {4, 5}, {5, 3}, {6, 2}, {7, 99}};
    CHECK(world.objects.remove_orphans() == 4);
    CHECK(world.objects.remove_orphans() == 0);
    CHECK(world.objects.objects().size() == 3);
    for (const u16 id : {1, 2, 6})
        CHECK(world.objects.object(id, true));
}

TEST(saved_objects, a_number_that_names_nothing_is_the_given_value)
{
    enum Door
    {
        Open,
        Ajar,
        Shut
    };
    for (const Door door : {Open, Ajar, Shut})
        CHECK(saved_value("a door", door, Shut, Open) == door);
    for (const s32 number : {-1, 3, 255, 32767})
        CHECK(saved_value("a door", number, Shut, Ajar) == Ajar, "%d", number);
}

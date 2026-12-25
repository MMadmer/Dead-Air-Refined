// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Whole saves (docs/dead-air/SAVE_COMPATIBILITY.md): what a load says of one that is damaged or whose files are of different
// saves, and what a save and a load cost by their stages. With --game the saves of that installation take part. They are
// only read: what is damaged is a copy in the scratch folder.
#include "xrGame/StdAfx.h"

#include "xrGame/base/save_extension_container.h"
#include "xrGame/alife/save_files.h"
#include "xrGame/alife/saved_group.h"
#include "xrGame/alife/saved_world.h"
#include "xrCore/Platform/Memory.h"

#include "check.h"
#include "made_saves.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <format>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

namespace
{
using namespace SaveFiles;
using SaveExtensionContainer::LoadResult;
using SavedGroups::Obstacle;
using File = std::optional<xr_vector<u8>>;

constexpr pcstr kName = "a save";
constexpr std::array kPartNames{"the world", "the scripts", "the extension"};

struct Save
{
    std::string name;
    std::array<File, 3> files;
    xr_vector<u8> world; // unpacked
};

// The folder of the saves, with nothing in it.
Names new_folder()
{
    tests::start_file_system();
    const std::string folder = FS.get_path("$game_saves$")->m_Path;
    Platform::remove_folder(folder.c_str());
    std::filesystem::create_directories(Platform::native_path(folder.c_str()));
    return Names(folder + kName + ".scop");
}

void put(const Names& names, const Part part, const File& file)
{
    const pcstr path = names[part].c_str();
    if (file)
        CHECK(!Platform::replace_file(path, Platform::bytes_of(*file), false), "%s", path);
    else if (Platform::file_info(path))
        CHECK(Platform::remove_file(path), "%s", path);
}

void put(const Names& names, const Save& save)
{
    for (const Part part : kParts)
        put(names, part, save.files[part]);
}

Save make_save(const u64 id, const u32 objects, const size_t scripts, const size_t extension)
{
    tests::Random random{u32(id)};
    const auto some_bytes = [&](const size_t size) {
        xr_vector<u8> bytes(size);
        for (u8& byte : bytes)
            byte = u8(random.below(3) ? random.below(4) : random.below(256));
        return bytes;
    };
    Save save{std::format("a save made here, of {} objects", objects)};
    save.world = tests::make_world(random, objects, 20).bytes;
    save.files[World] = tests::pack_world(save.world);
    if (scripts)
        save.files[Scripts] = some_bytes(scripts);

    SaveExtensionContainer::ChunkList chunks(2);
    chunks[0].type = SaveExtensionChunkIds::HelmetFilters;
    chunks[0].version = 1;
    chunks[0].payload = some_bytes(extension);
    chunks[1].type = 0x41414141; // of nobody: it is kept as it is
    chunks[1].version = 2;
    chunks[1].payload = some_bytes(extension / 2);
    save.files[Extension] =
        tests::make_extension(id, *save.files[World], scripts ? &*save.files[Scripts] : nullptr, chunks);
    return save;
}

// The paths of the worlds an installation has saved, the largest first; none without --game.
std::vector<std::string> saves_of_the_game()
{
    std::vector<std::string> paths;
    const char* const game = tests::game_folder();
    if (!game)
        return paths;
    const std::string folder = std::string(game) + "\\appdata\\savedgames\\";
    std::vector<Platform::FolderEntry> entries = Platform::folder_entries(folder.c_str());
    std::erase_if(entries, [](const auto& entry) { return entry.folder || !entry.name.ends_with(".scop"); });
    std::ranges::sort(entries, std::greater{}, &Platform::FolderEntry::size);
    for (const Platform::FolderEntry& entry : entries)
        paths.push_back(folder + entry.name);
    return paths;
}

// None: the game itself could not unpack its world.
std::optional<Save> read_save(const std::string& path)
{
    const Names names(path);
    Save save{path.substr(path.rfind('\\') + 1)};
    for (const Part part : kParts)
        if (xr_vector<u8> bytes; SaveFiles::read(names[part], bytes) == Read::Done)
            save.files[part] = std::move(bytes);
    SavedWorld::Packed packed;
    if (!save.files[World] || !SavedWorld::open(*save.files[World], packed))
        return std::nullopt;
    save.world.resize(packed.size);
    return SavedWorld::unpack(packed, save.world.data()) ? std::optional(std::move(save)) : std::nullopt;
}

std::vector<Save> largest_of_the_game(const size_t count)
{
    std::vector<Save> saves;
    for (const std::string& path : saves_of_the_game())
    {
        if (saves.size() == count)
            break;
        if (std::optional<Save> save = read_save(path))
            saves.push_back(std::move(*save));
    }
    return saves;
}

// Every part of the extension that was read is one of the whole file's, and what was left out is counted.
bool is_of(const SaveExtensionContainer::Container& read, const SaveExtensionContainer::Container& whole)
{
    using SaveExtensionContainer::Chunk;
    return read.chunks.size() + read.skippedChunks == whole.chunks.size() &&
        std::ranges::all_of(read.chunks, [&](const Chunk& chunk) {
            return std::ranges::any_of(whole.chunks, [&](const Chunk& other) {
                return other.type == chunk.type && other.version == chunk.version && other.flags == chunk.flags &&
                    other.payload == chunk.payload;
            });
        });
}

// Cuts and changes each file of a save in turn. A load refuses it, or knows that its files do not belong together, or loads
// the parts that are as they were: no byte of the damage is taken for the save's own.
void damage_every_file(const Names& names, const Save& save, const u32 times, tests::Random& random)
{
    put(names, save);
    const auto whole = SavedGroups::take(kName);
    CHECK(whole && SavedGroups::obstacle(*whole) == Obstacle::None, "%s", save.name.c_str());
    if (!whole)
        return;
    for (const Part part : kParts)
    {
        if (!save.files[part] || save.files[part]->empty())
            continue;
        const xr_vector<u8>& file = *save.files[part];
        for (u32 i = 0; i < times; ++i)
        {
            const bool cut = i % 3 == 0;
            // The heads of the files are few bytes and say the most.
            const u32 at = random.below(u32(i % 3 == 1 ? std::min<size_t>(file.size(), 128) : file.size()));
            xr_vector<u8> damaged = file;
            if (cut)
                damaged.resize(at);
            else
                damaged[at] ^= u8(1 + random.below(255));
            put(names, part, damaged);

            const auto group = SavedGroups::take(kName);
            const std::string what =
                std::format("{}: {} {} at {} of {}", save.name, kPartNames[part], cut ? "cut" : "changed", at, file.size());
            CHECK(group, "%s", what.c_str());
            if (!group)
                continue;
            const Obstacle obstacle = SavedGroups::obstacle(*group);
            const bool passes = obstacle == Obstacle::None && group->belongs == LoadResult::Valid;
            switch (part)
            {
            case World:
                // The stream of a world has no sum of its own, so that only the other files tell a changed one.
                CHECK(cut ? obstacle == Obstacle::World : !passes, "%s", what.c_str());
                CHECK(!cut || !SavedWorld::whole(damaged), "%s", what.c_str());
                (void)SavedWorld::read_start(damaged);
                break;
            case Scripts: CHECK(!passes, "%s", what.c_str()); break;
            case Extension:
                CHECK(cut ? obstacle == Obstacle::Extension : !passes || is_of(group->container, whole->container), "%s",
                    what.c_str());
                break;
            }
        }
        put(names, part, file);
    }
    const auto again = SavedGroups::take(kName);
    CHECK(again && SavedGroups::obstacle(*again) == Obstacle::None && again->belongs == whole->belongs, "%s",
        save.name.c_str());
}

// The world without its chunk of this number.
xr_vector<u8> without(const std::span<const u8> world, const u32 number)
{
    CMemoryWriter left;
    IReader file(const_cast<u8*>(world.data()), world.size());
    while (!file.eof())
    {
        const u32 type = file.r_u32(), size = file.r_u32();
        const void* const contents = file.r_view(size);
        if (type != number)
            left.w_chunk(type, const_cast<void*>(contents), size);
    }
    return {left.pointer(), left.pointer() + left.size()};
}
} // namespace

TEST(saves, damage_is_never_taken_for_a_save)
{
    const Names names = new_folder();
    tests::Random random{11};
    for (const Save& save : {make_save(1, 60, 900, 400), make_save(2, 300, 0, 3000)})
    {
        put(names, save);
        const auto group = SavedGroups::take(kName);
        CHECK(group && group->belongs == LoadResult::Valid && SavedWorld::holds(*save.files[World], save.world), "%s",
            save.name.c_str());
        damage_every_file(names, save, 150, random);
    }
}

// The files of three saves in every mixture: only those of one save belong together, and a mixture is loaded without what
// the extension says.
TEST(saves, files_of_different_saves)
{
    const Names names = new_folder();
    const std::array saves{make_save(1, 20, 300, 100), make_save(2, 30, 300, 100), make_save(3, 40, 0, 100)};
    const File none;
    for (const Save& world : saves)
        for (u32 scripts = 0; scripts < saves.size(); ++scripts)
            for (u32 extension = 0; extension <= saves.size(); ++extension)
            {
                const File& scripts_file = saves[scripts].files[Scripts];
                const File& extension_file = extension < saves.size() ? saves[extension].files[Extension] : none;
                put(names, World, world.files[World]);
                put(names, Scripts, scripts_file);
                put(names, Extension, extension_file);
                LoadResult expected = LoadResult::Missing;
                if (extension_file)
                    expected = &saves[extension] == &world && world.files[Scripts] == scripts_file ?
                        LoadResult::Valid : LoadResult::SignatureMismatch;
                const auto group = SavedGroups::take(kName);
                CHECK(group && SavedGroups::obstacle(*group) == Obstacle::None && group->belongs == expected &&
                        group->container.chunks.empty() == (expected != LoadResult::Valid),
                    "%s, scripts %u, extension %u", world.name.c_str(), scripts, extension);
            }
}

// Such a world would end the game after the running one was let go.
TEST(saves, a_world_that_lacks_a_part_is_none)
{
    tests::Random random{3};
    const tests::MadeWorld made = tests::make_world(random, 5, 3);
    const xr_vector<u8>& whole = made.bytes;
    CHECK(SavedWorld::spawn_of(whole) == made.spawn);
    CHECK(without(whole, 77) == whole);
    for (const u32 number :
        {ALIFE_CHUNK_DATA, SPAWN_CHUNK_DATA, OBJECT_CHUNK_DATA, GAME_TIME_CHUNK_DATA, REGISTRY_CHUNK_DATA})
        CHECK(!SavedWorld::spawn_of(without(whole, number)), "chunk %u", number);
    for (size_t size = 0; size < whole.size(); ++size)
        CHECK(!SavedWorld::spawn_of(std::span(whole).first(size)), "cut to %zu bytes", size);

    IReader file(const_cast<u8*>(whole.data()), whole.size());
    CHECK(file.find_chunk(OBJECT_CHUNK_DATA));
    const size_t count = file.tell();
    for (const u32 said : {0u, 4u, 6u, 0x7fffffffu, 0xffffffffu})
    {
        xr_vector<u8> other = whole;
        std::memcpy(other.data() + count, &said, sizeof(said));
        CHECK(!SavedWorld::spawn_of(other), "%u objects in place of 5", said);
    }
    xr_vector<u8> longer = whole;
    ++longer[count + sizeof(u32)]; // the size of the first packet
    CHECK(!SavedWorld::spawn_of(longer));
}

TEST(saves, the_saves_of_a_game_are_taken)
{
    const std::vector<std::string> paths = saves_of_the_game();
    if (paths.empty())
        return tests::skip("--game with saves is needed");
    size_t taken = 0;
    for (const std::string& path : paths)
    {
        const std::optional<Save> save = read_save(path);
        if (!save)
            continue;
        ++taken;
        const std::optional<std::string> spawn = SavedWorld::spawn_of(save->world);
        const std::optional<SavedWorld::Start> start = SavedWorld::read_start(*save->files[World]);
        CHECK(spawn && !spawn->empty(), "%s", save->name.c_str());
        CHECK(start && start->spawn == spawn && !start->actor.empty(), "%s", save->name.c_str());
    }
    printf("    %zu saves of %zu hold a world\n", taken, paths.size());

    const Names names = new_folder();
    tests::Random random{12};
    for (const Save& save : largest_of_the_game(3))
        damage_every_file(names, save, 12, random);
}

namespace
{
// The save of a long game is about this large where no installation is given.
Save made_as_large() { return make_save(9, 12000, 400 * 1024, 200 * 1024); }

double best_ms(const auto& run)
{
    double best = 0.;
    for (int i = 0; i < 7; ++i)
    {
        const tests::Stopwatch watch;
        run();
        const double ms = watch.ms();
        best = i ? std::min(best, ms) : ms;
    }
    return best;
}

void say(const pcstr stage, const double ms, const size_t bytes)
{
    printf("    %-46s %8.2f ms %8.0f MB/s\n", stage, ms, double(bytes) / 1000. / std::max(ms, 1e-6));
}

SaveExtensionContainer::Binding binding_of(const Save& save, const std::span<const u8> packed, const u64 id)
{
    SaveExtensionContainer::Binding binding;
    binding.saveId = id;
    binding.sourceSize = u32(save.world.size());
    binding.compressedSize = u32(packed.size() - SavedWorld::kHeaderSize);
    binding.scop = SaveExtensionContainer::make_signature(packed);
    if (save.files[Scripts])
        binding.scoc = SaveExtensionContainer::make_signature(*save.files[Scripts]);
    return binding;
}

SaveExtensionContainer::ChunkList chunks_of(const Save& save)
{
    SaveExtensionContainer::Container container;
    if (save.files[Extension])
        (void)SaveExtensionContainer::load_detached(*save.files[Extension], container);
    return std::move(container.chunks);
}

// What the writer does after the world was captured, in its order.
void write_save(const Names& names, const Save& save, const SaveExtensionContainer::ChunkList& chunks, const u64 id)
{
    const auto write = [&](const Part part, const std::span<const u8> bytes) {
        CHECK(!write_draft(names.draft(part, id), std::array{Platform::Bytes(bytes)}), "%s", names[part].c_str());
    };
    if (save.files[Scripts])
        write(Scripts, *save.files[Scripts]);
    const SavedWorld::File packed = SavedWorld::pack(save.world);
    write(World, packed);
    CHECK(SavedWorld::holds(packed, save.world));
    xr_vector<u8> extension;
    CHECK(SaveExtensionContainer::build(binding_of(save, packed, id), chunks, extension));
    write(Extension, extension);
    CHECK(!commit(names, {id, save.files[Scripts].has_value()}));
}

// The most memory of its own the program had while this lives, over what it had before.
class MostMemory
{
public:
    MostMemory() : m_before(Platform::memory_use().own), m_most(m_before), m_watch([this](const std::stop_token& stop) {
        while (!stop.stop_requested())
        {
            m_most = std::max(m_most, Platform::memory_use().own);
            std::this_thread::yield();
        }
    }) {}

    double megabytes()
    {
        m_watch.request_stop();
        m_watch.join();
        return double(m_most - m_before) / (1024. * 1024.);
    }

private:
    size_t m_before;
    size_t m_most; // the watch's own until it is joined
    std::jthread m_watch;
};
} // namespace

TEST(saves_bench, stages)
{
    const Names names = new_folder();
    std::vector<Save> saves = largest_of_the_game(2);
    saves.push_back(made_as_large());
    for (const Save& save : saves)
    {
        const size_t size = save.world.size();
        const SaveExtensionContainer::ChunkList chunks = chunks_of(save);
        SavedWorld::File packed;
        xr_vector<u8> extension;
        printf("    %s\n", save.name.c_str());

        const double packing = best_ms([&] { packed = SavedWorld::pack(save.world); });
        const std::span<const u8> file = packed;
        printf("    a world of %.2f MB, %.2f MB packed\n", double(size) / 1e6, double(file.size()) / 1e6);
        say("write: pack the world", packing, size);
        say("write: check what was packed", best_ms([&] { CHECK(SavedWorld::holds(file, save.world)); }), size);
        const double building = best_ms([&] {
            CHECK(SaveExtensionContainer::build(binding_of(save, file, 1), chunks, extension));
        });
        say("write: sum the files, build the extension", building, file.size() + extension.size());
        u64 id = 1;
        say("write: all of it, until the disk has it", best_ms([&] { write_save(names, save, chunks, ++id); }), size);

        std::shared_ptr<SavedGroups::Group> group;
        say("load: all of the files", best_ms([&] { group = SavedGroups::take(kName); }), size);
        CHECK(group && SavedGroups::obstacle(*group) == Obstacle::None && group->belongs == LoadResult::Valid &&
            std::ranges::equal(std::span(group->world.get(), group->world_size), save.world));
        SavedWorld::Packed opened;
        CHECK(SavedWorld::open(file, opened));
        xr_vector<u8> unpacked(opened.size);
        say("load: unpack the world", best_ms([&] { CHECK(SavedWorld::unpack(opened, unpacked.data())); }), size);
        say("load: go over its parts", best_ms([&] { CHECK(SavedWorld::spawn_of(unpacked)); }), size);
        SaveExtensionContainer::Container container;
        say("load: the extension", best_ms([&] {
            CHECK(SaveExtensionContainer::load_detached(extension, container) == LoadResult::Valid);
        }), extension.size());
        say("list: the start of the world", best_ms([&] { CHECK(SavedWorld::read_start(file)); }), file.size());
    }
}

// Of a program that did nothing else before: what an earlier save took would be taken again and not be seen.
TEST(saves_memory_bench, the_most_a_save_takes)
{
    const Names names = new_folder();
    std::vector<Save> saves = largest_of_the_game(1);
    const Save save = saves.empty() ? made_as_large() : std::move(saves.front());
    const SaveExtensionContainer::ChunkList chunks = chunks_of(save);
    printf("    %s, a world of %.1f MB\n", save.name.c_str(), double(save.world.size()) / (1024. * 1024.));
    MostMemory writing;
    write_save(names, save, chunks, 2);
    printf("    the writer takes %.1f MB beside the world it was given\n", writing.megabytes());
    MostMemory loading;
    const auto group = SavedGroups::take(kName);
    printf("    a load takes %.1f MB, the world among them\n", loading.megabytes());
    CHECK(group && SavedGroups::obstacle(*group) == Obstacle::None);
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The store of cooked data (xrAssets/Cooked.h): a piece is the one that was given or none at all, whatever happened to its file,
// and the folder stays within its room.

#include "xrCore/xrCore.h"
#include "xrAssets/Cooked.h"

#include "check.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace
{
using Assets::Cooked;
using Assets::CookedStore;
using Assets::Recipe;
namespace fs = std::filesystem;

constexpr u64 ROOM = 1u << 20;

// A folder of one test, empty as it begins.
struct Kitchen
{
    fs::path path;
    std::string folder;

    explicit Kitchen(const char* name)
        : path(tests::scratch_path() / "cooked" / name), folder(tests::scratch_folder() + "\\cooked\\" + name + "\\")
    {
        fs::remove_all(path);
    }

    std::vector<fs::path> pieces() const
    {
        std::vector<fs::path> found;
        std::error_code error;
        for (const fs::directory_entry& entry : fs::directory_iterator(path, error))
            found.push_back(entry.path());
        return found;
    }

    // Whether so many pieces are in the folder's list, and so many of them are older than a day by it. (Windows
    // strikes a file from the list, and writes its time there, when its last handle is closed, and that may be a scanner's.)
    bool lists(const size_t count, const std::optional<size_t> old_count = {}) const
    {
        size_t all = 0, old = 0;
        for (u32 tries = 0; tries < 200; ++tries)
        {
            const auto yesterday = fs::file_time_type::clock::now() - std::chrono::hours(24);
            all = old = 0;
            std::error_code error;
            for (const fs::directory_entry& entry : fs::directory_iterator(path, error))
            {
                ++all;
                old += entry.last_write_time(error) < yesterday;
            }
            if (all == count && old == old_count.value_or(old))
                return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        printf("    %zu pieces listed, %zu of them old\n", all, old);
        return false;
    }
};

Recipe recipe_of(u32 source, u32 version = 1)
{
    Recipe recipe("dish", version);
    recipe.add(source);
    return recipe;
}

void keep(CookedStore& store, const Recipe& recipe, const std::vector<u32>& numbers, const std::string& text)
{
    const Platform::Bytes parts[] = {Platform::bytes_of(numbers), Platform::bytes_of(text)};
    store.keep(recipe, parts);
}

bool holds(const Cooked& piece, const std::vector<u32>& numbers, const std::string& text)
{
    const std::span<const u32> first = piece.all<u32>(0);
    const std::span<const char> second = piece.all<char>(1);
    return piece && piece.parts() == 2 && std::equal(first.begin(), first.end(), numbers.begin(), numbers.end()) &&
        std::equal(second.begin(), second.end(), text.begin(), text.end());
}

std::string bytes_of_file(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

void write_file(const fs::path& path, const std::string& bytes)
{
    std::ofstream(path, std::ios::binary | std::ios::trunc).write(bytes.data(), std::streamsize(bytes.size()));
}
} // namespace

TEST(cooked, a_piece_comes_back_as_it_was_given)
{
    const Kitchen kitchen("round");
    const std::vector<u32> numbers{1, 2, 3, 0xffffffff};
    {
        CookedStore store(kitchen.folder, ROOM);
        CHECK(!store.find(recipe_of(7)));
        keep(store, recipe_of(7), numbers, "thirteen bytes");
        keep(store, recipe_of(8), {}, "");
        const Cooked piece = store.find(recipe_of(7));
        CHECK(holds(piece, numbers, "thirteen bytes"));
        CHECK(reinterpret_cast<uintptr_t>(piece.part(0).data()) % 64 == 0 && reinterpret_cast<uintptr_t>(piece.part(1).data()) % 64 == 0);
        CHECK(piece.part(2).empty() && !piece.one<u32>(0) && piece.all<u64>(1).empty());
        CHECK(holds(store.find(recipe_of(8)), {}, ""));
    }
    // The next run's.
    CookedStore store(kitchen.folder, ROOM);
    CHECK(holds(store.find(recipe_of(7)), numbers, "thirteen bytes"));
    const CookedStore::Figures figures = store.figures();
    CHECK(figures.pieces == 2 && figures.found == 1 && !figures.made && !figures.spoilt);
}

TEST(cooked, another_source_or_version_is_another_piece)
{
    const Kitchen kitchen("recipes");
    CookedStore store(kitchen.folder, ROOM);
    keep(store, recipe_of(1, 1), {1}, "one");
    CHECK(!store.find(recipe_of(2, 1)) && !store.find(recipe_of(1, 2)) && store.find(recipe_of(1, 1)));

    // Where one value ends and the next begins is a part of the recipe.
    Recipe one("dish", 1), other("dish", 1);
    one.add_bytes("ab", 2);
    one.add_bytes("c", 1);
    other.add_bytes("a", 1);
    other.add_bytes("bc", 2);
    CHECK(one.key() != other.key());
    CHECK(Recipe("dish", 1).key() != Recipe("disk", 1).key());
}

TEST(cooked, what_is_cut_off_or_spoilt_is_made_again)
{
    const Kitchen kitchen("spoilt");
    const std::string text(5000, 't');
    {
        CookedStore store(kitchen.folder, ROOM);
        keep(store, recipe_of(1), {1, 2, 3}, text);
    }
    const std::vector<fs::path> pieces = kitchen.pieces();
    CHECK(pieces.size() == 1);
    if (pieces.size() != 1)
        return;
    const std::string whole = bytes_of_file(pieces[0]);

    std::vector<std::string> bad{"", whole.substr(0, 20), whole.substr(0, whole.size() - 1), whole + "x", std::string(whole.size(), '\0')};
    for (const size_t at : {size_t(0), size_t(9), size_t(25), size_t(45), size_t(70), size_t(130), whole.size() - 1})
    {
        bad.push_back(whole);
        bad.back()[at] ^= 1;
    }
    for (size_t i = 0; i < bad.size(); ++i)
    {
        write_file(pieces[0], bad[i]);
        CookedStore store(kitchen.folder, ROOM);
        CHECK(!store.find(recipe_of(1)), "case %zu", i);
        CHECK(store.figures().spoilt == 1 && !fs::exists(pieces[0]), "case %zu", i);
        keep(store, recipe_of(1), {1, 2, 3}, text);
        CHECK(holds(store.find(recipe_of(1)), {1, 2, 3}, text), "case %zu", i);
    }

    // What a run that was cut off left of its writing goes.
    write_file(kitchen.path / "dish_0123456789abcdef.bin.tmp", "half");
    CookedStore store(kitchen.folder, ROOM);
    CHECK(store.find(recipe_of(1)) && store.figures().pieces == 1 && kitchen.lists(1));
}

TEST(cooked, a_piece_its_reader_refuses_gives_way_to_the_new_one)
{
    const Kitchen kitchen("refused");
    {
        CookedStore store(kitchen.folder, ROOM);
        keep(store, recipe_of(1), {1}, "of a layout nobody reads");
    }
    {
        CookedStore store(kitchen.folder, ROOM);
        CHECK(store.find(recipe_of(1)));
        keep(store, recipe_of(1), {2, 3}, "new");
        CHECK(holds(store.find(recipe_of(1)), {2, 3}, "new"));
        // Two that made one piece at once write it once.
        keep(store, recipe_of(1), {4}, "late");
        const CookedStore::Figures figures = store.figures();
        CHECK(figures.pieces == 1 && figures.made == 1 && figures.bytes == fs::file_size(kitchen.pieces().at(0)));
    }
    CookedStore store(kitchen.folder, ROOM);
    CHECK(holds(store.find(recipe_of(1)), {2, 3}, "new") && kitchen.lists(1));
}

TEST(cooked, the_longest_unused_give_way)
{
    const Kitchen kitchen("room");
    const std::string text(90'000, 'r');
    {
        CookedStore store(kitchen.folder, ROOM);
        for (u32 i = 0; i < 8; ++i)
            keep(store, recipe_of(i), {i}, text);
        CHECK(store.figures().pieces == 8 && !store.figures().removed);
    }
    // The ages of what runs before have left.
    CookedStore old(kitchen.folder, ROOM);
    const auto now = fs::file_time_type::clock::now();
    for (const fs::path& path : kitchen.pieces())
        fs::last_write_time(path, now - std::chrono::hours(24 * 30));
    CHECK(kitchen.lists(8, 8));
    CHECK(old.find(recipe_of(0)));
    CHECK(kitchen.lists(8, 7));

    CookedStore store(kitchen.folder, ROOM);
    CHECK(store.find(recipe_of(3)));
    for (u32 i = 8; i < 13; ++i)
        keep(store, recipe_of(i), {i}, text);
    const CookedStore::Figures figures = store.figures();
    CHECK(figures.removed && figures.bytes <= ROOM, "%u removed, %llu bytes", figures.removed, (unsigned long long)figures.bytes);
    CHECK(kitchen.lists(figures.pieces));
    CHECK(store.find(recipe_of(0)), "asked for by the run before");
    CHECK(store.find(recipe_of(3)), "asked for in this run");
    CHECK(store.find(recipe_of(12)), "just made");
}

TEST(cooked, a_run_that_needs_more_than_the_room_keeps_what_fits)
{
    const Kitchen kitchen("full");
    const std::string text(90'000, 'f');
    for (u32 run = 0; run < 2; ++run)
    {
        CookedStore store(kitchen.folder, ROOM);
        for (u32 i = 0; i < 20; ++i)
            if (!store.find(recipe_of(i)))
                keep(store, recipe_of(i), {i}, text);
        const CookedStore::Figures figures = store.figures();
        CHECK(figures.pieces == 11 && figures.bytes <= ROOM && !figures.removed, "run %u: %zu pieces", run, figures.pieces);
        CHECK(run ? figures.found == 11 && !figures.made : figures.made == 11, "run %u: %u made", run, figures.made);
    }
}

TEST(cooked, threads_share_the_store)
{
    const Kitchen kitchen("threads");
    CookedStore store(kitchen.folder, ROOM);
    std::vector<std::thread> cooks;
    std::atomic<u32> wrong{};
    for (u32 t = 0; t < 6; ++t)
        cooks.emplace_back(
            [&]
            {
                for (u32 i = 0; i < 40; ++i)
                {
                    const std::string text(100 + i, char('a' + i % 26));
                    const Cooked piece = store.find(recipe_of(i));
                    if (piece && !holds(piece, {i}, text))
                        ++wrong;
                    if (!piece)
                        keep(store, recipe_of(i), {i}, text);
                }
            });
    for (std::thread& cook : cooks)
        cook.join();
    CHECK(!wrong && !store.figures().spoilt && store.figures().made == 40 && kitchen.lists(40));
}

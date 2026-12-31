// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The files of a save (docs/dead-air/SAVE_COMPATIBILITY.md, "Capture and commit"): a new set takes the place of the last one
// whole or not at all, wherever the program is cut off and whatever the disk refuses, and what a released game has left half
// done is ended as well.
#include "xrGame/StdAfx.h"

#include "xrGame/base/save_extension_container.h"
#include "xrGame/alife/save_files.h"
#include "xrGame/base/save_transaction_marker.h"
#include "xrGame/alife/saved_group.h"
#include "xrGame/alife/saved_world.h"

#include "check.h"
#include "made_saves.h"

#include <chrono>
#include <ctime>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <thread>

namespace
{
using namespace SaveFiles;
namespace Marker = SaveTransactionMarker;
using File = std::optional<xr_vector<u8>>;

struct Set
{
    u64 id{};
    std::array<File, 3> files;
};

xr_vector<u8> bytes(const std::string& text) { return {text.begin(), text.end()}; }

File file(const std::string& path)
{
    xr_vector<u8> read;
    return SaveFiles::read(path, read) == Read::Done ? File(std::move(read)) : std::nullopt;
}

void put(const std::string& path, const xr_vector<u8>& contents)
{
    CHECK(!Platform::replace_file(path.c_str(), Platform::bytes_of(contents), false), "%s", path.c_str());
}

bool is_there(const std::string& path) { return Platform::file_info(path.c_str()).has_value(); }

Set make_set(const std::string& said, const u64 id, const bool scripts)
{
    Set set{id};
    tests::Random random{u32(id)};
    set.files[World] = tests::pack_world(tests::make_world(random, 20 + u32(said.size()), 10).bytes);
    if (scripts)
        set.files[Scripts] = bytes(said + " of the scripts");

    SaveExtensionContainer::ChunkList chunks(1);
    chunks[0].type = SaveExtensionChunkIds::HelmetFilters;
    chunks[0].version = 1;
    chunks[0].payload = bytes(said + " of the extension");
    set.files[Extension] = tests::make_extension(id, *set.files[World], scripts ? &*set.files[Scripts] : nullptr, chunks);
    return set;
}

// A folder with nothing in it but what a test puts there.
Names new_folder()
{
    static const std::string folder = tests::scratch_folder() + "\\save_files\\";
    Platform::remove_folder(folder.c_str());
    std::filesystem::create_directories(Platform::native_path(folder.c_str()));
    return Names(folder + "a player - quicksave.scop");
}

void put_set(const Names& names, const Set& set)
{
    for (const Part part : kParts)
        if (set.files[part])
            put(names[part], *set.files[part]);
}

void put_drafts(const Names& names, const Set& set)
{
    for (const Part part : kParts)
        if (set.files[part])
            put(names.draft(part, set.id), *set.files[part]);
}

bool stands(const Names& names, const Set& set)
{
    for (const Part part : kParts)
        if (file(names[part]) != set.files[part])
            return false;
    return true;
}

// No marker and no draft: everything of the folder is a save's own file or its backup. A virus scanner may put a copy of a
// file beside it for a moment, so what lies about is looked for again.
bool is_tidy(const Names& names)
{
    const std::string& world = names[World];
    const std::string folder = world.substr(0, world.rfind('\\'));
    std::string left;
    for (int look = 0; look < 10; ++look)
    {
        left.clear();
        for (const Platform::FolderEntry& entry : Platform::folder_entries(folder.c_str()))
            if (entry.name.ends_with(".tmp") || entry.name.ends_with(".txn") || entry.name.ends_with(".preserved"))
                left = entry.name;
        if (left.empty())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    printf("    left behind: %s\n", left.c_str());
    return false;
}

NewSet as_new(const Set& set) { return {set.id, set.files[Scripts].has_value()}; }

void put_marker(const Names& names, const u64 id, const u32 flags)
{
    xr_vector<u8> marker;
    Marker::build({id, flags}, marker);
    put(names.marker(), marker);
}
} // namespace

TEST(save_files, the_program_may_end_anywhere)
{
    const Set nothing{};
    Set orphans = make_set("orphans", 3, true); // of a save whose world was deleted
    orphans.files[World].reset();
    const Set before_last = make_set("before the last", 4, true);
    const std::array lasts{nothing, orphans, make_set("the last", 5, true), make_set("the last, without scripts", 6, false)};
    const std::array news{make_set("the new", 7, true), make_set("the new, without scripts", 8, false)};

    for (size_t pair = 0; pair < lasts.size() * news.size(); ++pair)
    {
        const size_t l = pair / news.size(), n = pair % news.size();
        const Set& last = lasts[l];
        const Set& next = news[n];
        bool committed = false;
        for (u32 cut = 0; !committed; ++cut)
        {
            bool settled = false;
            for (u32 second_cut = 0; !settled; ++second_cut)
            {
                const Names names = new_folder();
                put_set(names, last);
                // What an earlier commit has left: it is never taken for the last set's.
                for (const Part part : kParts)
                    if (last.files[part])
                        put(names.backup(part), *before_last.files[part]);
                put_drafts(names, next);
                committed = !commit(names, as_new(next), cut);
                if (committed)
                {
                    CHECK(stands(names, next) && is_tidy(names), "last %zu, new %zu", l, n);
                    for (const Part part : kParts)
                        CHECK(file(names.backup(part)) == last.files[part], "last %zu, new %zu, backup of %u", l, n, u32(part));
                    break;
                }

                // The next start of the game ends it, and may be cut off itself.
                settle(names, second_cut);
                settled = !is_there(names.marker());
                const Settled how = settle(names);
                CHECK(how != Settled::Stuck, "last %zu, new %zu, cut %u, %u", l, n, cut, second_cut);
                const bool forward = stands(names, next);
                CHECK(forward || stands(names, last), "last %zu, new %zu, cut %u, %u", l, n, cut, second_cut);
                CHECK(is_there(names[World]) == (forward || last.files[World].has_value()), "a world is there with its companions");
                // Without a marker the drafts lie about for an hour; after it nothing does.
                CHECK(cut == 0 || is_tidy(names), "last %zu, new %zu, cut %u, %u", l, n, cut, second_cut);
                CHECK(last.files[World] || cut == 0 || forward, "a first save is ended, not taken back");
            }
        }
    }
}

namespace
{
bool holds_open_files(const Names& names)
{
    const std::filesystem::path from = tests::on_disk(names[World]), to = tests::on_disk(names[World] + ".moved");
    std::ofstream(from) << "?";
    std::error_code refused;
    {
        const std::ifstream reader(from);
        std::filesystem::rename(from, to, refused);
    }
    std::filesystem::remove(refused ? from : to);
    return bool(refused);
}
} // namespace

TEST(save_files, a_disk_that_refuses_leaves_the_last_save)
{
    const Set last = make_set("the last", 5, true), next = make_set("the new", 7, true);
    for (const Part held : kParts)
    {
        const Names names = new_folder();
        if (!holds_open_files(names))
            return tests::skip("a file that is open is moved here all the same");
        put_set(names, last);
        put_drafts(names, next);
        // (Opened like this a file keeps its name.)
        std::FILE* const reader = Platform::open_file(names[held].c_str(), "rb");
        CHECK(reader);
        CHECK(commit(names, as_new(next)), "part %u is held", u32(held));
        std::fclose(reader);
        CHECK(stands(names, last) && is_tidy(names), "part %u was held", u32(held));

        put_drafts(names, next);
        CHECK(!commit(names, as_new(next)) && stands(names, next), "part %u is free again", u32(held));
    }

    const Names names = new_folder();
    put_set(names, last);
    put_drafts(names, next);
    Platform::remove_file(names.draft(Extension, next.id).c_str());
    CHECK(commit(names, as_new(next)) && stands(names, last) && is_tidy(names), "a set that is not whole is none");
}

TEST(save_files, read_only_files_give_way)
{
    const Names names = new_folder();
    for (u64 id = 1; id < 4; ++id)
    {
        const Set set = make_set("save " + std::to_string(id), id, true);
        put_drafts(names, set);
        CHECK(!commit(names, as_new(set)) && stands(names, set), "save %u", u32(id));
        for (const Part part : kParts)
            std::filesystem::permissions(Platform::native_path(names[part].c_str()),
                std::filesystem::perms::owner_write | std::filesystem::perms::group_write | std::filesystem::perms::others_write,
                std::filesystem::perm_options::remove);
    }
    for (const Part part : kParts)
        for (const std::string& path : {names[part], names.backup(part)})
            std::filesystem::permissions(
                Platform::native_path(path.c_str()), std::filesystem::perms::owner_write, std::filesystem::perm_options::add);
}

// The games before this one copied the last set to its backups, deleted its world and installed the new files.
TEST(save_files, what_a_released_game_left_is_taken_back)
{
    const Set last = make_set("the last", 5, true), next = make_set("the new", 7, true);
    const u32 flags = Marker::customDataExpected | Marker::previousMainPresent | Marker::previousCustomPresent |
        Marker::previousSidecarPresent;
    for (u32 state = 0; state < 7; ++state)
    {
        const Names names = new_folder();
        put_set(names, last);
        for (const Part part : kParts)
            put(names.backup(part), *last.files[part]);
        put_drafts(names, next);
        put_marker(names, next.id, flags);
        const auto install = [&](const Part part) {
            CHECK(!Platform::rename(names.draft(part, next.id).c_str(), names[part].c_str(), true));
        };
        if (state > 0)
            Platform::remove_file(names[World].c_str());
        if (state > 1)
            install(Scripts);
        if (state > 2)
            install(Extension);
        if (state == 4)
            install(World);
        if (state > 4) // it was taking the last set back, and had come to the middle of the world
        {
            put(names[Scripts], *last.files[Scripts]);
            put(names[Extension], *last.files[Extension]);
            put(names[World], xr_vector<u8>(last.files[World]->begin(), last.files[World]->begin() + last.files[World]->size() / 2));
        }
        if (state == 6)
            Platform::remove_file(names.draft(World, next.id).c_str());

        const Settled how = settle(names);
        CHECK(how == (state == 4 ? Settled::New : Settled::Last), "state %u: %d", state, int(how));
        CHECK(stands(names, state == 4 ? next : last) && is_tidy(names), "state %u", state);
    }

    // A first save: its drafts are whole, so it is ended.
    const Names names = new_folder();
    put_drafts(names, next);
    put_marker(names, next.id, Marker::customDataExpected);
    CHECK(settle(names) == Settled::New && stands(names, next) && is_tidy(names));

    // One whose drafts were damaged never was.
    new_folder();
    put_drafts(names, next);
    put(names.draft(Scripts, next.id), bytes("something else"));
    put_marker(names, next.id, Marker::customDataExpected | Marker::filesMoved);
    CHECK(settle(names) == Settled::Last && stands(names, {}) && is_tidy(names));
}

TEST(save_files, a_marker_that_cannot_be_read)
{
    const Set last = make_set("the last", 5, true);
    const Names names = new_folder();
    put(names.marker(), bytes("half a mark"));
    CHECK(settle(names) == Settled::Stuck && is_there(names.marker()), "there is no save to go on with");
    put_set(names, last);
    CHECK(settle(names) == Settled::Last && stands(names, last) && is_tidy(names), "it was written before the first step");
    CHECK(settle(names) == Settled::Nothing);
}

TEST(save_files, a_script_that_writes_its_file_itself)
{
    const Set last = make_set("the last", 5, true);
    const xr_vector<u8> written = bytes("of the script");
    enum Way { Over, Beside, Draft, Deletes, Rests, Ways };
    for (u32 run = 0; run < Ways * 4; ++run)
    {
        const u32 way = run / 4;
        const bool has_last = run & 1, cut_off = run & 2;
        const Names names = new_folder();
        if (has_last)
            put_set(names, last);
        CHECK(!lend_scripts(names, 7));
        CHECK(file(names[Scripts]) == (has_last ? last.files[Scripts] : std::nullopt), "the script finds the last save's file");
        switch (way)
        {
        case Over: put(names[Scripts], written); break;
        case Beside: put(names[Scripts] + ".tmp", written); break;
        case Draft: put(names.draft(Scripts, 7), written); break;
        case Deletes: Platform::remove_file(names[Scripts].c_str()); break;
        }

        if (cut_off)
        {
            CHECK(settle(names) == Settled::Last && stands(names, has_last ? last : Set{}) && is_tidy(names), "way %u", way);
            continue;
        }
        bool any = false;
        const std::error_code refused = take_scripts(names, 7, any);
        CHECK(!refused, "way %u: %d %s", way, refused.value(), refused.message().c_str());
        CHECK(stands(names, has_last ? last : Set{}), "way %u: the last save has its own again", way);
        CHECK(!is_there(names.marker()));
        const File expected = way < Deletes ? File(written) : way == Rests && has_last ? last.files[Scripts] : std::nullopt;
        CHECK(any == expected.has_value() && file(names.draft(Scripts, 7)) == expected, "way %u", way);
        discard(names, 7);
        CHECK(is_tidy(names), "way %u", way);
    }
}

TEST(save_files, a_folder_is_settled_whole)
{
    const Set last = make_set("the last", 5, true), next = make_set("the new", 7, true);
    const Names names = new_folder();
    const std::string folder = names[World].substr(0, names[World].rfind('\\') + 1);
    const Names other(folder + "another.sav"), broken(folder + "broken.scop");
    put_set(names, last);
    put_drafts(names, next);
    CHECK(commit(names, as_new(next), 3));
    put_set(other, last);
    put_marker(other, 9, Marker::customDataExpected | Marker::previousMainPresent | Marker::filesMoved);
    put_drafts(broken, next);
    put(broken.marker(), bytes("nothing"));

    const std::string old_draft = folder + "gone.scov.00000000000000ff.tmp", young_draft = folder + "gone.scoc.00000000000000ff.tmp";
    const std::string kept = folder + "gone.scoc.00000000000000ff.preserved";
    const std::string of_marker = folder + "gone.scop.txn.tmp";
    const std::string foreign = folder + "notes.tmp", foreign_number = folder + "notes.txt.00000000000000ff.tmp";
    for (const std::string& path : {old_draft, young_draft, kept, of_marker, foreign, foreign_number, broken.draft(World, next.id)})
    {
        put(path, bytes("a draft"));
        if (path != young_draft)
            CHECK(!Platform::set_modified(path.c_str(), std::time(nullptr) - 2 * 60 * 60));
    }

    const Swept swept = settle_folder(folder);
    CHECK(swept.settled && swept.stuck);
    CHECK(stands(names, last) && stands(other, last) && !is_there(other.marker()));
    CHECK(is_there(broken.marker()) && is_there(broken.draft(World, next.id)), "what is stuck keeps its files");
    CHECK(!is_there(old_draft) && !is_there(kept) && !is_there(of_marker) && is_there(young_draft),
        "a draft may be of a game that runs beside this one");
    CHECK(is_there(foreign) && is_there(foreign_number), "a file of somebody else's is none");
}

// Whatever ends the program, what it leaves has a name `settle_folder` knows: nothing is written beside a draft first.
TEST(save_files, a_deleted_save_leaves_nothing)
{
    const Names names = new_folder();
    const std::string others = names[World].substr(0, names[World].rfind('.')) + "2.scop";
    const xr_vector<u8> contents = bytes("of a save");
    xr_vector<std::string> files{names.marker(), names.picture()};
    for (const Part part : kParts)
        files.insert(files.end(), {names[part], names.backup(part)});
    for (const std::string& path : files)
        put(path, contents);
    put(others, contents);
    std::filesystem::permissions(Platform::native_path(names.backup(World).c_str()),
        std::filesystem::perms::owner_write, std::filesystem::perm_options::remove);

    const u64 before = changes();
    CHECK(!SaveFiles::remove(names));
    for (const std::string& path : files)
        CHECK(!is_there(path), "%s stays", path.c_str());
    CHECK(is_there(others) && changes() != before);
    CHECK(!SaveFiles::remove(names), "a save that is not there is no error");
}

TEST(save_files, a_draft_is_written_under_its_own_name)
{
    constexpr u64 kId = 7;
    const Names names = new_folder();
    const xr_vector<u8> contents = bytes("what a part holds"), scripts = bytes("the last scripts");
    const Platform::Bytes part = Platform::bytes_of(contents);
    // A folder lies where a draft of a draft would.
    const auto block = [](const std::string& path) {
        std::filesystem::create_directories(Platform::native_path((path + ".tmp").c_str()));
    };
    for (const Part which : kParts)
    {
        const std::string draft = names.draft(which, kId);
        block(draft);
        CHECK(!write_draft(draft, {&part, 1}) && file(draft) == contents, "%s", draft.c_str());
    }
    discard(names, kId);

    put(names[Scripts], scripts);
    block(names[Scripts] + ".0000000000000007.preserved");
    bool written = true;
    CHECK(!lend_scripts(names, kId) && !take_scripts(names, kId, written));
    CHECK(file(names.draft(Scripts, kId)) == scripts && file(names[Scripts]) == scripts);

    const std::string deeper = names[World].substr(0, names[World].rfind('\\')) + "\\not there yet\\save.scop";
    CHECK(!write_draft(deeper, {&part, 1}) && file(deeper) == contents, "the folder of a player who has never saved");
}

TEST(save_files, a_world_is_read_from_its_start)
{
    tests::Random random{7};
    const xr_vector<u8> world = tests::make_world(random, 900, 4'000).bytes;
    const xr_vector<u8> save = tests::pack_world(world);
    CHECK(SavedWorld::whole(save));

    for (const size_t wanted : {size_t(1), size_t(100), size_t(5'000), size_t(70'000), world.size(), world.size() + 9})
    {
        std::vector<u8> start(wanted);
        const size_t whole = SavedWorld::unpack_start(save, start);
        CHECK(whole == std::min(wanted, world.size()) && !std::memcmp(start.data(), world.data(), whole), "%zu bytes: %zu", wanted, whole);
    }
    // A file that was cut gives nothing, or the bytes it holds whole.
    for (size_t size = 0; size < save.size(); size += 97)
    {
        std::vector<u8> start(5'000);
        const std::span<const u8> cut = std::span<const u8>(save).first(size);
        const size_t got = SavedWorld::unpack_start(cut, start);
        CHECK(!got || (got == start.size() && !std::memcmp(start.data(), world.data(), got)), "cut to %zu bytes", size);
        CHECK(!SavedWorld::whole(cut), "cut to %zu bytes", size);
    }

    // The end of a protected save says what the rest sums to.
    xr_vector<u8> guarded = save;
    const auto add = [&](const auto value) {
        const u8* const at = reinterpret_cast<const u8*>(&value);
        guarded.insert(guarded.end(), at, at + sizeof(value));
    };
    add(u32(0x53343644));
    add(u32(1));
    add(u64(77));
    const std::span<const u8> stream = std::span<const u8>(save).subspan(SavedWorld::kHeaderSize);
    add(u32(world.size()));
    add(u32(stream.size()));
    add(crc32(stream.data(), u32(stream.size())));
    SavedWorld::Packed read;
    CHECK(SavedWorld::open(guarded, read) && read.saveId == 77 && read.protectedEnd && read.size == world.size());
    std::vector<u8> unpacked(read.size);
    CHECK(SavedWorld::unpack(read, unpacked.data()) && !std::memcmp(unpacked.data(), world.data(), world.size()));
    guarded[SavedWorld::kHeaderSize + 1000] ^= 1;
    CHECK(!SavedWorld::open(guarded, read));
}

// What a list says of a save is read from the first part of its file, and is what the whole of it says.
TEST(save_files, a_list_reads_the_start_alone)
{
    tests::Random random{11};
    for (const u32 places : {0u, 200u, 90'000u})
    {
        const tests::MadeWorld made = tests::make_world(random, 1 + random.below(900), places);
        const xr_vector<u8> save = tests::pack_world(made.bytes);
        const auto same = [&](const std::optional<SavedWorld::Start>& start) {
            return start && start->time == made.time && start->spawn == made.spawn &&
                std::ranges::equal(start->actor, made.actor);
        };
        CHECK(same(SavedWorld::read_start(save)), "%u places", places);

        // Of a file that was cut there is nothing or the truth, and what was changed is no reason to read past the end.
        for (u32 i = 0; i < 60; ++i)
        {
            const size_t size = random.below(u32(save.size()));
            const auto start = SavedWorld::read_start(std::span<const u8>(save).first(size));
            CHECK(!start || same(start), "%u places, cut to %zu bytes", places, size);

            xr_vector<u8> changed = made.bytes;
            for (u32 byte = 0; byte < 4; ++byte)
                changed[random.below(random.below(2) ? 200u : u32(changed.size())) % changed.size()] = u8(random.next());
            (void)SavedWorld::read_start(tests::pack_world(changed));
        }
    }
    CHECK(!SavedWorld::read_start({}));
}

// Whoever checks a save and whoever loads it get the files of one moment, and those of the last commit.
TEST(save_files, a_load_gets_the_files_of_one_save)
{
    tests::start_file_system();
    const std::string folder = FS.get_path("$game_saves$")->m_Path;
    Platform::remove_folder(folder.c_str());
    std::filesystem::create_directories(Platform::native_path(folder.c_str()));
    const Names names(folder + "a load.scop");
    const auto holds = [](const std::shared_ptr<const SavedGroups::Group>& group, const Set& set) {
        return group && group->world && group->belongs == SaveExtensionContainer::LoadResult::Valid &&
            group->container.binding.saveId == set.id && group->extension.bytes == *set.files[Extension] &&
            group->scripts.present() == set.files[Scripts].has_value() &&
            (!set.files[Scripts] || group->scripts.bytes == *set.files[Scripts]) &&
            SavedWorld::holds(*set.files[World], {group->world.get(), group->world_size});
    };

    CHECK(!SavedGroups::get("a load") && !SavedGroups::take("a load") && !SavedGroups::get(""));
    const Set first = make_set("the first", 1, true), second = make_set("the second, of other sizes", 2, false);
    put_set(names, first);
    SavedGroups::prepare("a load");
    const auto group = SavedGroups::get("a load");
    CHECK(holds(group, first) && SavedGroups::get("a load") == group);

    put_drafts(names, second);
    CHECK(!commit(names, {second.id, false}));
    CHECK(holds(SavedGroups::get("a load"), second) && holds(SavedGroups::take("a load"), second));

    // An extension of another save is told from one that is damaged.
    put(names[Extension], *first.files[Extension]);
    CHECK(SavedGroups::get("a load")->belongs == SaveExtensionContainer::LoadResult::SignatureMismatch);
    put(names[Extension], xr_vector<u8>{0x53, 0x4F, 0x56, 0x31});
    CHECK(SavedGroups::get("a load")->belongs == SaveExtensionContainer::LoadResult::Invalid);
    xr_vector<u8> broken = *second.files[World];
    broken.resize(broken.size() / 2);
    put(names[World], broken);
    const auto damaged = SavedGroups::get("a load");
    CHECK(damaged && damaged->read == Read::Done && !damaged->world);

    // A stream says nothing of what it holds: bytes that are no world are told from one before anything is loaded of them.
    put(names[World], tests::pack_world(bytes("a stream that is whole, of something else than a world")));
    CHECK(!SavedGroups::get("a load")->world);

    // The file of the older games counts when there is no other.
    put(folder + "a load.sav", *first.files[World]);
    CHECK(SavedGroups::find("a load").ends_with(".scop"));
    CHECK(Platform::remove_file(names[World].c_str()));
    CHECK(SavedGroups::take("a load")->world);
}

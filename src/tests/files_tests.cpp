// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The file system: archives and loose files are found as the released engine found them, a file that is written is whole or
// the one of before, and what is read ahead of the loaders is followed from file to file and forgotten when names change.

#include "xrCore/xrCore.h"
#include "xrCore/FS_internal.h"
#include "xrCore/Platform/System.h"
#include "xrCore/ReadAhead.h"
#include "xrCore/SettingsFile.h"
#include "xrCore/XML/ModScript.h"
#include "xrCore/XML/XMLDocument.hpp"
#include "xrCore/Compression/rt_compressor.h"

#include "check.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <thread>
#include <vector>

namespace
{
using tests::on_disk;

// The engine's file system over a folder of this run alone; both are gone with the test.
struct Disk
{
    std::string root;

    Disk()
    {
        root = std::format("{}grizzly_files_{}", Platform::full_path((std::filesystem::temp_directory_path() / "").string().c_str()), Platform::process_id());
        xr_strlwr(root.data()); // names are kept in low case, and a list or a length is asked for by the name kept
        std::filesystem::create_directories(on_disk(root));
        const std::string config = root + "\\fsgame.ltx";
        std::ofstream(on_disk(config), std::ios::binary) << "$app_data_root$ = false| false| $fs_root$| appdata\\\r\n"
                                                   "$logs$ = false| false| $app_data_root$| logs\\\r\n"
                                                   "$game_data$ = true| false| $fs_root$| gamedata\\\r\n"
                                                   "$game_config$ = true| false| $game_data$| configs\\\r\n"
                                                   "$game_scripts$ = true| false| $game_data$| scripts\\\r\n";
        FS._initialize(config.c_str());
    }
    ~Disk()
    {
        FS._destroy();
        std::error_code error;
        std::filesystem::remove_all(on_disk(root), error);
    }
};

struct Packed
{
    std::string name;
    std::string text;
    bool compressed;
};

void write_file(const std::string& path, const void* data, const size_t size)
{
    std::filesystem::create_directories(on_disk(path).parent_path());
    std::ofstream(on_disk(path), std::ios::binary).write(static_cast<const char*>(data), size);
}

// An archive as the packer writes one: a header with the entry point, the files' bytes, the packed index.
void write_archive(const std::string& path, const std::string& entry_point, const std::vector<Packed>& files)
{
    CMemoryWriter archive, index;
    const std::string header = "[header]\r\nauto_load = true\r\nentry_point = $fs_root$\\" + entry_point + "\r\n";
    archive.w_chunk(CFS_HeaderChunkID, const_cast<char*>(header.data()), header.size());
    archive.open_chunk(0);
    for (const Packed& file : files)
    {
        const u32 at = u32(archive.tell()), size = u32(file.text.size());
        std::vector<u8> bytes(file.text.begin(), file.text.end());
        if (file.compressed)
        {
            bytes.resize(rtc_csize(size));
            bytes.resize(rtc_compress(bytes.data(), bytes.size(), file.text.data(), size));
        }
        archive.w(bytes.data(), bytes.size());
        CLocatorAPI::archive_file_header(index, file.name.c_str(), size, u32(bytes.size()), crc32(file.text.data(), size), at);
    }
    archive.close_chunk();
    archive.w_chunk(1 | CFS_CompressMark, index.pointer(), index.size());
    write_file(path, archive.pointer(), archive.size());
}

std::string read_all(pcstr path)
{
    IReader* reader = FS.r_open(path);
    if (!reader)
        return "<none>";
    std::string text(static_cast<const char*>(reader->pointer()), reader->length());
    FS.r_close(reader);
    return text;
}
} // namespace

TEST(files, archives_and_loose_files_are_found_as_released)
{
    const Disk disk;
    const std::string root = disk.root + "\\packs\\";
    std::string long_text;
    for (int i = 0; i < 3000; ++i)
        long_text += std::format("line {}\r\n", i % 50);
    write_archive(root + "one.xdb0", "packed\\", {{"configs\\a.ltx", "from one", false}, {"configs\\deep\\b.ltx", long_text, true}, {"c.txt", "c", false}});
    write_archive(root + "two.xdb0", "packed\\", {{"configs\\a.ltx", "from two", false}});
    write_file(root + "loose\\Mixed.Case.txt", "loose", 5);
    write_file(root + "loose\\big.bin", long_text.data(), long_text.size());
    FS.append_path("$packs$", root.c_str(), nullptr, true);

    const std::string base = disk.root + "\\packed\\";
    CHECK(read_all((base + "configs\\a.ltx").c_str()) == "from two");
    CHECK(read_all((base + "CONFIGS\\Deep\\B.ltx").c_str()) == long_text);
    CHECK(read_all((base + "c.txt").c_str()) == "c");
    CHECK(read_all((base + "absent.txt").c_str()) == "<none>");
    CHECK(read_all((root + "loose\\mixed.case.txt").c_str()) == "loose");
    CHECK(read_all((root + "loose\\big.bin").c_str()) == long_text);
    CHECK(FS.file_length((base + "configs\\deep\\b.ltx").c_str()) == int(long_text.size()));

    std::string text;
    FS_FileSet found;
    FS.file_list(found, base.c_str(), FS_ListFiles | FS_ListFolders);
    for (const FS_File& file : found)
        text += std::format("{} {}\n", file.name, file.size);
    found.clear();
    FS.file_list(found, (base + "configs\\").c_str(), FS_ListFiles | FS_RootOnly, "*.ltx");
    for (const FS_File& file : found)
        text += std::format("{}\n", file.name);
    tests::golden("files/list.txt", text);
}

// The archives of a game are mounted in the order of their names: a mod may come before the port, or after it.
TEST(files, a_mods_window_is_seen_under_ours)
{
    const Disk disk;
    const std::string root = disk.root + "\\packs\\", base = disk.root + "\\gamedata\\";
    const std::string ask = "configs\\ui\\ask.xml", wide = "configs\\ui\\ask_16.xml", script = "scripts\\ask.script";
    const std::string settings = "configs\\system.ltx";
    const std::string game = "<w><a x=\"1\"/><b x=\"1\"/></w>";
    const std::string mod = "<w><a x=\"1\"/><b x=\"1\"/><c x=\"3\"/></w>";
    const std::string ours = "<w under_mods=\"whole\"><a x=\"2\"/><b x=\"1\"/></w>";
    write_archive(root + "configs.xdb0", "gamedata\\", {{ask, game, false}, {script, "game", false}, {settings, "g", false}});
    write_archive(root + "mod.xdb0", "gamedata\\", {{ask, mod, true}, {script, "mod", false}, {settings, "m", false}});
    write_archive(root + "xtra_dead_air_x64.xdb0", "gamedata\\",
        {{ask, ours, false}, {wide, ours, false}, {script, "ours", false}});
    FS.append_path("$packs$", root.c_str(), nullptr, true);

    using Source = CLocatorAPI::Source;
    const auto told = [](const std::string& name)
    {
        std::string text;
        for (const CLocatorAPI::file& version : FS.versions(name.c_str()))
        {
            constexpr pcstr names[] = {"game", "port", "mod", "disk"};
            IReader* reader = FS.r_open(version);
            text += std::format("{} {};", names[size_t(FS.source_of(version))], reader ? reader->length() : -1);
            FS.r_close(reader);
        }
        return text;
    };
    CHECK(told(base + script) == "game 4;mod 3;port 4;", "%s", told(base + script).c_str());
    CHECK(told(base + "configs\\ui\\absent.xml").empty());
    const xr_vector<CLocatorAPI::file> versions = FS.versions((base + ask).c_str());
    CHECK(versions.size() == 3 && FS.source_of(versions.back()) == Source::Port);
    CHECK(FS.set_of(versions.front()) == "configs" && FS.set_of(versions[1]) == "mod");
    // The settings of the game tell which mod is a game of its own.
    CHECK(told(base + settings) == "game 1;mod 1;", "%s", told(base + settings).c_str());

    const auto shown = [](pcstr name)
    {
        XMLDocument window;
        window.Load("$game_config$", "ui", name);
        const auto x = [&](pcstr node) { return window.ReadAttrib(node, 0, "x", "-"); };
        return std::format("{} {} {}", x("a"), x("b"), x("c"));
    };
    CHECK(shown("ask.xml") == "2 1 3", "%s", shown("ask.xml").c_str());
    CHECK(shown("ask_16.xml") == "2 1 3", "a mod knows one file for both formats: %s", shown("ask_16.xml").c_str());

    // A loose file is the last word: what it changed of ours stands, with all it says.
    write_file(base + ask, "<w><a x=\"7\"/><b x=\"1\"/></w>", 30);
    FS.rescan_path((base + "configs\\ui\\").c_str(), true);
    CHECK(shown("ask.xml") == "7 1 -", "%s", shown("ask.xml").c_str());
    write_file(base + ask, "<w><a x=\"1\"/><b x=\"5\"/></w>", 30);
    FS.rescan_path((base + "configs\\ui\\").c_str(), true);
    CHECK(shown("ask.xml") == "2 5 3", "%s", shown("ask.xml").c_str());
}

// A form goes with its script: the places of what a mod added are places in the game's form.
TEST(files, a_form_goes_with_the_script_of_a_mod)
{
    const Disk disk;
    const std::string root = disk.root + "\\packs\\", scripts = disk.root + "\\gamedata\\scripts\\";
    const std::string form = "configs\\ui\\form.xml", script = "scripts\\form.script", same = "scripts\\same.script";
    const std::string game = "<w><a x=\"1\"/></w>", mod = "<w><a x=\"1\"/><b x=\"9\"/></w>";
    const std::string ours = "<w under_mods=\"whole\" script=\"form\"><a x=\"2\"/></w>";
    const std::string our_script = "-- Gives way to the script of a mod.\nours";
    const std::string any = "configs\\ui\\any.xml", wide = "configs\\ui\\any_16.xml";
    write_archive(root + "configs.xdb0", "gamedata\\",
        {{form, game, false}, {any, game, false}, {script, "game", false}, {same, "game", false}});
    write_archive(root + "mod.xdb0", "gamedata\\",
        {{form, mod, false}, {wide, mod, false}, {script, "mod", false}, {same, "game", false}});
    write_archive(root + "xtra_dead_air_x64.xdb0", "gamedata\\",
        {{form, ours, false}, {any, ours, false}, {script, our_script, false}, {same, our_script, false}});
    FS.append_path("$packs$", root.c_str(), nullptr, true);

    const auto read = [&](pcstr name)
    {
        IReader* reader = ModScript::open((scripts + name).c_str());
        std::string text(static_cast<const char*>(reader->pointer()), reader->length());
        FS.r_close(reader);
        return text;
    };
    CHECK(read("form.script") == "mod");
    CHECK(read("same.script") == our_script, "a mod that packed the game's script has none of its own");
    CHECK(ModScript::is_read((scripts + "form.script").c_str()));
    CHECK(!ModScript::is_read((scripts + "same.script").c_str()));

    XMLDocument window;
    window.Load("$game_config$", "ui", "form.xml");
    CHECK(window.ReadAttribInt("a", 0, "x") == 1 && window.ReadAttribInt("b", 0, "x") == 9);
    window.Load("$game_config$", "ui", "any.xml");
    CHECK(window.ReadAttribInt("b", 0, "x") == 9, "a mod's form for the wide screen alone serves the others");
}

TEST(files, a_file_is_there_whatever_it_lies_in)
{
    const Disk disk;
    const std::string root = disk.root + "\\packs\\";
    write_archive(root + "one.xdb0", "packed\\", {{"a.ltx", "packed", false}});
    FS.append_path("$packs$", root.c_str(), nullptr, true);
    write_file(root + "later.txt", "later", 5);

    const std::string packed = disk.root + "\\packed\\a.ltx", later = root + "later.txt", absent = root + "absent.txt";
    CHECK(FS.exist(packed.c_str(), FSType::Any) && FS.exist(later.c_str(), FSType::Any) && !FS.exist(absent.c_str(), FSType::Any));
    CHECK(FS.exist(packed.c_str(), FSType::Virtual) && !FS.exist(later.c_str(), FSType::Virtual));
    CHECK(!FS.exist(packed.c_str(), FSType::External) && FS.exist(later.c_str(), FSType::External));
}

TEST(files, a_name_that_fits_nowhere_is_no_file)
{
    const Disk disk;
    CHECK(!FS.exist(""));
    CHECK(!FS.exist("$game_data$", xr_string(sizeof(string_path) - 1, 'a').c_str()));
}

TEST(files, a_file_goes_without_its_neighbours)
{
    const Disk disk;
    const std::string root = disk.root + "\\packs\\", file = root + "s", near = root + "scripts\\a.txt";
    write_file(file, "s", 1);
    write_file(near, "a", 1);
    write_file(root + "scripts\\deep\\b.txt", "b", 1);
    FS.append_path("$packs$", root.c_str(), nullptr, true);

    CHECK(FS.dir_delete(file.c_str(), true));
    CHECK(!FS.exist(file.c_str(), FSType::Any) && FS.exist(near.c_str(), FSType::Any));
    CHECK(!FS.dir_delete((root + "scripts\\").c_str(), false), "a folder with files stays when its files are not to go");
    CHECK(FS.exist(near.c_str(), FSType::Any));
    CHECK(FS.dir_delete((root + "scripts\\").c_str(), true));
    CHECK(!std::filesystem::exists(on_disk(root + "scripts")));
}

TEST(files, what_will_be_read_is_followed_from_file_to_file)
{
    const Disk disk;
    const std::string root = disk.root + "\\packs\\", base = disk.root + "\\packed\\";
    const std::string repeated(3000, 'x');
    write_archive(root + "one.xdb0", "packed\\", {{"list.txt", "loose.txt and more", false}, {"squeezed.txt", repeated, true}});
    write_file(root + "loose.txt", "loose", 5);
    FS.append_path("$packs$", root.c_str(), nullptr, true);
    const auto text = [](Platform::Bytes bytes) { return std::string(bytes.begin(), bytes.end()); };

    const std::string list = base + "List.txt", squeezed = base + "squeezed.txt", loose = root + "loose.txt";
    const CLocatorAPI::Place plain = FS.place_of(list.c_str()), packed = FS.place_of(squeezed.c_str());
    const CLocatorAPI::Place own = FS.place_of(loose.c_str());
    CHECK(text(plain.archived) == "loose.txt and more" && !plain.packed && !plain.on_disk);
    CHECK(!packed.archived.empty() && packed.archived.size() < repeated.size() && packed.packed && !packed.on_disk);
    CHECK(own.archived.empty() && own.on_disk && !xr_strcmp(own.on_disk, loose.c_str()));

    std::string seen;
    ReadAhead::Batch batch;
    batch.file(list.c_str(), 9, [&](ReadAhead::Batch& more, Platform::Bytes file) {
        more.file((root + text(file.first(9))).c_str(), ReadAhead::Batch::WHOLE,
            [&](ReadAhead::Batch&, Platform::Bytes named) { seen += text(named); });
    });
    batch.file(squeezed.c_str(), 1, [&](ReadAhead::Batch&, Platform::Bytes) { seen += "packed bytes"; });
    batch.file((root + "absent.txt").c_str(), 1, [&](ReadAhead::Batch&, Platform::Bytes) { seen += "nothing"; });
    batch.bring();
    CHECK(seen == "loose");
}

TEST(files, nothing_is_read_ahead_while_the_names_change)
{
    std::atomic<int> met{0};
    const auto wish = [&met](ReadAhead::Batch&) { ++met; };
    for (int i = 0; i < 2000; ++i)
        ReadAhead::add({}, wish);
    int before;
    {
        const ReadAhead::Pause pause;
        before = met;
        ReadAhead::add({}, wish);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        CHECK(met == before);
    }
    // What was wished for before the pause is forgotten, what was during it is met after it.
    for (int i = 0; i < 1000 && met == before; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    const ReadAhead::Pause end;
    CHECK(met == before + 1);
}

TEST(files, a_pause_does_not_wait_for_all_that_is_met_together)
{
    constexpr int wishes = 64;
    std::atomic<int> met{};
    for (int i = 0; i < wishes; ++i)
    {
        ReadAhead::add({}, [&met](ReadAhead::Batch&) {
            ++met;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        });
    }
    while (!met)
        std::this_thread::yield();
    const ReadAhead::Pause pause;
    CHECK(met < wishes / 2, "%d of %d", met.load(), wishes);
}

TEST(files, the_most_urgent_wish_is_met_first)
{
    std::atomic<bool> held{}, go{};
    std::atomic<int> left{};
    std::string met;
    ReadAhead::add({}, [&](ReadAhead::Batch&) {
        held = true;
        while (!go)
            std::this_thread::yield();
    });
    while (!held)
        std::this_thread::yield();
    const auto wish = [&](const char name, const ReadAhead::Rank& rank) {
        ++left;
        ReadAhead::add(rank, [&, name](ReadAhead::Batch&) {
            met += name;
            --left;
        });
    };
    wish('d', {3, 1.f});
    wish('e', {3, 1.f});
    wish('c', {3, 2.f});
    wish('b', {2, 0.f});
    wish('a', {1, -5.f});
    go = true;
    const tests::Stopwatch watch;
    while (left && watch.ms() < 10000.)
        std::this_thread::yield();
    const ReadAhead::Pause end;
    CHECK(met == "abcde", "%s", met.c_str());
}

TEST(files, a_file_is_replaced_whole)
{
    const Disk disk;
    const std::string path = disk.root + "\\some\\folder\\file.dat";
    const std::vector<u32> numbers(50000, 7);
    const Platform::Bytes parts[] = {Platform::bytes_of("head", 4), {}, Platform::bytes_of(numbers)};
    const std::string whole = "head" + std::string(reinterpret_cast<const char*>(numbers.data()), numbers.size() * sizeof(u32));
    CHECK(!Platform::replace_file(path.c_str(), parts, true) && read_all(path.c_str()) == whole);

    const auto written = std::filesystem::last_write_time(on_disk(path));
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    CHECK(!Platform::replace_file(path.c_str(), parts, true) && std::filesystem::last_write_time(on_disk(path)) == written);

    const std::string next = "the next text";
    std::filesystem::permissions(on_disk(path), std::filesystem::perms::owner_write, std::filesystem::perm_options::remove);
    CHECK(!Platform::replace_file(path.c_str(), Platform::bytes_of(next), false) && read_all(path.c_str()) == next);

    {
        // Read by one that lets others rename, and by one that does not.
        std::ifstream reader(on_disk(path), std::ios::binary);
        CHECK(!Platform::replace_file(path.c_str(), Platform::bytes_of("third", 5), true) && read_all(path.c_str()) == "third");
    }
    CHECK(!Platform::replace_file(path.c_str(), Platform::Bytes(), false) && std::filesystem::file_size(on_disk(path)) == 0);
    CHECK(Platform::replace_file(disk.root.c_str(), Platform::bytes_of(next), false));

    size_t left = 0;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(on_disk(disk.root)))
        left += entry.path().extension() == ".tmp";
    CHECK(!left);
}

TEST(files, writers_of_one_file_never_mix)
{
    const Disk disk;
    const std::string path = disk.root + "\\shared.txt";
    std::vector<std::jthread> threads;
    for (char letter = 'a'; letter < 'e'; ++letter)
        threads.emplace_back([&path, letter] {
            const std::string text(20000 + letter, letter);
            for (int i = 0; i < 25; ++i)
                CHECK(!Platform::replace_file(path.c_str(), Platform::bytes_of(text), false));
        });
    threads.clear();
    const std::string text = read_all(path.c_str());
    CHECK(!text.empty() && text == std::string(20000 + text[0], text[0]));
}

TEST(files, a_copy_is_of_the_moment_it_is_made)
{
    const Disk disk;
    const std::string source = disk.root + "\\source.txt", copy = disk.root + "\\copy.txt";
    constexpr u32 LONG_AGO = 1000000000;
    write_file(source, "text", 4);
    CHECK(read_all(source.c_str()) == "text");
    FS.file_copy(source.c_str(), copy.c_str());
    FS.set_file_age(copy.c_str(), LONG_AGO);
    CHECK(read_all(copy.c_str()) == "text" && FS.get_file_age(copy.c_str()) == LONG_AGO);
    FS.file_copy(source.c_str(), copy.c_str());
    const auto there = Platform::file_info(copy.c_str());
    CHECK(FS.get_file_age(copy.c_str()) > LONG_AGO && there && there->modified > s64(LONG_AGO));
}

TEST(files, a_link_that_leads_nowhere_has_its_name)
{
    const Disk disk;
    const std::string target = disk.root + "\\target", link = disk.root + "\\link";
    CHECK(!Platform::name_exists(target.c_str()) && !Platform::name_exists((target + "\\file.txt").c_str()));
    std::filesystem::create_directory(on_disk(target));
    CHECK(Platform::name_exists(target.c_str()));
    std::error_code error;
    std::filesystem::create_directory_symlink(on_disk(target), on_disk(link), error);
    if (error)
        return tests::skip("this user may make no links");
    CHECK(Platform::name_exists(link.c_str()) && Platform::file_info(link.c_str()));
    std::filesystem::remove(on_disk(target));
    CHECK(Platform::name_exists(link.c_str()) && !Platform::file_info(link.c_str()) && Platform::real_path(link.c_str()).empty());
}

TEST(files, settings_survive_a_file_that_was_cut)
{
    const Disk disk;
    const std::string path = disk.root + "\\appdata\\user.ltx", before = path + ".bak", written = path + ".new";
    const auto settings = [](pcstr line) {
        CMemoryWriter text;
        SettingsFile::begin(text);
        text.w_string(line);
        SettingsFile::end(text);
        return std::string(reinterpret_cast<const char*>(text.pointer()), text.size());
    };
    const auto save = [&path](const std::string& text) {
        CMemoryWriter writer;
        writer.w(text.data(), text.size());
        return SettingsFile::save(path.c_str(), writer);
    };
    const auto opened = [&path] {
        IReader* file = SettingsFile::open(path.c_str());
        const std::string text = file ? std::string(static_cast<const char*>(file->begin()), file->length()) : "<none>";
        FS.r_close(file);
        return text;
    };
    const std::string first = settings("volume 1"), second = settings("volume 2"), third = settings("volume 3");
    CHECK(opened() == "<none>" && save(first) && opened() == first && !std::filesystem::exists(on_disk(before)));
    CHECK(save(second) && save(second) && opened() == second && read_all(before.c_str()) == first);
    CHECK(!std::filesystem::exists(on_disk(written)));

    // Cut in the middle or of zeroes: each time the settings of before it.
    write_file(path, second.data(), second.size() / 2);
    CHECK(opened() == first);
    // (What was cut does not take the place of the good copy.)
    CHECK(save(third) && opened() == third && read_all(before.c_str()) == first);
    const std::string zeroes(third.size(), '\0');
    write_file(path, zeroes.data(), zeroes.size());
    CHECK(opened() == first);

    // Cut short between the names: what was being written, or the one of before when that did not reach the disk.
    std::filesystem::remove(on_disk(path));
    write_file(written, third.data(), third.size());
    CHECK(opened() == third);
    write_file(written, zeroes.data(), zeroes.size());
    CHECK(opened() == first);
    // The next save leaves nothing of it, and a file somebody deletes then stays deleted.
    CHECK(save(second) && opened() == second && !std::filesystem::exists(on_disk(written)));
    std::filesystem::remove(on_disk(path));
    CHECK(opened() == "<none>");

    const std::string by_hand = "volume 4\r\n";
    write_file(path, by_hand.data(), by_hand.size());
    CHECK(opened() == by_hand && save(first) && read_all(before.c_str()) == by_hand);
    std::filesystem::remove(on_disk(before));
    write_file(path, first.data(), first.size() / 2);
    CHECK(opened() == first.substr(0, first.size() / 2));
}

TEST(files, a_config_is_saved_over_the_one_of_before)
{
    const Disk disk;
    const std::string path = disk.root + "\\appdata\\options.ltx";
    for (const pcstr value : {"one", "a_longer_value", "two"})
    {
        CInifile config(path.c_str(), false, true, false);
        config.set_override_names(true);
        config.w_string("section", "key", value);
        CHECK(config.save_as());
        CHECK(!xr_strcmp(CInifile(path.c_str()).r_string("section", "key"), value));
    }
}

// What the wishes bring two loaders that take one file after another, as they do beside a game in play: once with nothing of
// the files in the memory, and once with all of it there, where a wish is a second look-up and, of a loose file, a second
// open.
TEST(files_bench, read_ahead)
{
    constexpr size_t files = 400, size = 200 * 1024;
    std::vector<Packed> data(files);
    tests::Random random;
    for (size_t i = 0; i < files; ++i)
    {
        data[i].name = std::format("{}.bin", i);
        data[i].text.resize(size);
        for (char& byte : data[i].text)
            byte = char(random.below(256));
    }

    for (const bool archived : {true, false})
    {
        for (const bool wished : {false, true})
        {
            const Disk disk;
            const std::string root = disk.root + "\\packs\\";
            std::vector<std::string> names, stored;
            if (archived)
            {
                stored.push_back(root + "all.xdb0");
                write_archive(stored.back(), "packed\\", data);
            }
            for (const Packed& file : data)
            {
                names.push_back((archived ? disk.root + "\\packed\\" : root) + file.name);
                if (archived)
                    continue;
                stored.push_back(names.back());
                write_file(names.back(), file.text.data(), file.text.size());
            }
            for (const std::string& file : stored)
            {
                Platform::flush_to_disk(file.c_str());
                Platform::forget_cached_file(file.c_str());
            }
            FS.append_path("$packs$", root.c_str(), nullptr, true);

            const auto read = [&] {
                const tests::Stopwatch watch;
                if (wished)
                    for (const std::string& name : names)
                        ReadAhead::add({}, [&name](ReadAhead::Batch& batch) { batch.file(name.c_str()); });
                std::atomic<size_t> next{};
                std::atomic<u32> touched{};
                {
                    std::vector<std::jthread> loaders;
                    for (int i = 0; i < 2; ++i)
                    {
                        loaders.emplace_back([&] {
                            u32 sum{};
                            for (size_t at; (at = next++) < names.size();)
                            {
                                IReader* file = FS.r_open(names[at].c_str());
                                if (!file)
                                    continue;
                                const u8* const bytes = static_cast<const u8*>(file->pointer());
                                for (size_t byte = 0; byte < size_t(file->length()); byte += 4096)
                                    sum += bytes[byte];
                                FS.r_close(file);
                            }
                            touched += sum;
                        });
                    }
                }
                const double ms = watch.ms();
                CHECK(touched);
                // (The names go with this run.)
                const ReadAhead::Pause rest;
                return ms;
            };
            const double cold = read(), warm = read();
            printf("    %zu files of %zu KB, %s, %s: %.1f ms from the disk, %.1f from the memory\n", files, size / 1024,
                archived ? "in an archive" : "loose", wished ? "read ahead" : "read as they are opened", cold, warm);
        }
    }
}

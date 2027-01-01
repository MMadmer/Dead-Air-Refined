// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the services make of the files a release publishes, which of several addresses they take a file from, and what they tell the
// player of a failure. The files come from outside:
// whatever they hold, nothing of them reaches a path or a package that the author did not name.

#include "xrCore/xrCore.h"
#include "xrServices/BugReportService.h"
#include "xrServices/Mirrors.h"
#include "xrServices/ModCatalog.h"
#include "xrServices/ModRelease.h"
#include "xrServices/ModUpdateService.h"

#include "rule_cases.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>

namespace
{
constexpr std::string_view Digest = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

xr_string descriptor_text(std::string_view schema = "1", std::string_view version = "1.2.0")
{
    xr_string text;
    text.append("[release]\r\nschema = ").append(schema).append("\r\nid = author.mod\r\nversion = ").append(version);
    text.append("\r\nrequires_game = 1.7.0\r\nfiles = 2\r\nunpacked = 30\r\nindex = author.mod-1.2.0.files, 200, ").append(Digest);
    text.append("\r\n[packages]\r\nauthor.mod-1.2.0.zip = 1000, ").append(Digest).append("\r\n");
    return text;
}

bool index_read(std::string_view records, xr_string& error)
{
    ModRelease::Descriptor descriptor;
    ModRelease::FileIndex index;
    const xr_string text = descriptor_text();
    CHECK(ModRelease::ParseDescriptor(text, descriptor, error), "%s", error.c_str());
    return ModRelease::ParseFileIndex("xms-files 1\npack author.mod-1.2.0.zip\n" + xr_string(records), descriptor, index, error);
}

xr_string file(std::string_view numbers, std::string_view path)
{
    return "file " + xr_string(Digest) + " " + xr_string(numbers) + " " + xr_string(path) + "\n";
}

// An address that never says a word.
bool keep_silent(const std::stop_token& stop)
{
    std::mutex lock;
    std::condition_variable_any never;
    std::unique_lock guard(lock);
    never.wait(guard, stop, [] { return false; });
    return false;
}

// Every kind of failure up to `last` has a string of its own in both languages.
template <class Failure>
void check_advice(pcstr (*advice)(Failure), Failure last, pcstr table)
{
    const std::filesystem::path tables =
        std::filesystem::path(GRIZZLY_TESTS_FOLDER) / "../../packaging/dead-air-x64/compatibility/gamedata/configs/text";
    for (pcstr language : {"eng", "rus"})
    {
        std::ifstream file(tables / language / table, std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(file), {}};
        std::set<std::string> ids;
        for (int kind = 1; kind <= static_cast<int>(last); ++kind)
        {
            const std::string id = advice(static_cast<Failure>(kind));
            CHECK(!id.empty() && ids.insert(id).second, "%s: kind %d", table, kind);
            CHECK(text.find("<string id=\"" + id + "\">") != std::string::npos, "%s/%s: %s", language, table, id.c_str());
        }
    }
}
} // namespace

TEST(services, versions_are_compared_by_their_numbers)
{
    using ModRelease::ParseVersion;
    CHECK(ParseVersion("1.10") > ParseVersion("1.9.9"));
    CHECK(ParseVersion("1.2") == ParseVersion("1.2.0.0"));
    CHECK(ParseVersion("1.2.0-beta") == ParseVersion("1.2.0"));
    CHECK(!ParseVersion("next").valid);
    CHECK(ParseVersion("next") < ParseVersion("0.0.1"));
}

TEST(services, a_release_names_its_index_and_packages)
{
    ModRelease::Descriptor descriptor;
    xr_string error;
    CHECK(ModRelease::ParseDescriptor(descriptor_text(), descriptor, error), "%s", error.c_str());
    CHECK(descriptor.id == "author.mod" && descriptor.version == "1.2.0" && descriptor.requiresGame == "1.7.0");
    CHECK(descriptor.index.size == 200 && descriptor.packages.size() == 1 && descriptor.PackageBytes() == 1000);

    // of a format to come the id and the version are read, and nothing is refused
    CHECK(ModRelease::ParseDescriptor(descriptor_text("2"), descriptor, error) && descriptor.schema == 2);
    CHECK(!ModRelease::ParseDescriptor(descriptor_text("1", "latest"), descriptor, error));
    CHECK(!ModRelease::ParseDescriptor("[release]\nschema = 1\nid = author.mod\nversion = 1.0\n", descriptor, error));
    CHECK(!ModRelease::ParseDescriptor(descriptor_text() + "AUTHOR.MOD-1.2.0.ZIP = 5, " + xr_string(Digest) + "\r\n", descriptor, error));
}

TEST(services, a_release_is_of_a_module_that_names_a_folder)
{
    for (const std::string_view id : {"..", "author.mod.", "...", "Author.mod", "a/b"})
    {
        xr_string text = descriptor_text();
        text.replace(text.find("author.mod"), 10, id);
        ModRelease::Descriptor descriptor;
        xr_string error;
        CHECK(!ModRelease::ValidModuleId(id) && !ModRelease::ParseDescriptor(text, descriptor, error), "%s", text.c_str());
    }
    CHECK(ModRelease::ValidModuleId("author.mod") && ModRelease::ValidModuleId("_x-"));
}

TEST(services, an_index_stays_inside_its_packages)
{
    xr_string error;
    CHECK(index_read(file("10 1 0 10 0", "mod.ltx") + file("20 1 10 15 8", "gamedata/scripts/a.script"), error), "%s", error.c_str());

    const xr_string manifest = file("10 1 0 10 0", "mod.ltx");
    CHECK(!index_read(manifest + file("20 1 990 15 8", "a.script"), error), "past the end of the package");
    CHECK(!index_read(manifest + file("20 1 10 15 0", "a.script"), error), "stored, with another size");
    CHECK(!index_read(manifest + file("20 2 10 15 8", "a.script"), error), "a package nobody named");
    CHECK(!index_read(manifest + file("20 1 10 15 8", "../a.script"), error), "outside the module");
    CHECK(!index_read(manifest + file("20 1 10 15 8", "MOD.LTX"), error), "one path twice");
    CHECK(!index_read(manifest, error), "fewer files than the descriptor says");
    CHECK(!index_read(file("10 1 0 10 0", "a.ltx") + file("20 1 10 15 8", "b.ltx"), error), "no manifest");
}

TEST(services, a_path_of_a_release_is_a_plain_one)
{
    for (const pcstr path : {"mod.ltx", "gamedata/configs/a b.ltx", "a/..b/c"})
        CHECK(ModRelease::SafeRelativePath(path), "%s", path);
    for (const pcstr path : {"", "/mod.ltx", "a/", "a//b", "a/../b", "./a", "a\\b", "c:/a", "a/con", "a/nul.txt", "a.", "a ", "a?b"})
        CHECK(!ModRelease::SafeRelativePath(path), "%s", path);

    xr_string why;
    for (const Net::Json& row : tests::rule_cases("catalog_paths"))
        CHECK(ModRelease::CatalogPathAllowed(row.Text("path"), why) == row.Bool("allowed"), "%s", row.Text("path").c_str());
}

TEST(services, a_failure_tells_the_player_what_to_do)
{
    check_advice(BugReportService::Advice, BugReportService::Failure::Unexpected, "dead_air_x64.xml");
    check_advice(ModUpdateService::Advice, ModUpdateService::Failure::Unexpected, "dead_air_x64_mods.xml");
    check_advice(ModCatalog::Advice, ModCatalog::PostFailure::Unexpected, "dead_air_x64_mods.xml");
    check_advice(ModCatalog::Advice, ModCatalog::Trouble::Unexpected, "dead_air_x64_mods.xml");
}

TEST(services, an_author_cannot_call_a_mod_official)
{
    const auto& tags = ModRelease::TagVocabulary();
    CHECK(!tags.empty() && std::ranges::find(tags, xr_string("official")) == tags.end());
}

TEST(services, a_file_comes_from_the_first_address_that_gives_it)
{
    using namespace std::chrono_literals;
    std::atomic<unsigned> asked{}, stopped{};
    const Mirrors::Ask ask = [&](size_t index, const std::function<void()>&, const std::stop_token& stop)
    {
        ++asked;
        switch (index)
        {
        case 0: return false;
        case 1: throw std::runtime_error("no memory");
        case 2:
            keep_silent(stop);
            ++stopped;
            return false;
        default: return true;
        }
    };
    CHECK(Mirrors::First(4, ask, {}, {20ms, 60s}) == size_t{3});
    CHECK(asked == 4 && stopped == 1);
    CHECK(!Mirrors::First(2, ask, {}) && asked == 6);
    CHECK(!Mirrors::First(0, ask, {}));
}

TEST(services, an_address_that_speaks_is_not_hurried)
{
    using namespace std::chrono_literals;
    std::atomic<unsigned> asked{};
    const Mirrors::Ask ask = [&](size_t, const std::function<void()>& heard, const std::stop_token&)
    {
        ++asked;
        for (int piece = 0; piece != 40; ++piece)
        {
            std::this_thread::sleep_for(10ms);
            heard();
        }
        return true;
    };
    CHECK(Mirrors::First(2, ask, {}, {300ms, 60s}) == size_t{0} && asked == 1);
}

TEST(services, silent_addresses_are_given_up)
{
    using namespace std::chrono_literals;
    const Mirrors::Ask silent = [](size_t, const std::function<void()>&, const std::stop_token& stop) { return keep_silent(stop); };
    CHECK(!Mirrors::First(3, silent, {}, {5ms, 20ms}));

    std::stop_source cancel;
    const Mirrors::Ask cancelling = [&cancel](size_t, const std::function<void()>&, const std::stop_token& stop)
    {
        cancel.request_stop();
        return keep_silent(stop);
    };
    CHECK(!Mirrors::First(3, cancelling, cancel.get_token(), {60s, 60s}));
}

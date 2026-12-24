// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Every reader of foreign files (fuzz/fuzz.h) reads its seeds, small whole files, and what once broke it
// (corpus/<target>).
#include "check.h"
#include "fuzz/fuzz.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <system_error>

namespace
{
// A reader may be slow under the sanitizer, but an input is some kilobytes at most.
constexpr double seconds_of_an_input = 5.0;

void read(const fuzz::Target& target, const std::string& what, fuzz::Bytes bytes)
{
    // Told before the reading: a reader that breaks ends the program.
    printf("    %s %s\n", target.name, what.c_str());
    fflush(stdout);
    const auto begun = std::chrono::steady_clock::now();
    fuzz::run(target, bytes);
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count();
    CHECK(took < seconds_of_an_input, "%s %s took %.1f s", target.name, what.c_str(), took);
}
} // namespace

TEST(corpus, every_reader_lives_through_its_files)
{
    fuzz::game_folder();
    // The first trace of a program reads the symbols of all of it, which would be told of the reader that fails first.
    xrDebug::LogStackTrace("The first trace");
    tests::at_end([] {
        std::error_code ignored;
        std::filesystem::remove_all(fuzz::game_folder(), ignored);
    });

    const std::filesystem::path corpus = std::filesystem::path(GRIZZLY_TESTS_FOLDER) / "corpus";
    std::set<std::string> targets;
    for (const fuzz::Target* target = fuzz::first(); target; target = target->next)
    {
        targets.insert(target->name);
        fuzz::Seeds seeds;
        target->seed(seeds);
        CHECK(!seeds.files.empty(), "%s has no seeds", target->name);
        for (size_t i = 0; i < seeds.files.size(); ++i)
        {
            CHECK(!seeds.files[i].empty(), "seed %zu of %s is empty", i, target->name);
            read(*target, "seed " + std::to_string(i), seeds.files[i]);
        }

        std::error_code none;
        for (const auto& entry : std::filesystem::directory_iterator(corpus / target->name, none))
        {
            std::ifstream file(entry.path(), std::ios::binary);
            const std::vector<char> bytes{std::istreambuf_iterator<char>(file), {}};
            read(*target, entry.path().filename().string(), {reinterpret_cast<const u8*>(bytes.data()), bytes.size()});
        }
    }
    for (const auto& folder : std::filesystem::directory_iterator(corpus))
        CHECK(targets.contains(folder.path().filename().string()), "no reader takes corpus/%s",
            folder.path().filename().string().c_str());
}

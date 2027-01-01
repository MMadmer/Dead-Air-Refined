// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The data of the engine (xrCore/Tuning.h): the tables and what stands in configs\engine agree, and a module changes a key.
#include "xrCore/xrCore.h"
#include "xrCore/Tuning.h"
#include "run/life_measures.h"

#include "check.h"
#include "engine_data.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace
{
const std::filesystem::path GAMEDATA = GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata";

std::string text_of(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}
} // namespace

TEST(tuning, every_key_is_read)
{
    const xr_string left = Tuning::Unread(tests::engine_data());
    CHECK(left.empty(), "%s", left.c_str());
}

// A section no table reads is a script's: its name stands in one. The numbers of the life are read with its rows.
TEST(tuning, every_section_has_a_reader)
{
    std::string scripts;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(GAMEDATA / "scripts"))
        if (entry.path().extension() == ".script")
            scripts += text_of(entry.path());
    xr_set<xr_string> read = Tuning::Sections(tests::engine_data());
    life::Measures measures;
    LifeRules::each_measures(measures, [&read](const std::string_view section, auto&) {
        read.insert(LifeRules::engine_section(section));
    });
    for (const CInifile::Sect* section : tests::engine_data().sections())
        CHECK(read.contains(section->Name.c_str()) || scripts.find(section->Name.c_str()) != std::string::npos,
            "[%s] is read by nobody", section->Name.c_str());
}

TEST(tuning, sections_are_the_engines_own)
{
    for (const CInifile::Sect* section : tests::engine_data().sections())
        CHECK(0 == strncmp(section->Name.c_str(), "engine_", 7), "[%s]", section->Name.c_str());
}

TEST(tuning, a_section_is_read)
{
    const std::string text = "[engine_a]\nback = 1.5\nnames = one, two\nthree = 1, 2, 3\n[engine_a_list]\nx = 4\ny = 5\n";
    IReader reader(const_cast<char*>(text.data()), text.size());
    const CInifile settings(&reader);

    struct Values
    {
        float back{};
        xr_vector<shared_str> names;
        std::array<int, 3> three{};
        bool other{};
        int sum{};
    } values;
    const xr_string troubles = Tuning::Read(settings, "engine_a", [&](const Tuning::Section& in) {
        in(values.back, "back", 0.f, 1.f);
        in(values.names, "names");
        in(values.three, "three");
        float missing{};
        in(missing, "missing");
        values.other = in.maybe(missing, "perhaps");
        in.beside("engine_a_list").each<int>([&](pcstr, const int& value) { values.sum += value; });
    });
    CHECK(values.back == 1.f);
    CHECK(values.names.size() == 2 && values.names[1] == "two");
    CHECK(values.three[2] == 3);
    CHECK(!values.other);
    CHECK(values.sum == 9);
    CHECK(troubles == "\n[engine_a] back is not what it may be\n[engine_a] missing is not there");
}

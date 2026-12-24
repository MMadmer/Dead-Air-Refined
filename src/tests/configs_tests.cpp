// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The configs Dead Air itself shipped, read by our reader: every section with what it inherits. They never change, so what
// the reader makes of them never does either; the golden holds a hash for each family of sections (wpn_, ammo_, ...).
#include "xrCore/xrCore.h"
#include "xrCore/xr_ini.h"

#include "check.h"

#include <algorithm>
#include <format>
#include <map>
#include <string>
#include <vector>

namespace
{
struct Family
{
    size_t sections{}, keys{};
    u64 hash{0xcbf29ce484222325};

    void add(std::string_view text)
    {
        // (FNV-1a, with the end of the text in it.)
        for (const char c : text)
            hash = (hash ^ u8(c)) * 0x100000001b3;
        hash = (hash ^ 0xff) * 0x100000001b3;
    }
};

std::string resolved(const CInifile& ini)
{
    std::vector<const CInifile::Sect*> sections;
    for (const auto* section : ini.sections())
        sections.push_back(section);
    std::ranges::sort(sections, [](const auto* a, const auto* b) { return xr_strcmp(a->Name, b->Name) < 0; });

    std::map<std::string, Family> families;
    for (const CInifile::Sect* section : sections)
    {
        const std::string_view name = section->Name.c_str();
        Family& family = families[std::string(name.substr(0, name.find('_')))];
        ++family.sections;
        family.add(name);
        for (const CInifile::Item& item : section->Data)
        {
            ++family.keys;
            family.add(item.first ? item.first.c_str() : "");
            family.add(item.second ? item.second.c_str() : "");
        }
    }
    std::string text;
    for (const auto& [name, family] : families)
        text += std::format("{}\t{} sections, {} keys, {:016x}\n", name, family.sections, family.keys, family.hash);
    return text;
}
} // namespace

TEST(configs, the_original_games_configs_resolve_as_recorded)
{
    if (!tests::mount_game(true))
        return;
    std::string text;
    for (const char* name : {"system.ltx", "game.ltx"})
    {
        string_path path;
        text += std::format("== {}\n", name) + resolved(CInifile(FS.update_path(path, "$game_config$", name)));
    }
    tests::golden("configs/original.txt", text);
}

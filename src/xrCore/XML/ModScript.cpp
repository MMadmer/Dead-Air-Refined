// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "ModScript.h"

#include <algorithm>
#include <ranges>

namespace
{
using Source = CLocatorAPI::Source;
using Versions = xr_vector<CLocatorAPI::file>;

constexpr std::string_view GivesWay = "-- Gives way to the script of a mod.";

bool gives_way(const IReader& script)
{
    return std::string_view(static_cast<pcstr>(script.pointer()), size_t(script.length())).starts_with(GivesWay);
}

// An archive of a mod may hold files it took from the game and left as they were.
bool of_game(const CLocatorAPI::file& version, const Versions& versions)
{
    return std::ranges::any_of(versions, [&](const CLocatorAPI::file& known)
        { return FS.source_of(known) == Source::Game && known.crc == version.crc; });
}
} // namespace

IReader* ModScript::open(pcstr full_name, bool* gave_way)
{
    IReader* reader = FS.r_open(full_name);
    if (!reader || !gives_way(*reader))
        return reader;

    const Versions versions = FS.versions(full_name);
    for (const CLocatorAPI::file& version : versions | std::views::reverse)
    {
        if (FS.source_of(version) != Source::Mod || of_game(version, versions))
            continue;
        if (IReader* theirs = FS.r_open(version))
        {
            FS.r_close(reader);
            if (gave_way)
                *gave_way = true;
            return theirs;
        }
    }
    return reader;
}

bool ModScript::is_read(pcstr full_name)
{
    bool gave_way = false;
    IReader* reader = open(full_name, &gave_way);
    if (!reader)
        return false;
    const bool ours = gives_way(*reader);
    FS.r_close(reader);
    if (gave_way || ours)
        return gave_way;

    const Versions versions = FS.versions(full_name);
    const Source source = versions.empty() ? Source::Game : FS.source_of(versions.back());
    return (source == Source::Mod || source == Source::Disk) && !of_game(versions.back(), versions);
}

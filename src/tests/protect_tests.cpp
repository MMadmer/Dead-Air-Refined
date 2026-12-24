// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Protected mode (docs/dead-air/MOD_CATALOG.md, 9.3): where a script may write while a module of the mod catalog is enabled.
#include "xrCore/xrCore.h"
#include "xrCore/XMS/xms_catalog.h"

#include "check.h"

#include <filesystem>
#include <fstream>
#include <string>

namespace
{
using XMS::Protect::Access;

// The scratch folder is a game whose player switched protection on.
void protect()
{
    [[maybe_unused]] static const bool once = [] {
        const std::filesystem::path game = tests::scratch_path();
        for (const char* folder : {"modules/.catalog", "gamedata/configs", "gamedata/scripts", "appdata", ".dead-air-x64/update-backup"})
            std::filesystem::create_directories(game / folder);
        std::ofstream(game / "modules/.catalog/state.ltx", std::ios::binary) << "[catalog]\nserial = 0\nprotect = 1\n";
        tests::start_file_system();
        return true;
    }();
    CHECK(XMS::Catalog::ProtectedMode());
}

bool allowed(const char* path, Access access)
{
    xr_string why;
    const bool allow = XMS::Protect::Allow((tests::scratch_folder() + "\\" + path).c_str(), access, why);
    CHECK(allow == why.empty(), "a refusal of %s says why", path);
    return allow;
}
} // namespace

TEST(protect, a_script_writes_in_the_game_and_its_data)
{
    protect();
    for (const char* path : {"notes.txt", "appdata\\notes.txt", "gamedata\\configs\\own.ltx", "gamedata\\scripts_list.txt", ".dead-air-x64.txt"})
        CHECK(allowed(path, Access::Write), "%s", path);
    for (const char* path : {"appdata\\own", "gamedata\\configs\\own", "gamedata\\configs"})
        CHECK(allowed(path, Access::WriteDir), "%s", path);
    CHECK(!allowed("gamedata\\configs\\own.dll", Access::Write));
    CHECK(!allowed("..\\outside.txt", Access::Write));
}

// The updater puts back what its journal names at the next start, before the game and outside protection.
TEST(protect, a_script_leaves_the_updates_alone)
{
    protect();
    for (const char* path : {".dead-air-x64\\update-journal.txt", ".dead-air-x64\\update-backup\\gamedata\\configs\\system.ltx",
             ".DEAD-AIR-X64\\Update-Journal.txt", "gamedata\\..\\.dead-air-x64\\update-journal.txt", ".dead-air-x64"})
        CHECK(!allowed(path, Access::Write), "%s", path);
    for (const char* path : {".dead-air-x64", ".dead-air-x64\\", ".dead-air-x64\\update-backup", ".dead-air-x64\\own"})
        CHECK(!allowed(path, Access::WriteDir), "%s", path);
    CHECK(allowed(".dead-air-x64\\update-journal.txt", Access::Read));
}

TEST(protect, a_folder_that_holds_what_is_protected_stays)
{
    protect();
    for (const Access access : {Access::Write, Access::WriteDir})
    {
        CHECK(!allowed("gamedata", access));
        CHECK(!allowed("gamedata\\", access));
        CHECK(!allowed("modules", access));
        CHECK(!allowed("", access));
    }
    CHECK(!allowed("mods", Access::WriteDir), "a folder of modules is not made either");
    const std::filesystem::path data = tests::scratch_path() / "gamedata", aside = tests::scratch_path() / "aside";
    std::filesystem::rename(data, aside);
    CHECK(allowed("gamedata", Access::WriteDir), "a folder that is not there may be made");
    std::filesystem::rename(aside, data);
}

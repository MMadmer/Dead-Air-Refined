// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The console with the commands of the engine, for the suites that need one. It is made once and stays.
#pragma once

#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/xr_level_controller.h"

#include "check.h"

#include <filesystem>
#include <fstream>

void CCC_RegisterCommands();
namespace xray::render { void xrRender_initconsole(); }

namespace tests
{
inline void start_console()
{
    static const bool started = [] {
        // (A command names the languages the game holds: a folder of texts is one.)
        const std::filesystem::path texts = scratch_path() / "gamedata/configs/text/eng";
        std::filesystem::create_directories(texts);
        for (const char* name : {"a.xml", "b.xml"})
            std::ofstream(texts / name) << "<?xml version=\"1.0\" encoding=\"windows-1251\"?>\n<string_table>\n</string_table>\n";
        start_file_system();
        set_settings("[sound]\nocclusion_scale = 0.5\n[string_table]\nlanguage = eng\nfont_prefix =\n");
        Console = xr_new<CConsole>();
        Console->Initialize();
        xray::render::xrRender_initconsole();
        CCC_RegisterCommands();
        CCC_RegisterInput();
        return true;
    }();
    (void)started;
}
} // namespace tests

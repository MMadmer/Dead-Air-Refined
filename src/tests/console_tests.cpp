// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a player's user.ltx, a mod's configs and scripts say to the engine by name: console commands with their defaults and
// limits, game actions with their ids, keys.
#include "xrEngine/stdafx.h"

#include "xrEngine/EngineAPI.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/xr_input.h"
#include "xrEngine/xr_ioc_cmd.h"
#include "xrEngine/xr_level_controller.h"

#include "check.h"

#include <filesystem>
#include <format>
#include <fstream>

void CCC_RegisterCommands();
namespace xray::render { void xrRender_initconsole(); }

namespace
{
void start_console()
{
    static const bool started = [] {
        // (A command names the languages the game holds: a folder of texts is one.)
        const std::filesystem::path texts = std::filesystem::path(tests::scratch_folder()) / "gamedata/configs/text/eng";
        std::filesystem::create_directories(texts);
        for (const char* name : {"a.xml", "b.xml"})
            std::ofstream(texts / name) << "<?xml version=\"1.0\" encoding=\"windows-1251\"?>\n<string_table>\n</string_table>\n";
        tests::start_file_system();
        tests::set_settings("[sound]\nocclusion_scale = 0.5\n[string_table]\nlanguage = eng\nfont_prefix =\n");
        Console = xr_new<CConsole>();
        Console->Initialize();
        xray::render::xrRender_initconsole();
        CCC_RegisterCommands();
        CCC_RegisterInput();
        return true;
    }();
    (void)started;
}

// Commands whose value or choice is a device of this machine or a thing of a running level: only their name is held.
bool asks_what_is_not_here(const char* name)
{
    for (const char* n : {"al_time_factor", "snd_device", "ui_style", "vid_mode", "vid_monitor"})
    {
        if (!strcmp(name, n))
            return true;
    }
    return false;
}
} // namespace

TEST(console, commands)
{
    start_console();
    std::string out;
    for (const auto& [name, command] : Console->Commands)
    {
        IConsole_Command::TStatus status{};
        IConsole_Command::TInfo info{};
        Log("the command", name);
        if (asks_what_is_not_here(name))
            xr_strcpy(status, "(asks the machine or the running level)");
        else
        {
            command->GetStatus(status);
            command->Info(info);
        }
        out += std::format("{}\t{}\t{}\n", name, status, info);
    }
    tests::golden_list("console/commands.txt", out);
}

TEST(console, actions)
{
    std::string out;
    for (const game_action* action = actions; action->action_name; ++action)
        out += std::format("{}\t{}{}\n", action->action_name, int(action->id), action->retired ? "\tretired" : "");
    tests::golden_list("console/actions.txt", out);
}

TEST(console, keys)
{
    std::string out;
    for (const keyboard_key* key = keyboards; key->key_name; ++key)
        out += std::format("{}\t{}\n", key->key_name, key->dik);
    tests::golden_list("console/keys.txt", out);
}

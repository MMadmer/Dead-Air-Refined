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

// Commands whose value or choice is a device of this machine or a thing of the running game: only their name is held.
bool asks_what_is_not_here(const char* name)
{
    for (const char* n : {"snd_device", "ui_style", "vid_mode", "vid_monitor"})
    {
        if (!strcmp(name, n))
            return true;
    }
    return false;
}

std::string status_after(const char* name, const char* argument)
{
    IConsole_Command* command = Console->GetCommand(name);
    command->Execute(argument);
    IConsole_Command::TStatus status{};
    command->GetStatus(status);
    return status;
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
            xr_strcpy(status, "(asks the machine or the running game)");
        else
        {
            command->GetStatus(status);
            command->Info(info);
        }
        out += std::format("{}\t{}\t{}\n", name, status, info);
    }
    tests::golden_list("console/commands.txt", out);
}

// The size of the kept sounds takes what an old user.ltx or preset asks for, at the nearest bound.
TEST(console, a_size_of_another_range)
{
    start_console();
    for (const char* below : {"24", "32", "4", "-1"})
        CHECK(status_after("snd_cache_size", below) == "64");
    CHECK(status_after("snd_cache_size", "128") == "128");
    CHECK(status_after("snd_cache_size", "1000") == "512");
    CHECK(status_after("snd_cache_size", "many") == "512");
    CHECK(status_after("snd_cache_size", "96") == "96");
}

// A retired command takes every line an old user.ltx or preset has for it and keeps answering what the renderer does.
TEST(console, retired)
{
    start_console();
    for (const char* quality : {"st_opt_off", "st_opt_low", "st_opt_medium", "st_opt_high"})
        CHECK(status_after("r2_ssao", quality) == "st_opt_high");
    for (const char* samples : {"st_opt_off", "2x", "4x", "8x"})
        CHECK(status_after("r3_msaa", samples) == "st_opt_off");
    for (const char* mode : {"default", "hdao", "hbao", "gtao"})
        CHECK(status_after("r2_ssao_mode", mode) == "gtao");
    CHECK(status_after("r2_ssao_mode", "disabled") == "disabled");
    CHECK(status_after("r2_ssao_mode", "hbao") == "gtao");
    CHECK(status_after("r2_ssao_hdao", "on").empty());

    // A number keeps what stands within its bounds, for a slider or a script over it.
    float least = 0.f, most = 0.f;
    CHECK(status_after("r2_sun_far", "120") == "120.");
    CHECK(Console->GetFloat("r2_sun_far", least, most) == 120.f);
    CHECK(least == 51.f && most == 500.f);
    CHECK(status_after("r2_sun_far", "100") == "100.");
    CHECK(status_after("lua_gcstep", "0") == "100");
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

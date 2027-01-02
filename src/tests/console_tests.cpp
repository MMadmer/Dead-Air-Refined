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

#include "console.h"
#include "engine_data.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <sstream>

namespace
{
using tests::start_console;

// Commands whose value or choice is a device of this machine or a thing of the running game: only their name is held.
bool asks_what_is_not_here(const char* name)
{
    for (const char* n : {"r__caps", "snd_device", "ui_style", "vid_mode", "vid_monitor"})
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

// The files of the quality presets name the same settings, each a command of the engine and none with one value in all five:
// what the presets have alike is set before them (VULKAN_RENDERER.md, "Quality presets").
TEST(console, presets)
{
    start_console();
    std::array<std::map<std::string, std::string>, 5> presets;
    static constexpr std::array names{"minimum", "low", "default", "high", "extreme"};
    for (size_t i = 0; i < presets.size(); ++i)
    {
        std::ifstream file(GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/configs/rspec_" +
            std::string(names[i]) + ".ltx");
        for (std::string line; std::getline(file, line);)
        {
            std::string setting, value;
            if (std::istringstream(line) >> setting >> value)
                CHECK(presets[i].emplace(setting, value).second, "%s twice in %s", setting.c_str(), names[i]);
        }
        CHECK(!presets[i].empty());
        CHECK(presets[i].size() == presets[0].size(), "%s", names[i]);
    }
    for (const auto& [setting, value] : presets[0])
    {
        CHECK(Console->GetCommand(setting.c_str()) != nullptr, "%s", setting.c_str());
        bool differs = false;
        for (const auto& preset : presets)
        {
            const auto it = preset.find(setting);
            CHECK(it != preset.end(), "%s", setting.c_str());
            differs |= it != preset.end() && it->second != value;
        }
        CHECK(differs, "%s", setting.c_str());
    }
}

// The shaders a release brings compiled are those of the presets: the columns of gvk_shader_options.inl are the numbers of
// the ladder (configs\engine\quality_presets.ltx) and of the presets' files.
TEST(console, the_release_brings_the_shaders_of_every_preset)
{
    start_console();
    std::map<std::string, std::map<std::string, int>> columns;
    const auto column = [&columns](const char* name, const char* picks) {
        std::istringstream words(picks);
        for (std::string word; words >> word;)
            columns[name][word.substr(0, word.find('='))] = std::atoi(word.c_str() + word.find('=') + 1);
    };
#define GVK_PRESET(name, picks) column(#name, picks);
#include "Layers/Vulkan/Shader/gvk_shader_options.inl"

    static constexpr std::array names{"Minimum", "Low", "Default", "High", "Extreme"};
    CHECK(columns.size() == names.size());
    const auto of_ladder = [](const char* key, size_t preset) {
        std::string line = tests::engine_data().r_string("engine_quality_presets", key);
        std::ranges::replace(line, ',', ' ');
        std::istringstream numbers(line);
        int number = -1;
        for (size_t i = 0; i <= preset; ++i)
            numbers >> number;
        return number;
    };
    for (size_t i = 0; i < names.size(); ++i)
    {
        std::string file = names[i];
        file[0] = char(std::tolower(file[0]));
        std::ifstream lines(GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/configs/rspec_" + file + ".ltx");
        std::map<std::string, std::string> settings;
        for (std::string setting, value; lines >> setting >> value;)
            settings[setting] = value;
        // The place of a token in its list, or a switch.
        const auto of_file = [&settings](const char* command) {
            const std::string& value = settings[command];
            CHECK(!value.empty(), "%s", command);
            const xr_token* token = Console->GetXRToken(command);
            if (!token)
                return int(value == "on");
            while (token->name && value != token->name)
                ++token;
            CHECK(token->name != nullptr, "%s %s", command, value.c_str());
            return token->id;
        };

        std::map<std::string, int>& packed = columns[names[i]];
        const auto same = [&](const char* option, int wanted) {
            CHECK(packed[option] == wanted, "%s of %s: packed %d, asked %d", option, names[i], packed[option], wanted);
        };
        same("ShadowMap", of_ladder("sun_map", i));
        same("LensWater", of_ladder("visor_water", i));
        same("ScreenShafts", of_ladder("screen_sun_shafts", i));
        same("Reflections", of_ladder("water_reflection", i));
        same("ReflectionJitter", of_ladder("water_reflection", i) > 0);
        same("SunShafts", of_file("r2_sun_shafts"));
        same("SunQuality", of_file("r2_sun_quality"));
        same("SoftWater", of_file("r2_soft_water"));
        same("SoftParticles", of_file("r2_soft_particles"));
        same("SteepParallax", of_file("r2_steep_parallax"));
    }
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

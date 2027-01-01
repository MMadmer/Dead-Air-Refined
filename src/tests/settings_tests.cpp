// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the player has set has one owner: a volume scripts turn down comes back to his number, a setting of two names is saved
// once, and the order of a new game ends with the load of another.
#include "xrEngine/stdafx.h"

#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/xr_ioc_cmd.h"
#include "xrSound/VolumeHold.h"

#include "console.h"

#include <lua.hpp>

#include <string>

namespace
{
std::string status_of(const char* name)
{
    IConsole_Command::TStatus status{};
    Console->GetCommand(name)->GetStatus(status);
    return status;
}

// The line of user.ltx.
std::string saved_by(const char* name)
{
    CMemoryWriter line;
    Console->GetCommand(name)->Save(&line);
    return {reinterpret_cast<const char*>(line.pointer()), line.size()};
}
} // namespace

TEST(settings, a_volume_turned_by_scripts_comes_back_to_the_players)
{
    VolumeHold hold;
    CHECK(!hold.held() && hold.share() == 1.f);
    CHECK(hold.tell(0.5f) == 0.5f && hold.told(0.5f));

    hold.turn(0.5f, 0.125f);
    CHECK(hold.held() && hold.share() == 0.25f);
    CHECK(hold.tell(0.5f) == 0.125f, "a script is told what it has turned the volume to");

    // He makes it quieter meanwhile: the old number given back is still all of his.
    hold.turn(0.25f, 0.5f);
    CHECK(!hold.held() && hold.share() == 1.f);

    HeldVolume volume;
    volume.scripts.turn(1.f, 0.5f);
    volume.scene.turn(1.f, 0.f);
    CHECK(volume.share() == 0.f);
    volume.scene.release();
    CHECK(volume.share() == 0.5f, "the end of a scene leaves what other scripts hold");
}

TEST(settings, a_setting_of_two_names_is_saved_once)
{
    tests::start_console();
    struct Names
    {
        const char* name;
        const char* other;
    };
    static constexpr Names settings[] = {{"g_finite_bolts", "g_infinite_bolts"}, {"r2_aberration_val", "r2_aberration"},
        {"r2_sss_phase1", "r2_sss_phase0"}, {"r2_tf_mipbias", "r1_tf_mipbias"},
        {"r3_dynamic_wet_surfaces", "r2_dynamic_wet_surfaces"},
        {"r3_dynamic_wet_surfaces_near", "r2_dynamic_wet_surfaces_near"}};
    for (const auto& [name, other] : settings)
    {
        CHECK(saved_by(name) == std::string(name) + " " + status_of(name) + "\r\n", "%s", name);
        CHECK(saved_by(other).empty(), "%s", other);
    }

    // The line an older user.ltx has for the other name is taken.
    const std::string aberration = status_of("r2_aberration_val"), finite = status_of("g_finite_bolts");
    Console->GetCommand("r2_aberration")->Execute("0.5");
    CHECK(status_of("r2_aberration_val") == "0.5");
    Console->GetCommand("r2_aberration_val")->Execute(aberration.c_str());

    int least, most;
    Console->GetCommand("g_infinite_bolts")->Execute("0");
    CHECK(status_of("g_finite_bolts") == "on" && Console->GetInteger("g_infinite_bolts", least, most) == 0);
    Console->GetCommand("g_finite_bolts")->Execute("off");
    CHECK(status_of("g_infinite_bolts") == "1" && Console->GetBool("g_infinite_bolts"));
    Console->GetCommand("g_finite_bolts")->Execute(finite.c_str());
}

TEST(settings, a_load_ends_the_order_of_a_new_game)
{
    lua_State* state = luaL_newstate();
    luaL_openlibs(state);
    bool done = !luaL_loadfile(state,
        GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/scripts/dead_air_x64_new_game.script");
    done = done && !lua_pcall(state, 0, 0, 0) && !luaL_loadstring(state, R"(
        local lines, saves = { new_game_hardcore_mode = "true", new_game_money = "", character = "stalker" }, 0
        axr_main = { config = {
            collect_section = function(_, section)
                local copy = {}
                for key, value in pairs(section == "character_creation" and lines or {}) do copy[key] = value end
                return copy
            end,
            w_value = function(_, _, key, value) lines[key] = value or "" end,
            save = function() saves = saves + 1 end,
        } }
        begin(true)
        assert(lines.new_game_hardcore_mode == "true" and saves == 0, "a new game finds its order")
        begin(false)
        assert(lines.new_game_hardcore_mode == "" and lines.character == "stalker" and saves == 1, "a load drops it")
        begin(false)
        assert(saves == 1, "nothing is left to drop")
    )") && !lua_pcall(state, 0, 0, 0);
    CHECK(done, "%s", done ? "" : lua_tostring(state, -1));
    lua_close(state);
}

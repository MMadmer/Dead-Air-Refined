// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "EngineAPI.h"
#include "Environment.h"
#include "IGame_Persistent.h"
#include "VoxelTerrain.h"
#include "XR_IOConsole.h"
#include "da_climate.h"
#include "da_ice.h"
#include "da_season.h"
#include "da_snow_field.h"
#include "env/GroundPrints.h"
#include "xr_ioc_cmd.h"

namespace
{
// Every weather cycle the environment loaded, by name: what set_weather accepts. The names
// live in packed configs, so the log is the only place a QA rig can read them from.
class CCC_WeatherList : public IConsole_Command
{
public:
    CCC_WeatherList(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr) override
    {
        if (!g_pGamePersistent)
            return;
        const env::Weather& weather = env::services().weather;
        for (const auto& cycle : weather.cycles)
            Msg("* [weather] cycle '%s' (%zu descriptors)", cycle.first.c_str(), cycle.second.size());
        for (const auto& fx : weather.effects)
            Msg("* [weather] fx '%s'", fx.first.c_str());
    }
};

class CCC_WindSeed : public IConsole_Command
{
public:
    CCC_WindSeed(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override
    {
        if (args && *args)
        {
            env::wind_settings.seed = float(atof(args)); // a session that has not begun yet starts from it
            if (g_pGamePersistent)
                env::services().wind.Reseed(env::wind_settings.seed);
            return;
        }
        const env::WindFrame& air = env::frame().wind;
        Msg("* [wind] seed %.1f, time %.1f s%s", air.seed, air.time, env::wind_settings.frozen ? " (frozen)" : "");
    }
    void Info(TInfo& I) override { xr_strcpy(I, "wind_seed [N] - show or pin the wind service seed"); }
};

// env_time_pin h:m[:s] holds the weather clock at that time of day (QA frame parity: the same sky,
// sun and weather blend in every run); -1 or no argument releases it.
class CCC_EnvTimePin : public IConsole_Command
{
public:
    CCC_EnvTimePin(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override
    {
        int h = -1, m = 0, s = 0;
        if (args && *args && scan(args, h, ':', m, ':', s) >= 2 && h >= 0 && h < 24)
            g_env_time_pin = float(h * 3600 + m * 60 + s);
        else
            g_env_time_pin = -1.f;
        Msg("* [env] weather clock %s", g_env_time_pin >= 0.f ? "pinned" : "released");
    }
    void Info(TInfo& I) override { xr_strcpy(I, "env_time_pin [h:m[:s]|-1] - hold or release the weather clock"); }
};

// wind_force N pins the weather ceiling (0 = dead calm, 1 = full gale, 1.25 = the storm
// maximum) regardless of the cycle; -1 or no argument releases it. For tuning and QA.
class CCC_WindForce : public IConsole_Command
{
public:
    CCC_WindForce(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override
    {
        env::wind_settings.force = (args && *args) ? clampr(float(atof(args)), -1.f, 1.25f) : -1.f;
        Msg("* [wind] force %s", env::wind_settings.force >= 0.f ? "pinned" : "released");
    }
    void Info(TInfo& I) override { xr_strcpy(I, "wind_force [0..1.25|-1] - pin or release the wind ceiling"); }
};

class CCC_WindFreeze : public IConsole_Command
{
public:
    CCC_WindFreeze(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override
    {
        bool& frozen = env::wind_settings.frozen;
        frozen = (args && *args) ? atoi(args) != 0 : !frozen;
        Msg("* [wind] %s", frozen ? "frozen" : "running");
    }
    void Info(TInfo& I) override { xr_strcpy(I, "wind_freeze [0|1] - hold the wind field still"); }
};

using namespace xray::frame;

// One season's day, one snow state, one list of its marks and one of the soft ground's for everything of the frame. The
// weather and what it left come before the snow that reads them (docs/dead-air/WEATHER.md).
void run_seasons()
{
    da_season_frame();
    da_climate_frame();
    da_ice_frame();
    da_snow_stamps_publish();
    env::ground::publish();
    da_snow_frame_update();
}

constexpr System systems[]{
    {"seasons", Phase::Time, &run_seasons, Data::Clock | Data::Objects | Data::View, Data::Clock | Data::Weather},
};
} // namespace

namespace xray::weather
{
Table FrameTable() { return {systems}; }

void RegisterConsole()
{
    // r__season and its QA commands (da_season.cpp).
    da_season_register_commands();
    // r__season_weather, r__season_daylight and the climate's QA commands (da_climate.cpp).
    da_climate_register_console();

    CMD4(CCC_Float, "rs_vis_distance", &psVisDistance, 0.4f, 1.5f);

    // 1 = log the live service numbers; 2 = also self-spawn a test blast ring ahead of
    // the camera every 5 s (verifies the ring chain without throwing grenades).
    CMD4(CCC_Integer, "wind_dbg", &ps_e_wind_dbg, 0, 3);
    // wind_seed N re-seeds the service and restarts its clock (the same N replays the
    // same wind - benchmarks, screenshot comparisons); wind_freeze 1 holds the field.
    CMD1(CCC_WindSeed, "wind_seed");
    CMD1(CCC_WeatherList, "weather_list");
    CMD1(CCC_WindFreeze, "wind_freeze");
    CMD1(CCC_WindForce, "wind_force");
    CMD1(CCC_EnvTimePin, "env_time_pin");
}

std::unique_ptr<IEnvironment> CreateEnvironment() { return std::make_unique<CEnvironment>(); }
std::unique_ptr<IVoxelTerrain> CreateVoxelTerrain() { return std::make_unique<CVoxelTerrain>(); }
float FarPlane() { return env::frame().weather.far_plane; }
} // namespace xray::weather

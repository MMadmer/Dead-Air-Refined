#include "stdafx.h"
#pragma hdrstop

#include "Environment.h"
#include "Rain.h"
#include "env/WindVegSound.h"
#include "da_climate.h"
#include "da_snow_field.h"
#include "thunderbolt.h"
#include "xr_efflensflare.h"

#include "IGame_Level.h"
#include "VoxelTerrain.h"
#include "xrCore/Prof.h"
#include "xrCore/Tuning.h"
#include "xrSound/SoundAcoustics.h"

namespace
{
// What the environment tells its services beside the weather (configs\engine\environment.ltx).
struct EnvironmentRules
{
    s64 clock_jump;
    float humidity_clear, humidity_cloud, humidity_fall;

    void Read(const Tuning::Section& in)
    {
        in(clock_jump, "clock_jump");
        in(humidity_clear, "humidity_clear");
        in(humidity_cloud, "humidity_cloud");
        in(humidity_fall, "humidity_fall");
    }
};
const Tuning::Table<EnvironmentRules> g_environment_rules{"engine_environment"};
} // namespace

CEnvironment::CEnvironment()
{
    // The snow and precipitation QA commands (qa_precip, qa_air_temp, qa_snow_state).
    da_snow_register_console();
}

CEnvironment::~CEnvironment()
{
    env::forget_frames();
}

void CEnvironment::load()
{
    if (!eff_Rain)
        eff_Rain = xr_new<CEffect_Rain>();
    if (!eff_LensFlare)
        eff_LensFlare = xr_new<CLensFlare>();
    if (!eff_Thunderbolt)
        eff_Thunderbolt = xr_new<CEffect_Thunderbolt>();
    if (!eff_WindVeg)
        eff_WindVeg = xr_new<CEffect_WindVeg>();

    wind.Load();
    weather.Load(*eff_LensFlare, *eff_Thunderbolt);
    Publish();
}

void CEnvironment::LoadLevel(const shared_str& level)
{
    weather.LoadLevel(level);
    water.LoadProfiles(level);
}

void CEnvironment::unload()
{
    weather.Unload();
    layers.Clear();
    sky.Clear();
    xr_delete(eff_Rain);
    xr_delete(eff_WindVeg);
    xr_delete(eff_LensFlare);
    xr_delete(eff_Thunderbolt);
}

void CEnvironment::save() const
{
    string_path path;
    FS.update_path(path, "$game_config$", "weathers" DELIMITER "environment.ltx");

    CInifile* soc_config = xr_new<CInifile>(path, false, false, false);
    soc_config->w_include("env_ambient.ltx");
    soc_config->w_include("flares.ltx");
    soc_config->w_include("thunderbolt.ltx");
    weather.Save(*soc_config);

    const bool soc_style = !soc_config->sections().empty();
    eff_LensFlare->save(soc_style);
    // XXX: save thunderbolts, sound channels, effects, etc.
    soc_config->save_at_end(soc_style);
    CInifile::Destroy(soc_config);
}

float CEnvironment::GetRainVolume() const { return eff_Rain ? eff_Rain->GetVolume() : 0.f; }

float CEnvironment::GetRainExposure() const { return eff_Rain ? eff_Rain->GetExposure() : 0.f; }

float CEnvironment::GetRainCover() const { return eff_Rain ? eff_Rain->GetCover() : 1.f; }

void CEnvironment::QaRainReport() const
{
    if (eff_Rain)
        eff_Rain->QaReport();
    // The sheet's wind (da_rain_sheet.cpp) and what the local sources, the footprints and the shots' wakes add to it.
    const Fvector& eye = Device.vCameraPosition;
    const Fvector sheet = wind.State().BreezeAt(eye, 6.f), all = wind.State().At(eye, 6.f);
    Msg("[qa] rain wind at the eye %.2f %.2f m/s, with all that is local %.2f %.2f", sheet.x, sheet.z, all.x, all.z);
}

void CEnvironment::SetSeason(float factor)
{
    R_ASSERT2(_valid(factor), "Invalid season factor");
    season = factor;
}

void CEnvironment::Mix()
{
    weather.Mix(Device.vCameraPosition);
    layers.Apply(weather.now);
    sky.Update(weather);
}

env::WindDrive CEnvironment::wind_drive() const
{
    env::WindDrive drive;
    drive.velocity = weather.now.wind_velocity;
    drive.direction = weather.now.wind_direction;
    drive.rain_density = weather.now.rain_density;
    // (A weather effect keeps the gale it is authored with.)
    if (da_climate_outdoors() && !weather.EffectRules())
        drive.climate_ms = std::max(da_climate_now().wind_ms, 0.f);
    drive.storm_ms = weather.now.front.wind_ms;
    drive.storm_way = weather.now.front.way;
    drive.cycle = weather.EffectRules() ? weather.Name() : weather.CycleName();
    return drive;
}

env::WeatherFrame CEnvironment::weather_frame(const SPrecipState& precip) const
{
    // The weather says how much falls, its clouds how much of it at the eye and the phase how much of that is water: snow
    // wets nothing.
    const CEnvDescriptorMixer& e = weather.now;
    const float rain = rain_field.State().here;
    const float share = e.rain_density > EPS_L ? rain / e.rain_density : 1.f;
    env::WeatherFrame w;
    w.clock = weather.Clock();
    w.weight = sky.Weight();
    w.sky_sun = sky.Sun();
    w.far_plane = e.far_plane;
    w.sky_color = e.sky_color;
    w.sky_rotation = e.sky_rotation;
    w.clouds_color = e.clouds_color;
    w.clouds_rotation = e.clouds_rotation;
    w.fog_color = e.fog_color;
    w.fog_density = e.fog_density;
    w.fog_distance = e.fog_distance;
    w.fog_near = e.fog_near;
    w.fog_far = e.fog_far;
    w.ambient = e.ambient;
    w.hemi_color = e.hemi_color;
    w.env_color = {e.env_color.x, e.env_color.y, e.env_color.z, w.weight};
    w.sun_color = e.sun_color;
    w.sun_dir = e.sun_dir;
    w.sun_shafts = e.m_fSunShaftsIntensity;
    w.sun_reflection = e.sun_reflection;
    w.rain_density = rain;
    w.asked_rain = e.rain_density;
    w.rain_color = e.rain_color;
    w.wetness = clampr(e.wetness * share, 0.f, 1.f) * clampr(precip.liquid, 0.f, 1.f);
    w.snow = std::max(e.snow_factor, precip.snow_rate);
    w.season = season;
    w.water_intensity = e.m_fWaterIntensity;
    w.wind_velocity = e.wind_velocity;
    w.front = e.front;
    return w;
}

IEnvironment::OpenWind CEnvironment::TellOpenWind() const
{
    const env::WindFrame& air = env::frame().wind;
    return {air.SteadyBreeze(env::UsualHeight()), {air.field_ofs.x, air.field_ofs.y, air.Swing()}};
}

Fvector CEnvironment::SunlightWay() const
{
    const auto [way, color] = env::frame().KeyLight();
    return color.square_magnitude() > 0.f ? way : Fvector{};
}

void CEnvironment::Publish()
{
    env::EnvironmentFrame& next = env::next_frame();
    next.rain = rain_field.State();
    next.wet = ground.State();
    next.precipitation = da_precip_of(next.rain.here);
    next.weather = weather_frame(next.precipitation);
    next.lightning = eff_Thunderbolt ? eff_Thunderbolt->Light(next.weather) : env::LightningFrame{};
    next.wind = wind.State();
    next.water = water.State();
    if (g_pWorld)
        openness.Follow(voxel_terrain(*g_pWorld));
    next.openness = openness.State();
    env::WindField& sources = next.wind.sources;
    sources.skies.resize(sources.rows.size());
    std::transform(sources.rows.begin(), sources.rows.end(), sources.skies.begin(),
        [&next](const env::WindSourceRow& row) { return next.openness.Sky(row.pos); });
    next.visor = visor;
    env::publish();
}

void CEnvironment::ForgetWorld()
{
    // (First of all: its work may be reading the openness.)
    ground.Reset();
    rain_field.Reset();
    layers.Clear();
    m_game_ms = 0;
    water.Reset();
    openness.Reset();
    da_snow_field_reset();
    weather.LayCycle({});
    weather.SetClimateCycle({});
    Publish();
}

void CEnvironment::OnFrame()
{
    if (!g_pWorld)
        return;

    const Prof::Zone zone("weather");
    layers.Step(Device.fTimeDelta);
    Mix();
    if (weather.TakeCut())
        eff_LensFlare->Invalidate();
    // What falls this frame (rain, sleet or snow), before the wind, the rain and the lightning read it.
    da_precip_tick(*this);

    float delta = Device.fTimeDelta;
    if (delta < 0.f || delta > 1.f)
        delta = 0.03f;
    wind.Update(wind_drive(), delta);

    // (Before a level stands the eye is nowhere yet and the map of its openness is not whole.)
    const bool stands = !g_pGamePersistent->Loading().active();
    const u64 game_ms = g_pWorld->GetEnvironmentGameTime();
    if (stands)
    {
        const bool jumped = Device.dwPrecacheFrame || std::abs(s64(game_ms - m_game_ms)) > g_environment_rules->clock_jump;
        m_game_ms = game_ms;
        rain_field.Update(weather.now, wind.State().cloud_ofs, Device.vCameraPosition, openness.State().map, delta, jumped);
    }
    water.Update(wind.State(), rain_field.State().here, delta);
    eff_LensFlare->OnFrame(weather.now, weather.Factor());
    eff_Thunderbolt->OnFrame(weather.now, weather.Clock(), wind);
    if (stands)
        ground.Update(rain_field.State(), openness.State(), wind.State(), weather, game_ms, delta);
    Publish();

    eff_Rain->OnFrame();
    eff_WindVeg->OnFrame();

    // A clear day is dry, a cloudy one less so, and what falls or stands in the air has all the water it can hold.
    const SDaClimateSample& air = da_climate_now();
    const EnvironmentRules& rules = *g_environment_rules;
    const float humidity = rules.humidity_clear + rules.humidity_cloud * air.cloud +
        rules.humidity_fall * std::min(weather.now.rain_density + air.fog, 1.f);
    // The way of a sound that is far goes through many tongues of the field of gusts: it has the wind of them all.
    GEnv.Sound->set_air(air.t_air, humidity, wind.State().SteadyBreeze(g_sound_wind->height));
}

void CEnvironment::RenderSky()
{
    if (g_pWorld)
        sky.Render(env::frame().weather, *eff_LensFlare);
}

void CEnvironment::RenderFlares()
{
    if (g_pWorld)
        eff_LensFlare->Render(false, true, true);
}

void CEnvironment::RenderLast()
{
    if (!g_pWorld)
        return;
    eff_Thunderbolt->Render();
}

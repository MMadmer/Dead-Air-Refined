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

float CEnvironment::GetRainVolume() { return eff_Rain ? eff_Rain->GetVolume() : 0.f; }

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

env::WeatherFrame CEnvironment::weather_frame() const
{
    // The weather says how much falls and the phase how much of it is water: snow wets nothing.
    const SPrecipState& precip = da_precip();
    const CEnvDescriptorMixer& e = weather.now;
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
    w.rain_density = e.rain_density;
    w.rain_color = e.rain_color;
    w.wetness = e.wetness * clampr(precip.liquid, 0.f, 1.f);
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
    return {air.SteadyBreeze(1.5f), {air.field_ofs.x, air.field_ofs.y, air.Swing()}};
}

void CEnvironment::Publish()
{
    env::EnvironmentFrame& next = env::next_frame();
    next.weather = weather_frame();
    next.lightning = eff_Thunderbolt ? eff_Thunderbolt->Light(next.weather) : env::LightningFrame{};
    next.wind = wind.State();
    next.water = water.State();
    next.precipitation = da_precip();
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

shared_str CEnvironment::SwitchCycle(const shared_str& cycle)
{
    const shared_str before = weather.CycleName();
    weather.SetCycle(cycle, true);
    return before;
}

void CEnvironment::ForgetWorld()
{
    water.Reset();
    openness.Reset();
    da_snow_field_reset();
    Publish();
}

void CEnvironment::OnFrame()
{
    if (!g_pWorld)
        return;

    const Prof::Zone zone("weather");
    Mix();
    if (weather.TakeCut())
        eff_LensFlare->Invalidate();
    // What falls this frame (rain, sleet or snow), before the wind, the rain and the lightning read it.
    da_precip_tick(*this);

    float delta = Device.fTimeDelta;
    if (delta < 0.f || delta > 1.f)
        delta = 0.03f;
    wind.Update(wind_drive(), delta);
    water.Update(wind.State(), weather.now.rain_density, delta);
    eff_LensFlare->OnFrame(weather.now, weather.Factor());
    eff_Thunderbolt->OnFrame(weather.now, weather.Clock(), wind);
    Publish();

    eff_Rain->OnFrame();
    eff_WindVeg->OnFrame();

    // A clear day is dry, a cloudy one less so, and what falls or stands in the air has all the water it can hold.
    const SDaClimateSample& air = da_climate_now();
    GEnv.Sound->set_air(air.t_air, .5f + .3f * air.cloud + .3f * std::min(weather.now.rain_density + air.fog, 1.f));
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

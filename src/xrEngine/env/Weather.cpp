// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "env/Weather.h"

#include "env/EnvironmentFrame.h"
#include "env/SunLight.h"
#include "Render.h"
#include "da_climate.h"
#include "thunderbolt.h"
#include "xr_efflensflare.h"

#include "Common/LevelGameDef.h"
#include "xrCore/Tuning.h"
#include "xrXms/xms_level_things.h"

float psVisDistance = 1.f;

// env_time_pin: the clock of the weather held at one second of the day whatever the level's says (frame parity on the QA
// stand). Negative follows the level.
float g_env_time_pin = -1.f;

namespace
{
struct WeatherMix
{
    float effect_comes, reflections, fog_begins, fog_ends;
    void Read(const Tuning::Section& in)
    {
        in(effect_comes, "effect_comes", 0.f);
        in(reflections, "reflections", 0.f);
        in(fog_begins, "fog_begins", 0.f);
        in(fog_ends, "fog_ends", 0.001f);
    }
};
const Tuning::Table<WeatherMix> g_weather_mix{"engine_weather"};

struct WeatherBefore
{
    float clock, far_plane, fog_distance;
    void Read(const Tuning::Section& in)
    {
        in(clock, "clock", 0.f, DAY_LENGTH);
        in(far_plane, "far_plane", 1.f);
        in(fog_distance, "fog_distance", 1.f);
    }
};
const Tuning::Table<WeatherBefore> g_weather_before{"engine_weather_before"};

struct WeatherClock
{
    float factor, jump, follows;
    void Read(const Tuning::Section& in)
    {
        in(factor, "factor", 0.f);
        in(jump, "jump", 0.f);
        in(follows, "follows", 0.f);
    }
};
const Tuning::Table<WeatherClock> g_weather_clock{"engine_weather_clock"};

struct WeatherStorm
{
    float front_reach, bolt_life, haze;
    void Read(const Tuning::Section& in)
    {
        in(front_reach, "front_reach", 1.f);
        in(bolt_life, "bolt_life", 0.f);
        in(haze, "haze", 0.f, 0.999f);
    }
};
const Tuning::Table<WeatherStorm> g_weather_storm{"engine_weather_storm"};

// The angle's way from a to b is the shorter one: 350 degrees and 10 meet at 0, not at 180.
float mix_angle(float a, float b, float f)
{
    if (const float d = b - a; std::abs(d) > PI)
        b -= PI_MUL_2 * std::round(d / PI_MUL_2);
    return (1.f - f) * a + f * b;
}

// The seconds from one time of the day forward to another, across midnight too.
float time_between(float from, float to) { return from > to ? (DAY_LENGTH - from) + to : to - from; }

// How far `time` is between two keys' times, 0..1; 0 outside them.
float time_weight(float time, float first, float second)
{
    const float length = time_between(first, second);
    if (fis_zero(length, EPS))
        return 0.f;
    const bool inside = first > second ? time >= first || time <= second : time >= first && time <= second;
    return inside ? clampr(time_between(first, time) / length, 0.f, 1.f) : 0.f;
}

bool earlier(const CEnvDescriptor* x, const CEnvDescriptor* y) { return x->exec_time < y->exec_time; }
bool loaded_earlier(const CEnvDescriptor* x, const CEnvDescriptor* y) { return x->exec_time_loaded < y->exec_time_loaded; }

// A weather file may hold helper sections beside its times of day, for them to inherit.
bool is_time(pcstr section)
{
    int hours, minutes, seconds;
    return scan(section, hours, ':', minutes, ':', seconds) == 3;
}

void forget(env::Weather::Set& set)
{
    for (auto& [name, keys] : set)
        for (CEnvDescriptor*& key : keys)
            xr_delete(key);
    set.clear();
}
} // namespace

// ---- The mix --------------------------------------------------------------------------------

float env::FrontFrame::Reach() { return g_weather_storm->front_reach; }

env::WeatherFrame env::NoWeather()
{
    WeatherFrame none;
    none.clock = g_weather_before->clock;
    none.far_plane = g_weather_before->far_plane;
    none.fog_distance = g_weather_before->fog_distance;
    none.fog_near = g_weather_mix->fog_begins * none.fog_distance;
    none.fog_far = g_weather_mix->fog_ends * none.fog_distance;
    return none;
}

CEnvDescriptorMixer::CEnvDescriptorMixer()
    : CEnvDescriptor("00:00:00")
{
    const env::WeatherFrame before = env::NoWeather();
    fog_near = before.fog_near;
    fog_far = before.fog_far;
    use_dynamic_sun_dir = pSettingsGrizzly->read_if_exists<bool>("environment", "dynamic_sun_dir", true);
}

void CEnvDescriptorMixer::begin_pair(const CEnvDescriptor& A, const CEnvDescriptor& B)
{
    ambient_turn = Random.randF();

    const auto both = [](const shared_str& a, const shared_str& b) -> shared_str
    {
        string_path names;
        return strconcat(names, a.c_str() ? a.c_str() : "", "; ", b.c_str() ? b.c_str() : "");
    };
    sky_texture_name = both(A.sky_texture_name, B.sky_texture_name);
    clouds_texture_name = both(A.clouds_texture_name, B.clouds_texture_name);
}

void CEnvDescriptorMixer::lerp(const env::Weather& weather, const CEnvDescriptor& A, const CEnvDescriptor& B, float f,
    const CEnvModifier& Mdf, float modifier_power)
{
    const float fi = 1 - f;

    // Forward from A to B across midnight: a plain mix of 23:00 and 00:00 runs the day backwards within that hour, and the
    // dynamic sun with the moon's flare after it.
    float span = B.exec_time - A.exec_time;
    if (span < 0.f)
        span += DAY_LENGTH;
    exec_time = A.exec_time + f * span;
    if (exec_time >= DAY_LENGTH)
        exec_time -= DAY_LENGTH;

    weight = f;
    modif_power = 1.f / (modifier_power + 1); // the environment itself

    clouds_color.lerp(A.clouds_color, B.clouds_color, f);

    sky_rotation = mix_angle(A.sky_rotation, B.sky_rotation, f);
    clouds_rotation = mix_angle(A.clouds_rotation, B.clouds_rotation, f);

    if (Mdf.use_flags.test(eViewDist))
        far_plane = (fi * A.far_plane + f * B.far_plane + Mdf.far_plane) * psVisDistance * modif_power;
    else
        far_plane = (fi * A.far_plane + f * B.far_plane) * psVisDistance;

    fog_color.lerp(A.fog_color, B.fog_color, f);
    if (Mdf.use_flags.test(eFogColor))
        fog_color.add(Mdf.fog_color).mul(modif_power);

    fog_density = (fi * A.fog_density + f * B.fog_density);
    if (Mdf.use_flags.test(eFogDensity))
    {
        fog_density += Mdf.fog_density;
        fog_density *= modif_power;
    }

    fog_distance = (fi * A.fog_distance + f * B.fog_distance);

    rain_density = fi * A.rain_density + f * B.rain_density;
    // The climate says how much falls (docs/dead-air/WEATHER.md), whatever the cycle draws; a weather effect (a
    // blowout, a psi storm) keeps its own.
    const bool climate = da_climate_outdoors() && !weather.EffectRules();
    if (climate)
        rain_density = clampr(da_climate_now().precip, 0.f, 1.f);
    rain_color.lerp(A.rain_color, B.rain_color, f);
    bolt_period = fi * A.bolt_period + f * B.bolt_period;
    bolt_duration = fi * A.bolt_duration + f * B.bolt_duration;

    // wind
    wind_velocity = fi * A.wind_velocity + f * B.wind_velocity;
    wind_direction = mix_angle(A.wind_direction, B.wind_direction, f);

    m_fSunShaftsIntensity = fi * A.m_fSunShaftsIntensity + f * B.m_fSunShaftsIntensity;
    m_fWaterIntensity = fi * A.m_fWaterIntensity + f * B.m_fWaterIntensity;
    sun_reflection = fi * A.sun_reflection + f * B.sun_reflection;

    wetness = climate ? rain_density : fi * A.wetness + f * B.wetness;
    snow_factor = fi * A.snow_factor + f * B.snow_factor;

    // colors
    sky_color.lerp(A.sky_color, B.sky_color, f);
    if (Mdf.use_flags.test(eSkyColor))
        sky_color.add(Mdf.sky_color).mul(modif_power);

    ambient.lerp(A.ambient, B.ambient, f);
    if (Mdf.use_flags.test(eAmbientColor))
        ambient.add(Mdf.ambient).mul(modif_power);

    hemi_color.lerp(A.hemi_color, B.hemi_color, f);

    if (Mdf.use_flags.test(eHemiColor))
    {
        hemi_color.x += Mdf.hemi_color.x;
        hemi_color.y += Mdf.hemi_color.y;
        hemi_color.z += Mdf.hemi_color.z;
        hemi_color.x *= modif_power;
        hemi_color.y *= modif_power;
        hemi_color.z *= modif_power;
    }

    sun_azimuth = mix_angle(A.sun_azimuth, B.sun_azimuth, f);

    sky_sun = {};
    if (use_dynamic_sun_dir && !GEnv.Render->is_sun_static())
    {
        // The real sun of the season day and the level's clock (the cycle's colours follow it through the sky clock), or
        // the stock one.
        const bool season = da_season_daylight();
        const SDaSun sun =
            season ? da_sun_at(weather.LevelClock(), da_season_day(), sun_azimuth) : env::stock_sun(exec_time, sun_azimuth);
        const auto painted = [season](const CEnvDescriptor& key) -> std::optional<float>
        {
            const std::optional<float> drawn = da_sky_painted_height(key.sky_time);
            return drawn && !season ? env::stock_sun(key.sky_time, key.sun_azimuth).elevation : drawn;
        };
        sky_sun = {{std::sin(sun.azimuth), -std::cos(sun.azimuth)}, sun.elevation, {painted(A), painted(B)}};

        const auto [dir, light] = env::held_over_horizon(sun);
        sun_dir = dir;
        sun_color.lerp(env::through_air(A.sun_color, sky_sun.painted[0], sun.elevation),
            env::through_air(B.sun_color, sky_sun.painted[1], sun.elevation), f);
        sun_color.mul(light);
    }
    else
    {
        R_ASSERT(_valid(A.sun_dir));
        R_ASSERT(_valid(B.sun_dir));
        sun_dir.lerp(A.sun_dir, B.sun_dir, f).normalize();
        R_ASSERT(_valid(sun_dir));
        sun_color.lerp(A.sun_color, B.sun_color, f);
    }
    VERIFY2(sun_dir.y < 0, "Invalid sun direction settings while lerp");

    lens_flare = f < 0.5f ? A.lens_flare : B.lens_flare;
    thunderbolt = f < 0.5f ? A.thunderbolt : B.thunderbolt;
    env_ambient = f < ambient_turn ? A.env_ambient : B.env_ambient;

    derive();
}

void CEnvDescriptorMixer::derive()
{
    const WeatherMix& law = *g_weather_mix;
    fog_near = (1.0f - fog_density) * law.fog_begins * fog_distance;
    fog_far = law.fog_ends * fog_distance;

    if (soc_style)
    {
        env_color =
        {
            sky_color.x * law.reflections + EPS, sky_color.y * law.reflections + EPS,
            sky_color.z * law.reflections + EPS, weight
        };
    }
    else
    {
        env_color =
        {
            hemi_color.x * law.reflections + EPS, hemi_color.y * law.reflections + EPS,
            hemi_color.z * law.reflections + EPS, weight
        };
    }
}

namespace env
{
// ---- The configs ----------------------------------------------------------------------------

Weather::Weather() : m_factor(g_weather_clock->factor)
{
    forget_frames(); // what they say until the first weather is published
    const auto open = [](pcstr name) -> CInifile*
    {
        string_path path;
        return FS.update_path(path, "$game_config$", name, false) ? xr_new<CInifile>(path, true, true, false) : nullptr;
    };
    m_ambients_config = open("environment" DELIMITER "ambients.ltx");
    m_sounds_config = open("environment" DELIMITER "sound_channels.ltx");
    m_effects_config = open("environment" DELIMITER "effects.ltx");
}

Weather::~Weather()
{
    Unload();
    CInifile::Destroy(m_ambients_config);
    CInifile::Destroy(m_sounds_config);
    CInifile::Destroy(m_effects_config);
}

void Weather::Load(CLensFlare& flares, CEffect_Thunderbolt& bolts)
{
    m_flares = &flares;
    m_bolts = &bolts;
    if (cycles.empty())
        LoadCycles();
    if (effects.empty())
        LoadEffects();
}

void Weather::Unload()
{
    Reset();
    forget(cycles);
    forget(effects);
    for (CEnvAmbient*& ambient : ambients)
        xr_delete(ambient);
    ambients.clear();
    m_keys = nullptr;
    m_name = nullptr;
    m_laid_name = nullptr;
    m_climate_cycle = nullptr;
    m_flares = nullptr;
    m_bolts = nullptr;
}

CEnvAmbient* Weather::Ambient(const shared_str& section, const CInifile* config)
{
    for (CEnvAmbient* ambient : ambients)
        if (ambient->name().equal(section))
            return ambient;

    CEnvAmbient* ambient = ambients.emplace_back(xr_new<CEnvAmbient>());
    ambient->load(config ? *config : *m_ambients_config, config ? *config : *m_sounds_config,
        config ? *config : *m_effects_config, section);
    return ambient;
}

CLensFlareDescriptor* Weather::Sun(const shared_str& section) { return m_flares->AppendDef(section); }

SThunderboltCollection* Weather::Bolts(const shared_str& section) { return m_bolts->AppendDef(section); }

void Weather::LoadLevel(const shared_str& level)
{
    modifiers.clear();
    string_path path;
    if (FS.exist(path, "$level$", "level.env_mod"))
    {
        IReader* fs = FS.r_open(path);
        u32 id = 0;
        u32 ver = 0x0015;
        size_t sz;

        while (0 != (sz = fs->find_chunk(id)))
        {
            if (id == 0 && sz == sizeof(u32))
            {
                ver = fs->r_u32();
            }
            else
            {
                modifiers.emplace_back().load(fs, ver);
            }
            id++;
        }
        FS.r_close(fs);
    }
    // what the modules add to the level: modifiers beside the level's own
    {
        XMS::LevelThings things;
        XMS::ReadLevelThings(things);
        for (const XMS::LevelEnv& e : things.envs)
        {
            CEnvModifier& m = modifiers.emplace_back();
            m.position = e.position;
            m.radius = e.radius;
            m.power = e.power;
            m.far_plane = e.far_plane;
            m.fog_color = e.fog_color;
            m.fog_density = e.fog_density;
            m.ambient = e.ambient;
            m.sky_color = e.sky_color;
            m.hemi_color = e.hemi_color;
            m.use_flags.assign(e.use);
        }
    }

    LoadLevelAmbients(level);
}

void Weather::LoadLevelAmbients(const shared_str& level)
{
    string_path path;
    strconcat(sizeof(path), path, "environment" DELIMITER "ambients" DELIMITER, level.c_str(), ".ltx");

    string_path full_path;
    // (A level without a file of its own takes the common ambients back from the level before it.)
    CInifile* level_ambients = xr_new<CInifile>(FS.update_path(full_path, "$game_config$", path), true, true, false);

    for (CEnvAmbient* ambient : ambients)
    {
        shared_str section_name = ambient->name();

        CInifile const* sounds = m_sounds_config;
        CInifile const* effects = m_effects_config;

        // choose a source ini file
        CInifile const* source = nullptr;
        if (level_ambients->section_exist(section_name))
            source = level_ambients;
        else if (m_ambients_config && m_ambients_config->section_exist(section_name))
            source = m_ambients_config;
        else
        {
            if (!pSettings->section_exist(section_name))
                continue;
            source = pSettings;
            sounds = pSettings;
            effects = pSettings;
        }

        // check and reload if needed
        if (xr_strcmp(ambient->get_ambients_config_filename().c_str(), source->fname()))
        {
            ambient->destroy();
            ambient->load(*source, *sounds, *effects, section_name);
        }
    }

    xr_delete(level_ambients);
}

CEnvDescriptor* Weather::Key(const shared_str& time, const CInifile* config, pcstr section)
{
    CEnvDescriptor* key = xr_new<CEnvDescriptor>(time);
    if (config)
        key->load(*this, *config, section);
    return key;
}

void Weather::LoadCycles()
{
    FS_FileSet weathers;
    FS.file_list(weathers, "$game_weathers$", FS_ListFiles, "*.ltx");

    // CoP style weather config
    xr_string id;
    for (const auto& file : weathers)
    {
        pcstr fileName = file.name.c_str();
        const size_t length = xr_strlen(fileName);
        id.assign(fileName, length - 4);
        Keys& keys = cycles[id.c_str()];

        string_path file_path;
        FS.update_path(file_path, "$game_weathers$", fileName);
        CInifile* config = CInifile::Create(file_path);

        auto& sections = config->sections();
        keys.reserve(sections.size());

        for (const auto& section : sections)
            if (is_time(section->Name.c_str()))
                keys.emplace_back(Key(section->Name, config));

        CInifile::Destroy(config);
    }

    // ShoC style weather config
    u32 weatherCount = 0;
    if (pSettings->section_exist("weathers"))
    {
        weatherCount = pSettings->line_count("weathers");
        Log("~ ShoC style weather config detected");
    }

    for (u32 weatherIdx = 0; weatherIdx < weatherCount; ++weatherIdx)
    {
        pcstr weatherName, weatherSection;
        if (pSettings->r_line("weathers", weatherIdx, &weatherName, &weatherSection))
        {
            const u32 envCount = pSettings->line_count(weatherSection);

            Keys& keys = cycles[weatherName];
            keys.reserve(envCount);
            keys.soc_style = true;

            pcstr executionTime, envSection;
            for (u32 envIdx = 0; envIdx < envCount; ++envIdx)
            {
                if (pSettings->r_line(weatherSection, envIdx, &executionTime, &envSection))
                {
                    keys.emplace_back(Key(executionTime, pSettings, envSection));
                }
            }
        }
    }

    R_ASSERT2(!cycles.empty(), "Empty weathers.");

    for (auto& cycle : cycles)
    {
        R_ASSERT3(cycle.second.size() > 1, "Environment in weather must >=2", cycle.first.c_str());
        std::sort(cycle.second.begin(), cycle.second.end(), loaded_earlier);
        for (CEnvDescriptor* key : cycle.second)
            key->sky_time = key->exec_time_loaded;
    }

    SetCycle(cycles.begin()->first);
}

void Weather::LoadEffects()
{
    FS_FileSet weathersEffects;
    FS.file_list(weathersEffects, "$game_weather_effects$", FS_ListFiles, "*.ltx");

    xr_string id;
    for (const auto& file : weathersEffects)
    {
        pcstr fileName = file.name.c_str();
        const size_t length = xr_strlen(fileName);
        id.assign(fileName, length - 4);
        Keys& keys = effects[id.c_str()];

        string_path file_name;
        FS.update_path(file_name, "$game_weather_effects$", fileName);
        CInifile* config = CInifile::Create(file_name);

        const auto& sections = std::as_const(*config).sections();
        keys.reserve(sections.size() + 2);

        keys.emplace_back(Key("00:00:00", nullptr));
        keys.back()->dont_save = true;

        float last = 0.f;
        for (const auto& section : sections)
            if (is_time(section->Name.c_str()))
            {
                keys.emplace_back(Key(section->Name, config));
                last = std::max(last, keys.back()->exec_time_loaded);
            }

        keys.timeline.Load(*config, *this, id.c_str(), last);
        CInifile::Destroy(config);

        // (A timeline alone is an effect that has no sky of its own.)
        if (keys.size() == 1 && keys.timeline)
        {
            xr_delete(keys.back());
            keys.clear();
            continue;
        }

        keys.emplace_back(Key("24:00:00", nullptr));
        keys.back()->exec_time_loaded = DAY_LENGTH;
        keys.back()->dont_save = true;
    }

    // ShoC style weather effects config
    u32 weatherEffectsCount = 0;
    if (pSettings->section_exist("weather_effects"))
    {
        weatherEffectsCount = pSettings->line_count("weather_effects");
        Log("~ ShoC style weather effects config detected");
    }

    for (u32 weatherIdx = 0; weatherIdx < weatherEffectsCount; ++weatherIdx)
    {
        pcstr weatherName, weatherSection, envSection;
        if (pSettings->r_line("weather_effects", weatherIdx, &weatherName, &weatherSection))
        {
            Keys& keys = effects[weatherName];
            keys.soc_style = true;
            keys.emplace_back(Key("00:00:00", nullptr));
            keys.back()->dont_save = true;

            const u32 envCount = pSettings->line_count(weatherSection);
            pcstr executionTime;
            for (u32 envIdx = 0; envIdx < envCount; ++envIdx)
            {
                if (pSettings->r_line(weatherSection, envIdx, &executionTime, &envSection))
                {
                    keys.emplace_back(Key(executionTime, pSettings, envSection));
                }
            }

            keys.emplace_back(Key("24:00:00", nullptr));
            keys.back()->exec_time_loaded = DAY_LENGTH;
            keys.back()->dont_save = true;
        }
    }

    for (auto& fx : effects)
    {
        R_ASSERT3(fx.second.timeline || fx.second.size() > 1, "Environment in weather must >=2", fx.first.c_str());
        std::sort(fx.second.begin(), fx.second.end(), loaded_earlier);
    }
}

void Weather::Save(CInifile& soc_config) const
{
    SaveSet(cycles, soc_config, "$game_weathers$", "environment" DELIMITER "weathers", "weathers");
    SaveSet(effects, soc_config, "$game_weather_effects$", "environment" DELIMITER "weather_effects", "weather_effects");
}

void Weather::SaveSet(const Set& set, CInifile& soc_config, pcstr place, pcstr folder, pcstr soc_list) const
{
    string_path path;
    if (!FS.update_path(path, place, "", false))
        FS.update_path(path, "$game_config$", folder);

    string_path soc_path;
    FS.update_path(soc_path, "$game_config$", "weathers" DELIMITER "weather_");

    for (const auto& [name, keys] : set)
    {
        string_path list;
        if (keys.soc_style)
        {
            strconcat(list, "weather_", name.c_str(), ".ltx");
            soc_config.w_include(list);
            strconcat(list, "sect_weather_", name.c_str());
            soc_config.w_string(soc_list, name.c_str(), list);
        }

        string_path file;
        strconcat(file, keys.soc_style ? soc_path : path, name.c_str(), ".ltx");
        CInifile* config = xr_new<CInifile>(file, false, false, true);
        for (const CEnvDescriptor* key : keys)
        {
            if (key->dont_save)
                continue;
            string_path section;
            if (keys.soc_style)
            {
                strconcat(section, "weather_", name.c_str(), "_", key->m_identifier.c_str());
                std::replace(section, section + xr_strlen(section), ':', '_');
                config->w_string(list, key->m_identifier.c_str(), section);
            }
            key->save(*config, keys.soc_style ? section : nullptr);
        }
        keys.timeline.Save(*config);
        CInifile::Destroy(config);
    }
}

// ---- The clock ------------------------------------------------------------------------------

float Weather::Normalize(float time)
{
    R_ASSERT2(_valid(time), "Invalid environment time");
    if (time >= 0.f && time <= DAY_LENGTH)
        return time;

    time = fmodf(time, DAY_LENGTH);
    if (fis_zero(time))
        return 0.f;
    return time < 0.f ? time + DAY_LENGTH : time;
}

void Weather::Skip(float seconds)
{
    m_clock = Normalize(m_clock + seconds);
    if (EffectRules())
        MoveEffect(0.f, seconds);
}

void Weather::SetClock(float level_time, float factor)
{
    const bool pinned = g_env_time_pin >= 0.f;
    if (pinned)
        level_time = g_env_time_pin;

    // The cycles' dawn and dusk land on the season's sunrise and sunset. An effect holds the offset, its keys are laid on
    // the clock it started on; after it, a jump of the season or the option switched, the offset eases over to the new one
    // at so many seconds of the sky a second.
    const auto shorter = [](float v) { return v - DAY_LENGTH * std::floor(v / DAY_LENGTH + 0.5f); };
    const float target = shorter(da_sky_clock(level_time, da_season_day()) - level_time);
    const bool first = m_offset_at < 0.f;
    const float step = first ? DAY_LENGTH : std::abs(shorter(level_time - m_offset_at));
    const float jump = g_weather_clock->jump;
    if (pinned || step > jump)
    {
        // A load, a pinned clock, a sleep or a jump of the time: the sky of the new moment at once.
        m_offset = target;
        m_jumped |= !first && step > jump;
    }
    else if (!EffectRules())
    {
        const float most = g_weather_clock->follows * std::max(step, 1.f);
        m_offset += clampr(shorter(target - m_offset), -most, most);
    }
    m_offset_at = level_time;
    const float before = std::exchange(m_level_clock, level_time);

    const float clock = Normalize(level_time + m_offset);
    // (An effect without keys has nothing laid on the sky's clock, which goes on moving over the level's.)
    if (m_effect)
        m_effect_time -= EffectRules() ? time_between(m_clock, clock) : time_between(before, level_time);
    m_clock = clock;
    m_factor = factor;
}

// ---- What plays -----------------------------------------------------------------------------

CEnvDescriptor* Weather::At(const Keys& keys, float time)
{
    const auto at = std::lower_bound(keys.begin(), keys.end(), time,
        [](const CEnvDescriptor* key, float value) { return key->exec_time < value; });
    return at == keys.end() ? keys.front() : *at;
}

std::pair<CEnvDescriptor*, CEnvDescriptor*> Weather::Around(const Keys& keys, float time)
{
    const auto at = std::lower_bound(keys.begin(), keys.end(), time,
        [](const CEnvDescriptor* key, float value) { return key->exec_time < value; });
    CEnvDescriptor* before = at == keys.begin() ? keys.back() : *std::prev(at);
    return {before, at == keys.end() ? keys.front() : *at};
}

void Weather::Use(CEnvDescriptor* first, CEnvDescriptor* second)
{
    R_ASSERT2(!first == !second, "The weather goes from one key to another: it needs both of them or none");
    pair[0] = first;
    pair[1] = second;
    if (first)
        now.begin_pair(*first, *second);
}

void Weather::Play(const shared_str& name, Keys& keys)
{
    m_keys = &keys;
    m_name = name;
    now.soc_style = keys.soc_style;
}

void Weather::Reset()
{
    if (std::exchange(m_effect, false))
        if (const auto cycle = cycles.find(CycleName()); cycle != cycles.end())
            Play(cycle->first, cycle->second);
    now.env_ambient = nullptr;
    now.lens_flare = nullptr;
    now.thunderbolt = nullptr;
    Use(nullptr, nullptr);
    m_cut = true;
}

Weather::Set::iterator Weather::FindCycle(const shared_str& name)
{
    R_ASSERT2(name.size(), "Empty weather name");
    const auto it = cycles.find(name);
    if (it == cycles.end())
        Msg("! Invalid weather name: %s", name.c_str());
    else
        R_ASSERT3(!it->second.empty(), "Weather cycle has no descriptors", name.c_str());
    return it;
}

void Weather::SetCycle(const shared_str& name, bool forced)
{
    const auto it = FindCycle(name);
    if (it == cycles.end())
        return;
    m_cycle_name = it->first;
    if (m_laid_name.empty())
        ShowCycle(it, forced);
}

void Weather::LayCycle(const shared_str& name)
{
    if (!xr_strcmp(name, m_laid_name))
        return;
    const auto it = FindCycle(name.size() ? name : m_cycle_name);
    if (it == cycles.end())
        return;
    m_laid_name = name;
    ShowCycle(it, true);
}

void Weather::ShowCycle(Set::iterator cycle, bool forced)
{
    if (forced)
        Reset();
    if (!EffectRules())
    {
        // (An effect without keys goes on over the new cycle and stays the weather's name.)
        const shared_str playing = m_effect ? m_name : cycle->first;
        Play(playing, cycle->second);
    }
    if (forced)
    {
        const auto [first, second] = Around(cycle->second, m_clock);
        Use(first, second);
    }
}

bool Weather::PlayEffect(const shared_str& name)
{
    // (The callers do not look at the answer: a surge whose effect is refused runs on under a clear sky, and the log is
    // where the reason is to be found.)
    if (m_effect)
    {
        Msg("! SetWeatherFX [%s]: refused, effect [%s] is already playing", name.c_str() ? name.c_str() : "", m_name.c_str());
        return false;
    }
    R_ASSERT2(name.size(), "Empty weather effect name");
    const auto it = effects.find(name);
    R_ASSERT3(it != effects.end(), "Invalid weather effect name.", name.c_str());
    // A save made in the middle of a surge resumes its manager before the first keys are chosen.
    if (!m_keys || !pair[0] || !pair[1])
    {
        Msg("! SetWeatherFX [%s]: refused, the base weather pair is not selected yet", name.c_str());
        return false;
    }

    Keys& cycle = *m_keys;
    Keys& effect = it->second;
    const float transition = g_weather_mix->effect_comes * m_factor;
    m_timeline = &effect.timeline;
    if (effect.empty())
    {
        m_effect = true;
        m_effect_end = nullptr;
        m_effect_length = effect.timeline.Length() + transition;
        m_effect_time = transition + m_effect_length;
        m_name = it->first;
        return true;
    }
    R_ASSERT3(effect.size() >= 3, "Weather effect requires a transition, body, and terminator", name.c_str());

    const float start = m_clock + transition;
    const float length = time_between(pair[0]->exec_time, pair[1]->exec_time);
    const float left = time_between(m_clock, pair[1]->exec_time);

    // Its first two keys are the weather of now, held to the moment the body begins, and its last one the weather that
    // will be there when the body is over.
    std::sort(effect.begin(), effect.end(), loaded_earlier);
    CEnvDescriptor* first = effect[0];
    CEnvDescriptor* second = effect[1];
    CEnvDescriptor* body_end = effect[effect.size() - 2];
    CEnvDescriptor* last = effect.back();
    if (fis_zero(left, EPS))
    {
        first->copy(*pair[1]);
        first->exec_time = Normalize(m_clock);
    }
    else
    {
        first->copy(*pair[0]);
        first->exec_time = Normalize(m_clock - ((transition / left) * length - transition));
    }
    second->copy(*pair[1]);
    second->exec_time = Normalize(start);
    for (auto key = effect.begin() + 2; key != effect.end() - 1; ++key)
        (*key)->exec_time = Normalize(start + (*key)->exec_time_loaded);
    m_after[0] = At(cycle, body_end->exec_time);
    m_after[1] = At(cycle, m_after[0]->exec_time + 0.5f);
    last->copy(*m_after[0]);
    last->exec_time = Normalize(body_end->exec_time + transition);
    std::sort(effect.begin(), effect.end(), earlier);

    m_effect = true;
    m_effect_end = last;
    m_effect_time = time_between(m_clock, last->exec_time);
    m_effect_length = body_end->exec_time_loaded + transition;
    Play(it->first, effect);
    Use(first, second);
    return true;
}

bool Weather::PlayEffectFrom(const shared_str& name, float time_left)
{
    if (!PlayEffect(name))
        return false;
    if (!EffectRules())
    {
        m_effect_time = time_left;
        return true;
    }

    MoveEffect(m_effect_time, time_left);
    m_effect_time = time_left;
    const auto [first, second] = Around(*m_keys, m_clock);
    Use(first, second);
    return true;
}

void Weather::MoveEffect(float from, float to)
{
    for (CEnvDescriptor* key : *m_keys)
        key->exec_time = Normalize(key->exec_time - from + to);
    std::sort(m_keys->begin(), m_keys->end(), earlier);
}

void Weather::StopEffect()
{
    if (!m_effect)
        return;
    const auto cycle = cycles.find(CycleName());
    R_ASSERT3(cycle != cycles.end(), "Invalid weather cycle after weather effect", CycleName().c_str());

    const bool ruled = EffectRules();
    m_effect = false;
    Play(cycle->first, cycle->second);
    if (!ruled)
        return;
    R_ASSERT2(m_after[0] && m_after[1], "Weather effect has no valid destination pair");
    Use(m_after[0], m_after[1]);
}

// ---- The moment -----------------------------------------------------------------------------

void Weather::Step()
{
    VERIFY(m_keys);
    // The clock jumped past the pair: a step to the next key would keep the evening's sky until the evening comes again.
    if (!pair[0] || (m_jumped && !EffectRules()))
    {
        m_jumped = false;
        const auto [first, second] = Around(*m_keys, m_clock);
        Use(first, second);
        return;
    }

    const float from = pair[0]->exec_time, to = pair[1]->exec_time;
    if (from > to ? m_clock > to && m_clock < from : m_clock > to)
        Use(pair[1], At(*m_keys, m_clock));
}

const CEnvDescriptor* Weather::Next() const
{
    if (!pair[1] || !m_keys)
        return nullptr;
    if (EffectRules() && pair[1] == m_effect_end)
        return m_after[1];
    return At(*m_keys, pair[1]->exec_time + 0.5f);
}

float Weather::PairLeft() const
{
    return pair[1] ? time_between(m_clock, pair[1]->exec_time) / std::max(m_factor, EPS_L) : 0.f;
}

void Weather::Mix(const Fvector& eye)
{
    if (m_effect && m_effect_time <= 0.f)
        StopEffect();
    Step();

    CEnvModifier added{};
    float power = 0.f;
    for (const CEnvModifier& modifier : modifiers)
        power += added.sum(modifier, eye);

    now.lerp(*this, *pair[0], *pair[1], time_weight(m_clock, pair[0]->exec_time, pair[1]->exec_time), added, power);
    now.own_rain = now.rain_density;
    now.front = {};
    if (const Timeline* storm = Storm())
        Blow(*storm, eye);
}

void Weather::Blow(const Timeline& storm, const Fvector& eye)
{
    // It comes and goes with the seconds the weather goes over into the effect and back.
    const float over = std::max(g_weather_mix->effect_comes * m_factor, EPS_L);
    const float share = clampr(std::min(m_effect_length + over - m_effect_time, m_effect_time) / over, 0.f, 1.f);
    const float time = StormTime(eye);
    const auto part = [&](Timeline::Track track) { return clampr(share * storm.Value(track, time), 0.f, 1.f); };

    if (const Timeline::Phase* phase = storm.At(time); phase && phase->ambient)
        now.env_ambient = phase->ambient;

    now.front.way = storm.Way();
    now.front.wind_ms = std::max(share * storm.Value(Timeline::wind, time), 0.f);
    const auto along = [&](auto& places, Timeline::Track track)
    {
        const float middle = 0.5f * float(places.size() - 1);
        for (size_t i = 0; i < places.size(); ++i)
        {
            const float ahead = FrontFrame::Reach() * (float(i) / middle - 1.f);
            const float there = StormTime(Fvector().set(eye.x + now.front.way.x * ahead, eye.y, eye.z + now.front.way.y * ahead));
            places[i] = clampr(share * storm.Value(track, there), 0.f, 1.f);
        }
    };
    along(now.front.clouds, Timeline::clouds);
    along(now.front.rain, Timeline::rain);

    if (const float rain = part(Timeline::rain); rain > now.rain_density)
    {
        now.rain_density = rain;
        now.wetness = std::max(now.wetness, rain);
    }

    if (storm.Bolts())
        now.thunderbolt = storm.Bolts();
    now.front.strikes = now.thunderbolt ? std::max(share * storm.Value(Timeline::lightning, time), 0.f) : 0.f;
    if (now.front.strikes > EPS_L)
    {
        // The weather says it by the seconds from one strike to the next.
        const float period = 60.f / now.front.strikes;
        now.bolt_period = now.bolt_period > EPS_L ? std::min(now.bolt_period, period) : period;
        now.bolt_duration = std::max(now.bolt_duration, g_weather_storm->bolt_life);
    }

    const float view = 1.f - g_weather_storm->haze * part(Timeline::haze);
    now.fog_distance *= view;
    now.fog_near *= view;
    now.fog_far *= view;

    const float light = 1.f - part(Timeline::shade);
    for (Fvector3* color : {&now.sky_color, &now.fog_color, &now.ambient, &now.sun_color})
        color->mul(light);
    for (Fvector4* color : {&now.clouds_color, &now.hemi_color, &now.env_color})
        color->set(color->x * light, color->y * light, color->z * light, color->w);
}
} // namespace env

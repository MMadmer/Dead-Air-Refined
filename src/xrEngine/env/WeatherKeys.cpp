// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "env/WeatherKeys.h"

#include "env/Weather.h"
#include "thunderbolt.h"
#include "xr_efflensflare.h"

#include "Common/LevelGameDef.h"
#include "Common/object_broker.h"

void CEnvModifier::load(IReader* fs, u32 version)
{
    use_flags.one();
    fs->r_fvector3(position);
    radius = fs->r_float();
    power = fs->r_float();
    far_plane = fs->r_float();
    fs->r_fvector3(fog_color);
    fog_density = fs->r_float();
    fs->r_fvector3(ambient);
    fs->r_fvector3(sky_color);
    fs->r_fvector3(hemi_color);

    if (version >= 0x0016)
    {
        use_flags.assign(fs->r_u16());
    }
}

float CEnvModifier::sum(const CEnvModifier& M, const Fvector3& view)
{
    float _dist_sq = view.distance_to_sqr(M.position);
    if (_dist_sq >= (M.radius * M.radius))
        return 0;

    float _att = 1 - _sqrt(_dist_sq) / M.radius; //[0..1];
    float _power = M.power * _att;

    if (M.use_flags.test(eViewDist))
    {
        far_plane += M.far_plane * _power;
        use_flags.set(eViewDist, true);
    }
    if (M.use_flags.test(eFogColor))
    {
        fog_color.mad(M.fog_color, _power);
        use_flags.set(eFogColor, true);
    }
    if (M.use_flags.test(eFogDensity))
    {
        fog_density += M.fog_density * _power;
        use_flags.set(eFogDensity, true);
    }

    if (M.use_flags.test(eAmbientColor))
    {
        ambient.mad(M.ambient, _power);
        use_flags.set(eAmbientColor, true);
    }

    if (M.use_flags.test(eSkyColor))
    {
        sky_color.mad(M.sky_color, _power);
        use_flags.set(eSkyColor, true);
    }

    if (M.use_flags.test(eHemiColor))
    {
        hemi_color.mad(M.hemi_color, _power);
        use_flags.set(eHemiColor, true);
    }

    return _power;
}

//-----------------------------------------------------------------------------
// Environment ambient
//-----------------------------------------------------------------------------
void CEnvAmbient::SSndChannel::load(const CInifile& config, pcstr sect, pcstr sectionToReadFrom)
{
    m_load_section = sectionToReadFrom ? sectionToReadFrom : sect;

    if (config.read_if_exists(m_sound_dist, m_load_section, "sound_dist"))
    {
        if (m_sound_dist.x > m_sound_dist.y)
            std::swap(m_sound_dist.x, m_sound_dist.y);
        config.read_if_exists(m_sound_dist.x, m_load_section, "min_distance");
        config.read_if_exists(m_sound_dist.y, m_load_section, "max_distance");
    }
    else
    {
        m_sound_dist.x = config.r_float(m_load_section, "min_distance");
        m_sound_dist.y = config.r_float(m_load_section, "max_distance");
        R_ASSERT2(m_sound_dist.y > m_sound_dist.x, sect);
    }

    Ivector2 staticPeriod;
    Ivector4 period;
    if (config.try_read_if_exists(period, m_load_section, "sound_period")) // Pre Clear Sky
    {
        config.read_if_exists(period.x, m_load_section, "period0");
        config.read_if_exists(period.y, m_load_section, "period1");
        config.read_if_exists(period.z, m_load_section, "period2");
        config.read_if_exists(period.w, m_load_section, "period3");
        m_sound_period.set(period.mul(1000));
    }
    else if (config.read_if_exists(staticPeriod, m_load_section, "sound_period")) // SOC
    {
        period = { staticPeriod.x, staticPeriod.y, staticPeriod.x, staticPeriod.y };
        config.read_if_exists(period.x, m_load_section, "period0");
        config.read_if_exists(period.y, m_load_section, "period1");
        config.read_if_exists(period.z, m_load_section, "period2");
        config.read_if_exists(period.w, m_load_section, "period3");
        m_sound_period.set(period.mul(1000));
    }
    else // COP
    {
        m_sound_period.x = config.r_s32(m_load_section, "period0");
        m_sound_period.y = config.r_s32(m_load_section, "period1");
        m_sound_period.z = config.r_s32(m_load_section, "period2");
        m_sound_period.w = config.r_s32(m_load_section, "period3");
    }

    R_ASSERT(m_sound_period.x <= m_sound_period.y && m_sound_period.z <= m_sound_period.w);

    pcstr snds = config.r_string(m_load_section, "sounds");
    const int cnt = _GetItemCount(snds);
    string_path tmp;
    R_ASSERT3(cnt, "sounds empty", m_load_section.c_str());

    m_sounds.resize(cnt);

    for (int k = 0; k < cnt; ++k)
    {
        _GetItem(snds, k, tmp);
        m_sounds[k].create(tmp, st_Effect, sg_SourceType);
    }
}

CEnvAmbient::SEffect* CEnvAmbient::create_effect(const CInifile& config, pcstr id)
{
    SEffect* result = xr_new<SEffect>();
    result->life_time = iFloor(config.r_float(id, "life_time") * 1000.f);
    result->particles = config.r_string(id, "particles");
    VERIFY(result->particles.size());
    result->offset = config.r_fvector3(id, "offset");
    result->wind_gust_factor = config.r_float(id, "wind_gust_factor");

    if (config.line_exist(id, "sound"))
        result->sound.create(config.r_string(id, "sound"), st_Effect, sg_SourceType);

    if (config.line_exist(id, "wind_blast_strength"))
    {
        result->wind_blast_strength = config.r_float(id, "wind_blast_strength");
        result->wind_blast_direction.setHP(deg2rad(config.r_float(id, "wind_blast_longitude")), 0.f);
        result->wind_blast_in_time = config.r_float(id, "wind_blast_in_time");
        result->wind_blast_out_time = config.r_float(id, "wind_blast_out_time");
        return (result);
    }

    result->wind_blast_strength = 0.f;
    result->wind_blast_direction.set(0.f, 0.f, 1.f);
    result->wind_blast_in_time = 0.f;
    result->wind_blast_out_time = 0.f;

    return (result);
}

CEnvAmbient::SSndChannel* CEnvAmbient::create_sound_channel(const CInifile& config, pcstr id, pcstr sectionToReadFrom)
{
    SSndChannel* result = xr_new<SSndChannel>();
    result->load(config, id, sectionToReadFrom);
    return (result);
}

CEnvAmbient::~CEnvAmbient() { destroy(); }
void CEnvAmbient::destroy()
{
    delete_data(m_effects);
    delete_data(m_sound_channels);
}

void CEnvAmbient::load(
    const CInifile& ambients_config, const CInifile& sound_channels_config, const CInifile& effects_config, const shared_str& sect)
{
    m_ambients_config_filename = ambients_config.fname();
    m_load_section = sect;
    string_path tmp;

    // sounds
    pcstr channels = nullptr;
    bool overrideReadingSection = false;
    if (ambients_config.line_exist(sect, "sounds")) // SOC
    {
        channels = ambients_config.r_string(sect, "sounds");
        overrideReadingSection = true;
    }
    if (ambients_config.line_exist(sect, "snd_channels")) // Pre Clear Sky
    {
        channels = ambients_config.r_string(sect, "snd_channels");
        overrideReadingSection = false;
    }
    if (ambients_config.line_exist(sect, "sound_channels")) // COP, highest priority
    {
        channels = ambients_config.r_string(sect, "sound_channels");
        overrideReadingSection = false;
    }

    // SOC has no separate sound channels in env ambient section
    // Env ambient IS the sound channel in SOC
    int cnt = overrideReadingSection ? 1 : _GetItemCount(channels);
    m_sound_channels.resize(cnt);

    for (int i = 0; i < cnt; ++i)
        m_sound_channels[i] = create_sound_channel(sound_channels_config, _GetItem(channels, i, tmp),
            overrideReadingSection ? m_load_section.c_str() : nullptr);

    // effects
    Fvector2 period;
    if (ambients_config.read_if_exists(period, sect, "effect_period"))
    {
        ambients_config.read_if_exists(period.x, sect, "min_effect_period");
        ambients_config.read_if_exists(period.y, sect, "max_effect_period");
    }
    else
    {
        period.x = ambients_config.r_float(sect, "min_effect_period");
        period.y = ambients_config.r_float(sect, "max_effect_period");
    }
    m_effect_period.set(iFloor(period.x * 1000.f), iFloor(period.y * 1000.f));

    if (ambients_config.line_exist(sect, "effects"))
    {
        pcstr effs = ambients_config.r_string(sect, "effects");
        cnt = _GetItemCount(effs);

        m_effects.resize(cnt);
        for (int k = 0; k < cnt; ++k)
            m_effects[k] = create_effect(effects_config, _GetItem(effs, k, tmp));
    }

    // Dead Air intentionally uses silent ambient sections during weather transitions.
}

//-----------------------------------------------------------------------------
// Environment descriptor
//-----------------------------------------------------------------------------
#define C_CHECK(C)                                                           \
    if (C.x < 0 || C.x > 2 || C.y < 0 || C.y > 2 || C.z < 0 || C.z > 2)      \
    {                                                                        \
        Msg("! Invalid '%s' in env-section '%s'", #C, identifier); \
    }

CEnvDescriptor::CEnvDescriptor(shared_str const& identifier) : m_identifier(identifier)
{
    const env::WeatherFrame before = env::NoWeather();
    far_plane = before.far_plane;
    fog_distance = before.fog_distance;
}

void CEnvDescriptor::load(env::Weather& weather, const CInifile& config, pcstr section /*= nullptr*/)
{
    const bool old_style               = section;

    cpcstr ambient_name                = old_style ? "env_ambient"   : "ambient";
    cpcstr ambient_color_name          = old_style ? "ambient"       : "ambient_color";
    cpcstr sun_name                    = old_style ? "flares"        : "sun";
    cpcstr thunderbolt_collection_name = old_style ? "thunderbolt"   : "thunderbolt_collection";
    cpcstr thunderbolt_duration_name   = old_style ? "bolt_duration" : "thunderbolt_duration";
    cpcstr thunderbolt_period_name     = old_style ? "bolt_period"   : "thunderbolt_period";

    cpcstr identifier = section ? section : m_identifier.c_str();

    Ivector3 tm = {0, 0, 0};
    const int result = scan(m_identifier.c_str(), tm.x, ':', tm.y, ':', tm.z);
    R_ASSERT3(result == 3 && (tm.x >= 0) && (tm.x < 24) && (tm.y >= 0) && (tm.y < 60) && (tm.z >= 0) && (tm.z < 60),
        "Incorrect weather time", m_identifier.c_str());
    exec_time = tm.x * 3600.f + tm.y * 60.f + tm.z;
    exec_time_loaded = exec_time;

    string_path skyTexture, skyTextureEnv;
    xr_strcpy(skyTexture, config.r_string(identifier, "sky_texture"));
    strconcat(sizeof(skyTextureEnv), skyTextureEnv, skyTexture, "#small");
    sky_texture_name = skyTexture;
    sky_texture_env_name = skyTextureEnv;

    clouds_texture_name = config.r_string(identifier, "clouds_texture");

    pcstr cloudsColor = config.r_string(identifier, "clouds_color");

    // The fifth value is a brightness multiplier the SDK writes over half the colour; four values are the colour as it
    // is written, which a multiplier of 2 gives.
    float multiplier = 2.f, save = 0;
    const int fields = scan(cloudsColor, clouds_color.x, ',', clouds_color.y, ',', clouds_color.z, ',', clouds_color.w, ',', multiplier);
    if (fields < 5)
        multiplier = 2.f;

    save = clouds_color.w;
    clouds_color.mul(.5f * multiplier);
    clouds_color.w = save;

    sky_color = config.r_fvector3(identifier, "sky_color");
    if (old_style)
        sky_color.mul(0.5f);

    if (config.line_exist(identifier, "sky_rotation"))
        sky_rotation = deg2rad(config.r_float(identifier, "sky_rotation"));
    else
        sky_rotation = 0.0f;

    if (config.line_exist(identifier, "clouds_rotation"))
        clouds_rotation = deg2rad(config.r_float(identifier, "clouds_rotation"));
    else
        clouds_rotation = sky_rotation;

    far_plane = config.r_float(identifier, "far_plane");
    fog_color = config.r_fvector3(identifier, "fog_color");
    fog_density = config.r_float(identifier, "fog_density");
    fog_distance = config.r_float(identifier, "fog_distance");
    rain_density = config.r_float(identifier, "rain_density");
    clamp(rain_density, 0.f, 1.f);
    wetness = config.read_if_exists<float>(identifier, "wet_intensity", rain_density);
    snow_factor = config.read_if_exists<float>(identifier, "snow_intensity", 0.f);
    R_ASSERT3(_valid(wetness), "Invalid wet intensity in weather descriptor", identifier);
    R_ASSERT3(_valid(snow_factor), "Invalid snow intensity in weather descriptor", identifier);
    rain_color = config.r_fvector3(identifier, "rain_color");
    wind_velocity = config.r_float(identifier, "wind_velocity");
    wind_direction = deg2rad(config.r_float(identifier, "wind_direction"));

    config.read_if_exists(hemi_color, identifier, "hemisphere_color", "hemi_color", true);

    sun_color = config.r_fvector3(identifier, "sun_color");

    ambient = config.r_fvector3(identifier, ambient_color_name);
    if (config.line_exist(identifier, ambient_name))
    {
        CInifile const* pIni = &config == pSettings ? pSettings : nullptr;
        env_ambient = weather.Ambient(config.r_string(identifier, ambient_name), pIni);
    }

    Fvector2 sunVec{};

    if (config.read_if_exists(sunVec, identifier, "sun_dir"))
        use_dynamic_sun_dir = false;
    else
    {
        sunVec.y = config.r_float(identifier, "sun_altitude");
        sunVec.x = config.r_float(identifier, "sun_longitude");
    }
    sun_dir.setHP(deg2rad(sunVec.y), deg2rad(sunVec.x));

    R_ASSERT(_valid(sun_dir));

    float degrees;
    if (!config.read_if_exists(degrees, identifier, "sun_azimuth"))
        degrees = pSettingsGrizzly->read_if_exists<float>("environment", "sun_dir_azimuth", 0.0f);

    clamp(degrees, 0.0f, 360.0f);
    sun_azimuth = deg2rad(degrees);

    lens_flare = weather.Sun(config.r_string(identifier, sun_name));
    thunderbolt = weather.Bolts(config.r_string(identifier, thunderbolt_collection_name));

    if (thunderbolt)
    {
        bolt_period = config.r_float(identifier, thunderbolt_period_name);
        bolt_duration = config.r_float(identifier, thunderbolt_duration_name);
    }

    m_fSunShaftsIntensity = config.read_if_exists<float>(identifier, "sun_shafts_intensity", 0.0);
    m_fWaterIntensity = config.read_if_exists<float>(identifier, "water_intensity", 1.0);
    sun_reflection = config.read_if_exists<float>(identifier, "sun_reflection", 0.0f);

    // (The trees' keys of a cycle - trees_amplitude, tree_amplitude_intensity, trees_speed, trees_rotation,
    // trees_wave - are not read: every plant sways by the wind service alone, FTreeVisual.cpp.)

    C_CHECK(clouds_color);
    C_CHECK(sky_color);
    C_CHECK(fog_color);
    C_CHECK(rain_color);
    C_CHECK(ambient);
    C_CHECK(hemi_color);
    C_CHECK(sun_color);
}

#undef C_CHECK

void CEnvDescriptor::save(CInifile& config, pcstr section /*= nullptr*/) const
{
    if (dont_save)
        return;

    const bool old_style               = section;

    cpcstr ambient_name                = old_style ? "env_ambient"   : "ambient";
    cpcstr ambient_color_name          = old_style ? "ambient"       : "ambient_color";
    cpcstr hemisphere_color            = old_style ? "hemi_color"    : "hemisphere_color";
    cpcstr sun_name                    = old_style ? "flares"        : "sun";
    cpcstr thunderbolt_collection_name = old_style ? "thunderbolt"   : "thunderbolt_collection";
    cpcstr thunderbolt_duration_name   = old_style ? "bolt_duration" : "thunderbolt_duration";
    cpcstr thunderbolt_period_name     = old_style ? "bolt_period"   : "thunderbolt_period";

    cpcstr identifier = section ? section : m_identifier.c_str();

    if (env_ambient)
        config.w_string(identifier, ambient_name,               env_ambient->name().c_str());
    config.w_fvector3 (identifier, ambient_color_name,          ambient);

    config.w_fvector4 (identifier, "clouds_color",              clouds_color);
    config.w_string   (identifier, "clouds_texture",            clouds_texture_name.c_str());
    config.w_float    (identifier, "clouds_rotation",           rad2deg(clouds_rotation));

    config.w_float    (identifier, "far_plane",                 far_plane);

    config.w_fvector3 (identifier, "fog_color",                 fog_color);
    config.w_float    (identifier, "fog_density",               fog_density);
    config.w_float    (identifier, "fog_distance",              fog_distance);

    config.w_fvector4 (identifier, hemisphere_color,            hemi_color);

    config.w_fvector3 (identifier, "rain_color",                rain_color);
    config.w_float    (identifier, "rain_density",              rain_density);
    config.w_float    (identifier, "wet_intensity",             wetness);
    config.w_float    (identifier, "snow_intensity",            snow_factor);

    config.w_fvector3 (identifier, "sky_color",                 old_style ? Fvector3(sky_color).mul(2.f) : sky_color);
    config.w_float    (identifier, "sky_rotation",              rad2deg(sky_rotation));
    config.w_string   (identifier, "sky_texture",               sky_texture_name.c_str());

    config.w_string   (identifier, sun_name,                    lens_flare ? lens_flare->section.c_str() : "");
    config.w_fvector3 (identifier, "sun_color",                 sun_color);
    if (!use_dynamic_sun_dir)
    {
        float altutude, longitude;
        sun_dir.getHP(altutude, longitude);
        config.w_fvector2(identifier, "sun_dir", { rad2deg(longitude), rad2deg(altutude) });
    }
    else
    {
        config.w_float(identifier, "sun_altitude",              rad2deg(sun_dir.getH()));
        config.w_float(identifier, "sun_longitude",             rad2deg(sun_dir.getP()));
    }
    config.w_float    (identifier, "sun_azimuth",               rad2deg(sun_azimuth));
    config.w_float    (identifier, "sun_shafts_intensity",      m_fSunShaftsIntensity);
    config.w_float    (identifier, "sun_reflection",             sun_reflection);

    config.w_string   (identifier, thunderbolt_collection_name, thunderbolt ? thunderbolt->section.c_str() : "");
    config.w_float    (identifier, thunderbolt_duration_name,   bolt_duration);
    config.w_float    (identifier, thunderbolt_period_name,     bolt_period);

    config.w_float    (identifier, "water_intensity",           m_fWaterIntensity);

    config.w_float    (identifier, "wind_direction",            rad2deg(wind_direction));
    config.w_float    (identifier, "wind_velocity",             wind_velocity);
}

void CEnvDescriptor::copy(const CEnvDescriptor& src)
{
    const float own_time = exec_time, own_time_loaded = exec_time_loaded;
    const bool own_dont_save = dont_save;
    *this = src;
    exec_time = own_time;
    exec_time_loaded = own_time_loaded;
    dont_save = own_dont_save;
}

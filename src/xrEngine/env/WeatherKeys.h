// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the configs of the weather are written in: the keys of its cycles, the ambients they name and the modifiers of a
// level. env::Weather holds them and mixes them.
#pragma once

#include "xrCore/_flags.h"
#include "xrCore/_vector2.h"
#include "xrCore/_vector3d.h"
#include "xrCore/_vector4.h"
#include "xrCore/xrstring.h"
#include "xrCommon/xr_vector.h"
#include "xrSound/Sound.h"
#include "xrSound/SoundTakes.h"

class CInifile;
class CLensFlareDescriptor;
class IReader;
struct SThunderboltCollection;

namespace env
{
class Weather;
}

// A place of the level with an air of its own (level.env_mod, the modules' things), added to the mix by the distance to it.
class CEnvModifier
{
public:
    Fvector3 position;
    float radius;
    float power;

    float far_plane;
    Fvector3 fog_color;
    float fog_density;
    Fvector3 ambient;
    Fvector3 sky_color;
    Fvector3 hemi_color;
    Flags16 use_flags;

    void load(IReader* fs, u32 version);
    // Adds what M gives at `view` and answers its power there, 0 out of its reach.
    float sum(const CEnvModifier& M, const Fvector3& view);
};

// What is heard and seen now and then under a weather: the channels of its sounds and the effects with their wind.
class CEnvAmbient
{
public:
    struct SEffect
    {
        u32 life_time;
        ref_sound sound;
        shared_str particles;
        Fvector offset;
        float wind_gust_factor;
        float wind_blast_in_time;
        float wind_blast_out_time;
        float wind_blast_strength;
        Fvector wind_blast_direction;
    };
    using EffectVec = xr_vector<SEffect*>;

    struct SSndChannel
    {
        shared_str m_load_section;
        Fvector2 m_sound_dist;
        Ivector4 m_sound_period;

        void load(const CInifile& config, pcstr sect, pcstr sectionToReadFrom = nullptr);

        [[nodiscard]]
        ref_sound& get_rnd_sound() { return m_sounds[m_takes.next(u32(m_sounds.size()))]; }

        [[nodiscard]]
        u32 get_rnd_sound_time() const
        {
            return (m_sound_period.z < m_sound_period.w) ? Random.randI(m_sound_period.z, m_sound_period.w) : 0;
        }

        [[nodiscard]]
        u32 get_rnd_sound_first_time() const
        {
            return (m_sound_period.x < m_sound_period.y) ? Random.randI(m_sound_period.x, m_sound_period.y) : 0;
        }

        [[nodiscard]]
        float get_rnd_sound_dist() const
        {
            return (m_sound_dist.x < m_sound_dist.y) ? Random.randF(m_sound_dist.x, m_sound_dist.y) : 0;
        }

        [[nodiscard]]
        auto& sounds() { return m_sounds; }

    protected:
        xr_vector<ref_sound> m_sounds;
        SoundTakes m_takes;
    };
    using SSndChannelVec = xr_vector<SSndChannel*>;

protected:
    shared_str m_load_section;

    EffectVec m_effects;
    Ivector2 m_effect_period;

    SSndChannelVec m_sound_channels;
    shared_str m_ambients_config_filename;

public:
    const shared_str& name() { return m_load_section; }
    const shared_str& get_ambients_config_filename() { return m_ambients_config_filename; }
    virtual void load(const CInifile& ambients_config, const CInifile& sound_channels_config,
        const CInifile& effects_config, const shared_str& section);
    SEffect* get_rnd_effect() { return effects().empty() ? 0 : effects()[Random.randI(s32(effects().size()))]; }
    u32 get_rnd_effect_time() { return Random.randI(m_effect_period.x, m_effect_period.y); }
    virtual SEffect* create_effect(const CInifile& config, pcstr id);
    virtual SSndChannel* create_sound_channel(const CInifile& config, pcstr id, pcstr sectionToReadFrom = nullptr);
    virtual ~CEnvAmbient();
    void destroy();
    virtual EffectVec& effects() { return m_effects; }
    virtual SSndChannelVec& get_snd_channels() { return m_sound_channels; }
};

// A key of a weather: everything the weather is at a time of the day, as a config writes it.
class CEnvDescriptor
{
public:
    bool dont_save{}; // a key an effect is filled in with, not one of a file

    float exec_time{}; // seconds of the day
    float exec_time_loaded{}; // as the file has it: an effect's keys move to the time it plays at
    // The time of the day its sky was painted for, seconds, wherever the key is copied to; below zero for an effect's own.
    float sky_time{-1.f};

    shared_str sky_texture_name;
    shared_str sky_texture_env_name;
    shared_str clouds_texture_name;

    Fvector4 clouds_color{1.f, 1.f, 1.f, 1.f};
    float clouds_rotation{};
    Fvector3 sky_color{1.f, 1.f, 1.f};
    float sky_rotation{};

    float far_plane{400.f};

    Fvector3 fog_color{1.f, 1.f, 1.f};
    float fog_density{};
    float fog_distance{400.f};

    float rain_density{};
    Fvector3 rain_color{};

    float bolt_period{};
    float bolt_duration{};

    float wind_velocity{};
    float wind_direction{};

    Fvector3 ambient{};
    Fvector4 hemi_color{1.f, 1.f, 1.f, 1.f}; // w = R2 correction
    Fvector3 sun_color{1.f, 1.f, 1.f};
    Fvector3 sun_dir{0.f, -1.f, 0.f};
    float sun_azimuth{}; // for dynamic sun dir
    bool use_dynamic_sun_dir{true};

    float m_fSunShaftsIntensity{};
    float m_fWaterIntensity{1.f};
    float sun_reflection{};
    float wetness{};
    float snow_factor{};

    CLensFlareDescriptor* lens_flare{};
    SThunderboltCollection* thunderbolt{};

    CEnvAmbient* env_ambient{};

    shared_str m_identifier; // its time, "hh:mm:ss"

    CEnvDescriptor(shared_str const& identifier) : m_identifier(identifier) {}

    // `section`: the section of a Shadow of Chernobyl config the key is written in, null for a file of the weather's own.
    void load(env::Weather& weather, const CInifile& config, pcstr section = nullptr);
    void save(CInifile& config, pcstr section = nullptr) const;
    // Everything of src but the time and whether the key is one of a file.
    void copy(const CEnvDescriptor& src);

    void ed_show_params(const env::Weather& weather); // ImGui editor
};

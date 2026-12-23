#pragma once

#include "Include/xrRender/FactoryPtr.h"
#include "Include/xrRender/EnvironmentRender.h"
#include "xrCore/_vector3d.h"
#include "xrCore/_fbox.h"
#include "xrCore/_quaternion.h"
#include "xrCommon/xr_vector.h"
#include "xrCommon/xr_map.h"
#include "xrSound/Sound.h"
#include "editor_base.h"
#include "EnvironmentWeatherState.h"
#include "env/EnvironmentFrame.h"

// refs
class IRender_Visual;
class CInifile;
class CEnvironment;
class CEnvDescriptor;

namespace environment_detail
{
void acquire_resources(CEnvironment& environment, CEnvDescriptor* first, CEnvDescriptor* second);
void commit_resources(CEnvironment& environment, CEnvDescriptor* first, CEnvDescriptor* second);
void restore_resources(CEnvironment& environment);
void release_resources(CEnvironment& environment);
}

// refs - effects
class CEnvironment;
class CLensFlare;
class CEffect_Rain;
class CEffect_WindVeg;
class CEffect_Thunderbolt;

struct SThunderboltDesc;
struct SThunderboltCollection;
class CLensFlareDescriptor;

namespace xray::render
{
class dxEnvironmentRender;
} // namespace xray::render

#define DAY_LENGTH 86400.f

// t-defs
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
    float sum(CEnvModifier& _another, Fvector3& view);
};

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
        ref_sound& get_rnd_sound() { return m_sounds[Random.randI(m_sounds.size())]; }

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
    SEffect* get_rnd_effect() { return effects().empty() ? 0 : effects()[Random.randI(effects().size())]; }
    u32 get_rnd_effect_time() { return Random.randI(m_effect_period.x, m_effect_period.y); }
    virtual SEffect* create_effect(const CInifile& config, pcstr id);
    virtual SSndChannel* create_sound_channel(const CInifile& config, pcstr id, pcstr sectionToReadFrom = nullptr);
    virtual ~CEnvAmbient();
    void destroy();
    virtual EffectVec& effects() { return m_effects; }
    virtual SSndChannelVec& get_snd_channels() { return m_sound_channels; }
};

class CEnvDescriptor
{
public:
    bool dont_save; // oh

    float exec_time;
    float exec_time_loaded;

    shared_str sky_texture_name;
    shared_str sky_texture_env_name;
    shared_str clouds_texture_name;

    FactoryPtr<IEnvDescriptorRender> m_pDescriptor;

    Fvector4 clouds_color;
    float clouds_rotation;
    Fvector3 sky_color;
    float sky_rotation;

    float far_plane;

    Fvector3 fog_color;
    float fog_density;
    float fog_distance;

    float rain_density;
    Fvector3 rain_color;

    float bolt_period;
    float bolt_duration;

    float wind_velocity;
    float wind_direction;

    Fvector3 ambient;
    Fvector4 hemi_color; // w = R2 correction
    Fvector3 sun_color;
    Fvector3 sun_dir;
    float sun_azimuth; // for dynamic sun dir
    bool use_dynamic_sun_dir;

    float m_fSunShaftsIntensity;
    float m_fWaterIntensity;
    float sun_reflection{};
    float wetness{};
    float snow_factor{};

    CLensFlareDescriptor* lens_flare;
    SThunderboltCollection* thunderbolt;

    CEnvAmbient* env_ambient;

    CEnvDescriptor(shared_str const& identifier);

    void load(CEnvironment& environment, const CInifile& config, pcstr section = nullptr);
    void save(CInifile& config, pcstr section = nullptr) const;
    void copy(const CEnvDescriptor& src);

    void ed_show_params(const CEnvironment& env); // ImGui editor

    void on_device_create();
    void on_device_destroy();

    shared_str m_identifier;
};

class CEnvDescriptorMixer : public CEnvDescriptor
{
public:
    float weight;
    float modif_power;
    float fog_near;
    float fog_far;
    Fvector4 env_color;

    bool soc_style;

    // How far through the pair the ambient of its second key takes over: drawn once, so a mix of two ambients is one
    // of them at a time and not a coin tossed every frame.
    float ambient_turn{};

public:
    CEnvDescriptorMixer();

    // Two keys become the current pair.
    void begin_pair(const CEnvDescriptor& A, const CEnvDescriptor& B);

    virtual void lerp(CEnvironment& parent, CEnvDescriptor& A, CEnvDescriptor& B,
        float f, CEnvModifier& M, float m_power);

    static std::pair<Fvector3, float> calculate_dynamic_sun_dir(float fGameTime, float azimuth);

    void ed_show_params(const CEnvironment& env); // ImGui editor
};

class CEnvironment : public xray::editor::ide_tool
{
    friend class xray::render::dxEnvironmentRender;

    struct str_pred
    {
        bool operator()(const shared_str& x, const shared_str& y) const { return xr_strcmp(x, y) < 0; }
    };

public:
    struct EnvVec : xr_vector<CEnvDescriptor*>
    {
        bool soc_style{};
    };
    using EnvsMap = xr_map<shared_str, EnvVec, str_pred>;
    using EnvAmbVec = xr_vector<CEnvAmbient*>;

private:
    // clouds
    xr_vector<Fvector> CloudsVerts;
    xr_vector<u16> CloudsIndices;

    float NormalizeTime(float tm);
    float TimeDiff(float prev, float cur);
    float TimeWeight(float val, float min_t, float max_t);
    void SelectEnvs(EnvVec* envs, CEnvDescriptor*& e0, CEnvDescriptor*& e1, float tm);
    void SelectEnv(EnvVec* envs, CEnvDescriptor*& e, float tm);

public:
    static bool sort_env_pred(const CEnvDescriptor* x, const CEnvDescriptor* y) { return x->exec_time < y->exec_time; }
    static bool sort_env_etl_pred(const CEnvDescriptor* x, const CEnvDescriptor* y)
    {
        return x->exec_time_loaded < y->exec_time_loaded;
    }

protected:
    // The weather's clock: the level's time of day remapped to the day the cycles were drawn for, so their dawn and
    // dusk fall on the season's (da_sky_clock, docs/dead-air/WEATHER.md). The level's own clock is fLevelTime.
    float fGameTime{};
    float fLevelTime{};
    // fGameTime - fLevelTime, eased after a weather effect held it or the season jumped; fLevelTime of last frame.
    float sky_offset{};
    float sky_offset_level{-1.f};
    bool sky_offset_valid{};
    bool sky_jumped{}; // the clock jumped (a sleep): the keys around the old moment no longer hold

public:
    // The level's own clock (seconds of the day): the sun stands where this time and the season day put it.
    float GetLevelTime() const { return fLevelTime; }

public:
    FactoryPtr<IEnvironmentRender> m_pRender;

    env::Wind wind;
    env::Water water;

    // Every tree of the level by its root, said by the renderer as a level is loaded and until it is unloaded: the plants'
    // sound and the bake of the snow go by it.
    xr_vector<Fvector> level_trees;

    // ---- The water standing on the actor's visor ---------------------------------------------
    // The field itself lives in a render target and is stepped by the renderer
    // (phase_visor_drops), which reads how hard the glass is being wetted straight off
    // r2_lenswater_val - the one number the drivers have always pushed. What the engine owns is
    // the thing that value cannot express: a hand going across the glass.
    //
    // A wipe is a SWEEP and not a switch. The hand takes the better part of a second to cross
    // the visor, and what it leaves behind is a smeared film rather than clean glass, so the
    // renderer needs to know where the hand is at this instant - hence a start time and a
    // duration here rather than a "wiped" flag.
    struct SVisor
    {
        // The glass coming out of the water: its own wetting rate, because a head that surfaces
        // is not rain and the two must not overwrite each other on one console float.
        float dunk{};
        // A rig override for the wetting rate, negative when off: the QA stand wears no mask, so
        // the drivers push nothing and the field stays empty however hard it is raining.
        float qa_wet{-1.f};
        // The wetting rate this mod's own driver pushes (visor_rate), negative until it has. The
        // console float the older drivers write is a fallback, not a partner: they keep writing.
        float rate{-1.f};
        // Whether there is glass in front of the eye at all - a mask with its HUD up - as this
        // mod's own driver says (visor_worn): 1 or 0, negative until it has spoken. The rate
        // alone cannot say it: a rate of zero is a mask in dry weather, whose water stays on and
        // runs off, while no mask is no water, from the rain or from a dunk.
        int worn{-1};
        // A rig lens: the radius in mm of a cap held at the centre of the glass, 0 for none.
        float qa_blob{};
        float wipe_start{-1.f}; // fTimeGlobal the sweep begins at, negative when none is running
        float wipe_len{0.55f}; // seconds the hand takes to cross
        // Which way the hand travels. NOT alternating: it follows an animation, and that
        // animation goes the same way every time - a sweep that came back the other way half the
        // time was the glass being wiped against the arm the player could see.
        int wipe_dir{1};
    };
    SVisor visor;
    // Start a hand across the visor. delay is how long from now the hand actually reaches the
    // glass - the cleaning animation has to draw first, and the game has to put away whatever was
    // in the hands before that - and len is how long the sweep itself takes. A second call while
    // one is running is ignored rather than restarting the sweep.
    void visor_wipe(float delay, float len);
    // Where the hand is now, 0 before the sweep and 1 once it is over, and which way it travels.
    float visor_wipe_phase() const;
    // Whether the visor's water exists at all, to be stepped and drawn. The QA overrides count as
    // glass: the stand wears no mask, and a pinned rate or a held lens is a rig asking for water.
    bool visor_glass() const { return visor.worn != 0 || visor.qa_wet >= 0.f || visor.qa_blob > 0.f; }

    // Environments
    CEnvDescriptorMixer CurrentEnv;
    CEnvDescriptor* Current[2]{};

    bool bWFX{};
    float wfx_time;
    CEnvDescriptor* WFX_end_desc[2];

    EnvVec* CurrentWeather{};
    shared_str CurrentWeatherName;
    shared_str CurrentCycleName;

    EnvsMap WeatherCycles;
    EnvsMap WeatherFXs;
    xr_vector<CEnvModifier> Modifiers;
    EnvAmbVec Ambients;

    CEffect_Rain* eff_Rain{};
    CEffect_WindVeg* eff_WindVeg{};
    CLensFlare* eff_LensFlare{};
    CEffect_Thunderbolt* eff_Thunderbolt{};

    float fTimeFactor;

    void SelectEnvs(float gt);
    void SetCurrentEnvironmentPair(CEnvDescriptor* first, CEnvDescriptor* second);
    void RefreshCurrentEnvironmentResources();

    void UpdateAmbient();
    virtual CEnvAmbient* AppendEnvAmb(const shared_str& sect, CInifile const* pIni = nullptr);

    void Invalidate();

public:
    CEnvironment();

    ~CEnvironment() override;

    virtual void load();
    virtual void unload();
    void save() const;

    void mods_load();
    void mods_unload();

    void OnFrame();
    // What the weather says to the wind now.
    env::WindDrive wind_drive() const;
    // This frame's state for everybody else (env::frame()).
    void Publish();
    void on_tool_frame() override;
    void lerp();

    void RenderSky();
    void RenderClouds();
    void RenderFlares();
    void RenderLast();

    bool SetWeatherFX(shared_str name);
    bool StartWeatherFXFromTime(shared_str name, float time);
    bool IsWFXPlaying() { return bWFX; }
    void StopWFX();

    void SetWeather(shared_str name, bool forced = false);
    shared_str GetWeather() { return CurrentWeatherName; }
    float GetRainVolume();
    // The rain arriving at the head: density x sky cover, no daylight term. See Rain.h.
    float GetRainExposure() const;
    float GetRainCover() const; // the sky cover at the eye the exposure carries, 1 in the open
    void QaRainReport() const;
    float GetWetness() const;
    float GetSnowFactor() const;
    float GetSeason() const;
    void SetSeason(float factor);
    void ChangeGameTime(float game_time);
    void SetGameTime(float game_time, float time_factor);

    void OnDeviceCreate();
    void OnDeviceDestroy();

    float GetGameTime() { return fGameTime; }
    void GetGameTime(u32& hours, u32& minutes, u32& seconds) const
    {
        SplitTime(fGameTime, hours, minutes, seconds);
    }

    void SplitTime(float time, u32& hours, u32& minutes, u32& seconds) const;

    // editor-related
    void ED_Reload();

    CInifile* m_ambients_config{};
    CInifile* m_sound_channels_config{};
    CInifile* m_effects_config{};

protected:
    virtual CEnvDescriptor* create_descriptor(shared_str const& identifier, CInifile const* config, pcstr section = nullptr);
    virtual void load_weathers();
    virtual void load_weather_effects();

    void load_level_specific_ambients();

    void save_weathers(CInifile* environment_config = nullptr) const;
    void save_weather_effects(CInifile* environment_config = nullptr) const;

private:
    pcstr tool_name() const override { return "Weather Editor"; }
};

extern Flags32 psEnvFlags;
extern float psVisDistance;

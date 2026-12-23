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

    // Every tree of the level by its root, said by the renderer as a level is loaded and until it is unloaded: the plants'
    // sound and the bake of the snow go by it.
    xr_vector<Fvector> level_trees;

    // ---- Water impact spots: bullet/blast response of the procedural puddles. --------------
    // Same architecture as the wind motors: a small CPU pool packed into matrices for the
    // puddle shader. Two kinds: an expanding RING ripple (a bullet "skips a stone" on the
    // water) and a DRAIN (an explosion splashes the puddle out; the water layer vanishes and
    // seeps back, while the dark wet ground stays - that is the shader's damp term, which the
    // drain deliberately does not touch).
    enum
    {
        water_hit_count = 8
    };
    enum class EWaterHit : u8
    {
        ring,
        drain
    };
    struct SWaterHit
    {
        Fvector pos{};
        float radius{};
        float birth{};
        float amp{}; // the envelope as last packed: what the eye can still see of it
        // Radius of the dimple the ripple field digs for it. Zero when the field never saw the
        // ring born - outside its window, or no field at all - which tells the analytic path
        // to draw the ring everywhere instead of only past the window's edge.
        float crater{};
        EWaterHit kind{};
        bool used{};
    };
    SWaterHit water_hits[water_hit_count];
    // rows: pos = (xyz, radius), par = (amplitude/strength, ring radius, kind 0|1, crater radius)
    Fmatrix water_hit_pos[2];
    Fmatrix water_hit_par[2];
    float water_hit_active{};

    // Published by the renderer's rain_params accumulator once per frame, so gameplay code
    // can evaluate the same puddle mask the shader draws (wet = ground wetness 0..1,
    // size = puddle share knob).
    float eff_puddle_wet{};
    float eff_puddle_size{};

    void water_hit(const Fvector& pos, float radius, EWaterHit kind);
    // CPU replica of the shader's puddle mask (da_puddles.h) at a world point: same noise,
    // same slope curve, same threshold; the hemi "open sky" term is stood in by the shelter
    // ray. ground_ny = Y of the surface normal at the point.
    float SamplePuddleMask(const Fvector& pos, float ground_ny);

    // ---- The water model: sea state, waves, optics ----------------------------------------
    // Solved on the CPU next to the wind service, one source of truth again: the surface
    // shader must not invent physics the engine already knows. The Zone has no ocean - fetch
    // 5..500 m against 0..12 m/s of wind puts every wave that will ever be drawn at a few
    // centimetres high, so none of this displaces geometry; it is slope, roughness and optics.

    // What one water material does to light, all linear sRGB. Colour is not authored anywhere:
    // it falls out of Beer-Lambert against sigma_t and of what the column scatters back.
    struct SWaterProfile
    {
        Fvector3 sigma_t{ 0.30f, 0.24f, 0.87f };    // extinction 1/m, linear sRGB
        Fvector3 body_r { 0.018f, 0.029f, 0.012f }; // irradiance reflectance of the water column
        float    scum{};                            // floating film coverage 0..1
        // How much open water the wind really gets to work over, metres. The solver's own
        // fetch is the footprint of the whole body, and a marsh is a footprint of reed islands:
        // half a kilometre by the box, tens of metres by the water.
        float    fetch_max{500.f};
        // Factor on the slope variance of everything the wind raises - waves, detail and
        // roughness alike. Vegetation and a still backwater take the energy out of a sea the
        // fetch alone would allow.
        float    wave_damp{1.f};
    };

    // Two slots, because a level may carry two water materials at once (a clear stream and a
    // green standing pool); which one a surface reads is decided by its own .s script.
    SWaterProfile water_profile[2];   // slot A = the level's primary water material, slot B = the second
    // Eight wave ROWS, packed like the wind motors and the impact slots: row i =
    // (theta, k, A, phi) - heading in world XZ radians, wavenumber 1/m, amplitude m, phase
    // offset. Stored upright here; the binder transposes its own copy.
    Fmatrix       water_wave[2];
    float         water_wave_count{}; // how many rows carry an amplitude (0..8)
    Fvector4      water_sea{};        // x = Hs (m), y = lambda_p (m), z = Cox-Munk mss, w = filtered U10 (m/s)
    Fvector4      water_body{};       // x = mean depth (m), y = fetch used (m), z = 0 reserved, w = water_wave_count

    // One connected sheet of water: its footprint and how deep it measured. Levels carry
    // several of these - a stream at one edge, a flooded pit at the other - and a single
    // map-wide box would hand every pond the same 500 m fetch and the same depth, which is
    // most of what decides how big the waves are. The solver picks the one nearest the camera.
    struct SWaterBody
    {
        Fbox extent;
        float depth{1.5f};
    };
    static constexpr int water_body_max = 8;

    // Measured once at load from the liquid collision and pushed in by the game layer.
    void set_water_bodies(const SWaterBody* bodies, int count);
    void reset_water_body();
    bool water_present() const { return water_body_count > 0; }

    SWaterBody water_bodies[water_body_max];
    int water_body_count{};
    float water_mean_depth{1.5f};
    // 3 s low-pass of the 10 m wind (-1 = never sampled, the first frame snaps), and the state
    // the wave table was last seeded from. A re-seed moves every wavenumber, and the shader's
    // phase runs off an absolute clock, so the previous angular frequencies are kept to carry
    // the phase across - without that a re-seed jumps the whole surface by whole cycles.
    float water_wind_lp{-1.f};
    float water_wind_time{}; // the wind's clock at the last tick: it jumps back when the wind starts anew
    float water_seed_wind{-1.f};
    float water_seed_dir{};
    float water_seed_omega[8]{};

    void water_tick(float delta);
    // Optical profiles for the current level (dead_air_x64_water.ltx), read on level load.
    void load_water_profiles();

    // ---- The baked water field --------------------------------------------------------------
    // Water surfaces are static level geometry, so "is there water at this XZ, at what height,
    // over what bed, how far is the bank" never changes: it is baked once at level load and read
    // by everything on both sides of the fence. See DESIGN2.md section 1.

    // A texel of the level-wide water map. shore is metres to the nearest bank (clamped by the
    // bake), mask is the coverage: 0 means no liquid triangle covers this texel.
    struct SWaterTexel
    {
        float surface{};
        float bed{};
        float shore{};
        u8 mask{};
    };
    static constexpr int water_field_dim = 1024;

    // Metres of standing water the fill map's 1.0 means. The bake clamps to this and the shader
    // (DA_PUDDLE_FILL_MAX in da_puddles.h) decodes with it - three places, one number.
    static constexpr float puddle_fill_depth = .25f;

    // Called once per level by the bake in Level_load.cpp. Takes ownership of both arrays
    // (water_field_dim * water_field_dim entries each, row-major, z-major outer). world_bounds
    // is the XZ footprint the bake rasterised into and is expected to be SQUARE - the metres per
    // texel published to the shaders is a single number.
    //
    // One call for both maps on purpose: the renderer keys its upload on the field's identity,
    // so a fill handed over separately would eventually be a level behind the field beside it.
    void set_water_field(xr_vector<SWaterTexel>&& texels, xr_vector<float>&& fill, const Fbox& world_bounds);
    void reset_water_field();

    bool water_field_valid() const { return !water_field.empty(); }
    // -FLT_MAX when there is no water at this XZ. All of these are a clamp and one index, so
    // gameplay code may call them every frame.
    float water_surface_at(const Fvector& p) const;
    float water_bed_at(const Fvector& p) const;
    float water_shore_dist(const Fvector& p) const;
    bool water_at(const Fvector& p, float& surface, float& bed) const;

    // Is the POINT itself in the water, not merely somewhere below a sheet of it. The field is
    // 2.5D and keeps the highest liquid triangle over a texel, so on its own it also answers "yes"
    // in a cellar under a pond whose plane runs on under the bank, on the ground floor under a
    // flooded upper one, or beneath a tank - the camera went "under water" there and the actor
    // waded. This confirms the column with one short static ray straight up: the first thing
    // above the point has to be the water surface itself, with no solid face on the way.
    //
    // surface is where that ray met the water (exact, not the texel's highest sheet), bed the
    // field's. Every gameplay and render consumer asking "is this in the water" goes through here.
    //
    // A memo makes a caller that asks every frame from about the same spot pay for one ray per
    // few centimetres of travel rather than one per call: the geometry is static, so the answer
    // is a function of position alone.
    struct SWaterProbe
    {
        Fvector at{};
        float surface{};
        // Liquid found above at, with nothing solid in between.
        bool open{};
        bool valid{};
    };
    bool water_column_at(const Fvector& p, float& surface, float& bed, SWaterProbe* memo = nullptr) const;
    // How deep rain would stand here, 0..1 of puddle_fill_depth. Bilinear and clamped, the same
    // read the shader's linear sampler does, so gameplay and the picture place puddles alike.
    float puddle_fill_at(const Fvector& p) const;

    xr_vector<SWaterTexel> water_field;
    // Where rain pools, baked in the same sweep from the same heights (Level_load.cpp): one
    // entry per field texel, same indexing, always either empty or exactly as long as the field.
    xr_vector<float> puddle_fill;
    // Running water (255) against standing water (0) per field texel, same indexing, empty with the
    // field: channels and streams freeze later and keep open lanes. Uploaded as $user$water_class.
    xr_vector<u8> water_class;
    // The classes: standing 0, indoors (a cellar, a factory floor: never freezes) 128, running 255; the shaders read
    // them as 0, 0.5 and 1.
    static constexpr u8 water_class_indoor = 128;
    static constexpr u8 water_class_running = 255;
    void set_water_class(xr_vector<u8>&& flow);
    // Whether the water at a point runs (a channel, a stream) by the field's class; false off the field.
    bool water_flowing_at(const Fvector& p) const;
    // Ice on the water surface at a point, 0..1, by the season's ice keys (da_snow_frame().ice): the
    // same rule water.ps draws (da_water_ice in the shader). 0 where there is no water or no ice.
    float ice_at(const Fvector& p) const;
    Fbox water_field_bounds;
    // Derived once in set_water_field so a query is a multiply rather than a divide:
    // (1/extent.x, 1/extent.z) and the metres one texel spans.
    Fvector2 water_field_inv_extent{};
    float water_field_texel{1.f};

    // ---- Ripple field ------------------------------------------------------------------------
    // Continuous disturbance of the water surface by something moving through it: a wading
    // actor, an NPC, a mutant. One slot per moving FOOT, keyed by the source's id so the two
    // feet of one walker never fight over a slot: the sim treats each as a pressure footprint
    // of the leg's radius travelling at the foot's velocity, and holds the Bernoulli trough
    // that speed sets (da_water_ripple.ps). Fed every frame, which is why it is a refresh and
    // not a one-shot ring like water_hit.
    static constexpr int water_wake_count = 8;
    void water_wake(const Fvector& pos, float radius, float strength, const Fvector2& vel, u32 id);

    struct SWaterWake
    {
        Fvector pos{};
        float radius{};
        float strength{};
        Fvector2 vel{}; // the foot's own velocity through the water, world XZ, m/s
        float birth{};
        float touched{}; // last refresh; a wake that stops being fed fades instead of snapping
        u32 id{};
        bool used{};
    };
    SWaterWake water_wakes[water_wake_count];
    Fmatrix water_wake_pos[2]; // rows: (x, y, z, radius), pre-transpose in the binder
    Fmatrix water_wake_par[2]; // rows: (enveloped strength, foot velocity x, foot velocity z, 0)
    float water_wake_active{};

    // The ripple simulation window: (centre x, centre z, size in metres, 1/texels). The centre
    // is the camera SNAPPED to whole texels - resampling the field every frame smears it - and
    // it is solved here so the sim pass and any CPU consumer agree on it exactly. The window is
    // a fixed 32 m and the preset buys texels into it - 3 cm at the top, which is what a pistol's
    // ring needs to be three crisp crests a hand apart - so a ring reaches the same distance on
    // every tier and only its finest wavelength follows the grid.
    static constexpr float water_ripple_window = 32.f;
    // The absorbing band inside the window's rim, metres: the sim damps a wave out over it,
    // every reader lets go of the field over it, and a ring born inside it is not the field's.
    static constexpr float water_ripple_edge = 4.f;
    Fvector4 water_ripple_win{};
    // The speed the analytic envelope runs a ring's front at while the field carries the ring.
    // The field itself is spectral - every wavelength at its own speed (the renderer's
    // da_ripple_propagate.cs) - so this is the one number a ring past the window's edge is
    // continued with: the group speed of the half-metre waves that lead a pistol's train.
    float water_ripple_speed{0.6f};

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

    // ---- Rain and the camera in water --------------------------------------------------------
    // The rain rate the whole rain system is parameterised on, mm/h. Solved where the sea state
    // is: R = 25 * density^1.5, so a full-density storm is heavy rain. The companion is the
    // extinction it adds to the fog, 0.312 * R^0.67 in 1/km.
    float rain_rate_mmh{};
    float rain_ext_km{};
    float RainRateMmh() const { return rain_rate_mmh; }

    // Camera below a water surface: metres below, and the surface Y it is below.
    float eye_under_depth{};
    float eye_under_surface{};
    SWaterProbe eye_probe;

    void water_update(float delta);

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

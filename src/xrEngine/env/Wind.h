// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The wind service (docs/dead-air/MODDING.md, "Wind service and cloud deck"): the one wind of the grass, the trees, the
// clouds, the rain, the particles, the bullets, the bodies and the sound. The weather says how strong it is and where it
// comes from; the service makes it live inside that - lulls, waves, gusts, a wandering heading -, carries the field of
// gusts that travels over the ground and keeps the local sources: whoever walks through the grass, a blast, a shot's wake,
// an anomaly's surge.
// Everything that depends on time runs in equal steps from a seed, so a pinned seed gives the same wind everywhere. Its
// numbers are configs\engine\wind.ltx.
#pragma once

#include "xrCore/xrstring.h"
#include "xrCore/_vector2.h"
#include "xrCore/_vector3d.h"
#include "xrCore/_matrix.h"
#include "xrCommon/xr_smart_pointers.h"
#include "xrCommon/xr_string.h"
#include "xrCommon/xr_vector.h"
#include "WindSources.h"

#include <array>

class CPerlinNoise1D;

namespace env
{
struct WindFrame;
// What stands before the first wind: the weather's ground and clouds under still air.
WindFrame StillAir();
// How high above the ground the air is asked for where nobody says another height, metres.
float UsualHeight();

// The wind as one frame has it (EnvironmentFrame::wind).
struct WindFrame
{
    // Headings are radians in the space of (sin, 0, cos).
    float dir{};
    // Aloft, at the clouds: the weather's heading with its slow drift alone, turned by the Ekman spiral.
    float dir_aloft{};
    float norm{}; // strength: 0 calm, 1 a gale, 1.25 the most a storm reaches
    float var{}; // the variability alone, without the weather's ceiling
    float base{}; // the weather's ceiling
    float gust{}; // gustiness, 0..1
    float gust_smooth{}; // the same over a second and a half
    float gust_event{}; // the discrete gusts under way, 0..1
    float time{}; // the service's clock, seconds
    float seed{-1.f};
    float roughness{1.f}; // the ground's roughness length, metres
    float aloft_ms{}; // speed at the clouds
    bool frozen{};

    // How far the field of gusts has travelled, metres, wrapped to the field's period.
    Fvector2 field_ofs{};
    // The trees' phase, seconds: a tree swings at its own frequency whatever the wind, which only bends it further.
    float tree_phase{};
    // The cloud deck, metres: how far it has drifted, step by step along dir_aloft, its base above the ground, its thickness.
    Fvector2 cloud_ofs{};
    float cloud_altitude{};
    float cloud_thickness{};
    // How far the puddles' ripple has travelled downhill (the rain drives it) and downwind, in its noise's units.
    float puddle_run_rain{};
    float puddle_run_wind{};

    // The push of the surges that blow one way: a direction by a strength, of 1 at the most for each.
    Fvector surge{};

    // The local sources: blasts, anomalies, rotors, fans.
    WindField sources;

    // What touches the plants a hand's width wide, as the shaders read it (r3\da_wind_motors.h), a row each, the live
    // ones first: pos = (x, y, z, radius | length), par = (amplitude, 0 | dir x, width | dir z, press 0 | shot 1 + slope).
    static constexpr u32 max_motors = 8;
    Fmatrix motor_pos[2]{};
    Fmatrix motor_par[2]{};
    u32 motors{};

    // The walkers among the sources by the slot each holds: the renderer says of a slot whether there is grass under it
    // (Feedback::press_grass).
    struct Press
    {
        Fvector pos{};
        float speed{}; // over the ground, m/s, smoothed
        bool bends{}; // the grass under it is down or still springs back
        bool walks{}; // whoever pressed it is there
    };
    Press presses[max_motors]{};

    // Mean speed 10 m above open ground, m/s.
    float SpeedMs() const;
    // The field of gusts at a point of the ground: gustiness 0..1, the heading's turn -1..1, the strength's factor.
    float GustAt(float x, float z) const;
    float DeviationAt(float x, float z) const;
    float FieldAt(float x, float z) const;
    // How far the field turns the heading at the most, radians.
    float Swing() const;
    // The breeze without the field: what it would be with neither gusts nor lulls.
    Fvector SteadyBreeze(float height_above_ground) const;
    // Velocity of the air at a point, m/s, whatever stands about it: the weather's wind and what the local sources, the
    // walkers and the shots' wakes add to it. What reaches a place under a roof or behind a wall is EnvironmentFrame::AirAt.
    Fvector At(const Fvector& pos, float height_above_ground = UsualHeight()) const;
    // The weather's part of it: the heading with the local eddy, the gust over the place, the profile over the height above
    // the ground, the surges. For whoever asks once for a wide space.
    Fvector BreezeAt(const Fvector& pos, float height_above_ground = UsualHeight()) const;
    // No breeze of this frame is faster at this height, m/s, wherever it is asked for.
    float StrongestBreeze(float height_above_ground = UsualHeight()) const;
    // The local sources' part; sky as WindField::PushAt takes it.
    Fvector StirAt(const Fvector& pos, float sky = -1.f) const;
    Fvector TouchPushAt(const Fvector& pos) const;
    // How hard a point is shaken by all that is local, without the direction: what the plants' sound follows.
    float ShakeAt(const Fvector& pos) const;
};

// What the weather says to the wind.
struct WindDrive
{
    float velocity{}; // wind_velocity of the weather's keys, their own scale: 0 calm, 400 a gale
    float direction{}; // wind_direction of the keys, radians in the engine's convention (Fvector::setHP)
    float rain_density{};
    float climate_ms{-1.f}; // the climate's mean speed at 10 m; negative when the climate does not rule
    float storm_ms{}; // of a storm that goes over the level, at 10 m; the least there is while it blows
    Fvector2 storm_way{0.f, 1.f}; // and where it blows to, x and z of the world
    shared_str cycle; // the weather cycle's name: its profile is looked up by it
};

// Air that rises over a place for a while: an anomaly's outburst, an effect of the weather.
struct WindSurge
{
    Fvector pos{};
    float radius{}; // felt by an eye this near; 0 is everywhere
    float strength{}; // at the peak: of the gustiness and of the push, 0..1; more is 1
    Fvector direction{}; // blows this way besides; zero does not
    // Seconds: up to the peak, at the peak, back to nothing.
    float rise{};
    float hold{};
    float fall{};
};

class Wind
{
public:
    Wind();
    ~Wind();

    // The profiles of the weather cycles and the service's own numbers (dead_air_x64_wind.ltx).
    void Load();

    // One frame of the service.
    void Update(const WindDrive& drive, float delta);
    // The same with the weather's gustiness given, 0..1, in place of the service's own noise and the surges.
    void Step(const WindDrive& drive, float gust, float delta);

    const WindFrame& State() const { return m_now; }
    // The clouds of a save stand where they stood.
    void SetDeck(const Fvector2& drift)
    {
        m_now.cloud_ofs = drift;
        m_deck = {drift.x, drift.y};
    }

    // Everything restarts from the seed (a negative one is drawn): the same seed replays the same wind.
    void Reseed(float seed);

    // Somebody of this radius stands or walks here, said every frame; the player's own is never given up for others.
    void Press(const Fvector& pos, float radius, float strength, bool player = false);
    // The front of a blast runs out to its radius.
    void Impulse(const Fvector& pos, float radius, float strength);
    // Any other local source: one that lives by its own times, and one its owner says every frame while it lives.
    void Submit(const WindSource& source) { m_sources.Submit(source); }
    void Hold(u32 owner, const WindSource& source) { m_sources.Hold(owner, source); }
    // The narrow wake of a shot along its way.
    void Shot(const Fvector& pos, const Fvector& dir, float length, float strength);
    void Surge(const WindSurge& surge);
    // How fast the weather's gustiness wanders (wind_gust_factor of an ambient effect); 0 holds it.
    void SetGustRate(float rate) { m_gust_rate = rate; }

private:
    enum class Kind : u8
    {
        press,
        shot
    };
    struct Motor
    {
        Fvector pos{}; // of a press the centre, of a shot the start
        Fvector2 dir{}; // of a shot, over the ground
        float slope{}; // of a shot, height per metre of the ground
        float radius{}; // of a shot the length
        float strength{};
        float touched{}; // a press: said last; a shot: born
        float released{}; // a press: when the walker left, 0 while it stands
        float speed{};
        Kind kind{};
        bool used{};
        bool player{};
    };
    struct Gust
    {
        float start{};
        float duration{};
        float amplitude{};
        bool used{};
    };
    struct LiveSurge
    {
        WindSurge what;
        float start{};
        bool used{};
    };

    void Seed(float seed);
    void Tick(float delta);
    float Profile();
    float FeelSurges();
    Motor* FreeMotor();
    Motor* OldestMotor(Kind kind);
    void PackMotors();
    void Debug();
    float Random();

    WindFrame m_now;
    WindDrive m_drive;
    float m_gust{}; // the weather's gustiness of this frame
    float m_gust_rate{};
    xr_unique_ptr<CPerlinNoise1D> m_gust_noise;
    float m_tick{}; // time the ticks have not taken yet
    std::array<double, 2> m_deck{}; // cloud_ofs: a step of a frame is lost in a float of its size
    u32 m_random{0x9E3779B9u}; // of its own: a pinned seed replays its gusts, and the game's random numbers are not touched
    Gust m_gusts[3];
    LiveSurge m_surges[8];
    Motor m_motors[WindFrame::max_motors];
    WindSources m_sources;

    // Strength by the cycle's name, the longest names first.
    xr_vector<std::pair<xr_string, float>> m_profiles;
    shared_str m_profile_of;
    float m_profile{-1.f};
    float m_profile_smooth{-1.f};
};

// What the console holds for the wind, before there is a world and after.
struct WindSettings
{
    float seed{-1.f}; // a session starts from it; negative: drawn
    float force{-1.f}; // the weather's ceiling, 0..1.25; negative: the weather's own
    bool frozen{}; // the clock stands
};
extern WindSettings wind_settings;
} // namespace env

// Console "wind_dbg": 1 writes the service's numbers into the log, 2 sets off a blast ahead of the camera every five
// seconds, 3 with the fragments of a grenade.
extern int ps_e_wind_dbg;

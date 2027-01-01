// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A bullet's flight and what becomes of it at a surface, as functions of their arguments alone: no level, no object, no
// shared state. CBulletManager flies the bullets of a level with them.
#pragma once

#include "xrCore/xrCore.h"
#include "xrCore/Tuning.h"

namespace combat
{
// configs\engine\bullet_flight.ltx, as the one below.
struct FlightRules
{
    float fall_margin; // seconds
    float chord_error; // how far a chord may lie from its arc, in metres
    float spread_deviations, spread_narrowing;

    void Read(const Tuning::Section& in)
    {
        in(fall_margin, "fall_margin");
        in(chord_error, "chord_error", EPS);
        in(spread_deviations, "spread_deviations", EPS_L);
        in(spread_narrowing, "spread_narrowing", EPS_L);
    }
};
inline const Tuning::Table<FlightRules> g_flight{"engine_bullet_flight"};

struct StrikeRules
{
    float bounce_spread; // degrees
    Fvector2 bounce_along;
    float bend_most; // degrees
    float sheet_thickness; // what a sheet holds a bullet for, in metres of its material

    void Read(const Tuning::Section& in)
    {
        in(bounce_spread, "bounce_spread");
        in(bounce_along, "bounce_along", -1.f, 1.f);
        in(bend_most, "bend_most", 0.f, 89.f);
        in(sheet_thickness, "sheet_thickness");
    }
};
inline const Tuning::Table<StrikeRules> g_strikes{"engine_bullet_strikes"};

// A direction around `ahead`: the angle is normally distributed, its deviation is a share of `dispersion`, and it never exceeds
// `dispersion` (radians). `ahead` is a unit vector.
Fvector scatter(const Fvector& ahead, float dispersion, RandomStream& random);

// The free flight of a bullet from the muzzle or from its last contact. Drag takes the same share of the first speed every
// second; the wind pushes by as much as the drag holds back (Didion: drift = wind * lag). Shortly before the drag would
// have eaten that speed the bullet goes over to a free fall.
struct Flight
{
    Fvector origin{};
    Fvector velocity{};
    Fvector wind{};
    float gravity{};
    float drag{}; // 1/s

    // When the free fall begins, in seconds from the origin.
    float fall_time() const;
    Fvector position(float time) const;
    Fvector velocity_at(float time) const;
    // The motion is uniformly accelerated before the fall and after it; this is the acceleration at `time`.
    Fvector acceleration(float time) const;
};

// A straight piece that stands for the arc between two moments of a flight.
struct Chord
{
    Fvector from{};
    Fvector direction{};
    float length{};
    float begin{};
    float end{};
    // Speed at the beginning and acceleration, both along the direction.
    float speed{};
    float acceleration{};

    // The moment at which the bullet has covered `distance` of the piece.
    float time_at(float distance) const;
};

// The longest chord from `begin` that ends no later than `end`, is no longer than `reach` and lies as near the arc as it has to.
Chord chord(const Flight& flight, float begin, float end, float reach);

// What a bullet is to the things it meets.
struct Bullet
{
    float armor_piercing{};
    // The share of a material's resistance a beam loses of its own piercing; a beam keeps its speed and its direction.
    float beam_wear{};
    bool beam{};
    bool may_bounce{};
};

// What a material is to a bullet: the piercing it takes to get through, the speed lost per metre inside, whether a bullet
// may bounce off it. The default is that of a material nobody knows.
struct Surface
{
    float resistance{1.f};
    float density{1.f};
    bool bounces{};

    bool open() const { return fis_zero(resistance); }
};

enum class Outcome : u8
{
    bounced,
    stopped,
    passed,
};

struct Strike
{
    Outcome outcome{Outcome::stopped};
    Fvector direction{};
    float speed{};
    float armor_piercing{};
};

// The limits of the speed a bullet keeps when it bounces, [bullet_manager] collision_energy_min and collision_energy_max.
struct BounceLoss
{
    float straight{};
    float kept{};
};

// The share of its speed a bullet keeps at a face of a material, 0 when it gets no further.
float face_share(float armor_piercing, float resistance);

// A bullet flying along `direction` at `speed` meets a face. A bullet that passes has the speed it has right behind the
// face, along its old direction. `normal` is a unit vector, on either side of the face.
Strike strike(const Bullet& bullet, const Fvector& direction, float speed, const Fvector& normal, const Surface& surface,
    const BounceLoss& loss, RandomStream& random);

// The bullet leaves a solid it has entered: `entry` is what the entry made of it, `last` the material of the face it leaves
// by, `thickness` the way between the faces in metres.
Strike leave(const Bullet& bullet, const Strike& entry, float density, float thickness, const Surface& last);

// The direction of a bullet that has got through something: it bends by the more, the more of its speed it has lost.
Fvector bend(const Fvector& direction, float speed_before, float speed_after, RandomStream& random);
} // namespace combat

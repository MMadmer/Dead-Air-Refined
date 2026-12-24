// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What an effect of the weather - a blowout, a psi storm, a storm of a module - does along its time besides its keys: phases
// one after another, and tracks of numbers that run through them. It is written in the effect's own file
// (docs/dead-air/WEATHER.md, "Timelines") and follows from the moment alone, so a loaded game goes on where it was.
#pragma once

#include "xrCore/_vector2.h"
#include "xrCore/_vector3d.h"
#include "xrCore/xrstring.h"
#include "xrCommon/xr_vector.h"

#include <array>

class CEnvAmbient;
class CInifile;
struct SThunderboltCollection;

namespace env
{
class Weather;

class Timeline
{
public:
    // The numbers the engine acts on. A track of any other name is the scripts' own.
    enum Track : u32
    {
        wind, // at least so many metres a second at 10 m, from the side the front comes from
        clouds, // how far the deck closes, 0..1
        rain, // at least so much falls, 0..1
        lightning, // at least so many strikes a minute
        haze, // the share of the view the fog takes
        shade, // the share of the light it takes
        track_count
    };
    struct Phase
    {
        shared_str name;
        // Seconds of the game's clock, as the times of the effect's keys.
        float begin{};
        float end{};
        CEnvAmbient* ambient{};
    };

    // Reads what the effect's file says; without phases there is no timeline. `length` is the time of its last key.
    void Load(const CInifile& config, Weather& weather, pcstr effect, float length);
    void Save(CInifile& config) const;

    explicit operator bool() const { return !m_phases.empty(); }
    float Length() const { return m_phases.empty() ? 0.f : m_phases.back().end; }

    // Null before the first phase and after the last one.
    const Phase* At(float time) const;
    const Phase* Find(pcstr phase) const;
    float Value(Track track, float time) const { return m_engine[track].At(time); }
    // 0 for a track there is none of. Before the first phase a track has its first value and after the last one its last.
    float Value(pcstr track, float time) const;

    // The way its front goes over the ground (x and z of the world), and by how many seconds of the player's time later than
    // to the world's origin it comes to a place; everywhere at once without a speed.
    const Fvector2& Way() const { return m_way; }
    float Delay(const Fvector3& at) const { return (at.x * m_way.x + at.z * m_way.y) * m_seconds_a_metre; }
    // The strikes of its lightning; null leaves them to the weather's keys.
    SThunderboltCollection* Bolts() const { return m_bolts; }

private:
    struct Point
    {
        float time{};
        float value{};
    };
    struct Curve
    {
        shared_str name;
        xr_vector<Point> points; // by their time
        float At(float time) const;
    };
    struct Line
    {
        shared_str section, key, value;
    };
    void LoadTrack(const CInifile& config, pcstr section, pcstr effect, Curve& curve) const;

    xr_vector<Phase> m_phases;
    std::array<Curve, track_count> m_engine;
    xr_vector<Curve> m_own;
    Fvector2 m_way{0.f, -1.f};
    float m_seconds_a_metre{};
    SThunderboltCollection* m_bolts{};
    xr_vector<Line> m_text; // as it was read, for Save
};
} // namespace env

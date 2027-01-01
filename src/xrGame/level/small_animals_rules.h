// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The rules of the small animals (small_animals.h): what a kind of them is, as [animals] of dead_air_x64_animals.ltx says,
// the effect it is played by, and which places are theirs in a night. The running game is asked nothing here.
#pragma once

#include "base/hour_range.h"
#include "xrCore/Tuning.h"

#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

class CInifile;

namespace Animals
{
enum class Where : u8
{
    Carrion, // over a body
    Nook, // closed in by walls
    WaterEdge,
    Wood,
    Ground, // anywhere
};

enum class Sky : u8
{
    Any,
    Open,
    Closed,
};

// configs\engine\small_animals.ltx
struct Usual
{
    Fvector2 distance;
    float again, rush_speed, hit_radius;
    Fvector2 voice_every;
    float let_go, runs_from_slow, cell, storey;
    shared_str voices;

    void Read(const Tuning::Section& in)
    {
        in(distance, "distance", 0.f, 1000.f);
        in(again, "again");
        in(rush_speed, "rush_speed");
        in(hit_radius, "hit_radius");
        in(voice_every, "voice_every", 0.f, 3600.f);
        in(let_go, "let_go", 1.f);
        in(runs_from_slow, "runs_from_slow");
        in(cell, "cell", 1.f);
        in(storey, "storey", 0.1f);
        in(voices, "voices");
    }
};
inline const Tuning::Table<Usual> g_usual{"engine_small_animals"};

struct Kind
{
    static constexpr u32 most_in_flock = 64;
    static constexpr float farthest_seen = 150; // metres from the camera a flock may appear at, at most

    std::string behaviour; // <file under gamedata\effects>/<emitter>
    std::string models, motions; // names with commas between them
    std::vector<float> lengths; // seconds, of each motion
    u32 fewest{1}, greatest{1}; // of them in a flock
    std::optional<Where> where;
    std::vector<std::string> levels; // all when there are none
    Sky sky{};
    HourRange hours;
    float carrion_age{}; // minutes of the game
    float most_rain{flt_max}; // mm an hour
    float nearest{g_usual->distance.x}, farthest{g_usual->distance.y}; // metres from the camera at which a flock appears
    u32 most{1}; // flocks at once
    float chance{1};
    float again{g_usual->again}; // minutes of the game a place stays empty after its flock has been disturbed
    float wary_radius{}, rush_radius{}, rush_speed{g_usual->rush_speed}, shot_radius{}, blast_radius{};
    float hit_radius{g_usual->hit_radius};
    std::string voice, voice_frightened, voice_shot;
    float voice_least{g_usual->voice_every.x}, voice_most{g_usual->voice_every.y}; // seconds between two sounds of one animal
    std::vector<std::pair<std::string, float>> numbers; // the user.* of the behaviour

    // A section of the config; when it cannot be read, `mistake` says why.
    static std::optional<Kind> read(const CInifile& config, pcstr section, std::string& mistake);

    bool lives_on(std::string_view level) const;
    bool likes(const bool under_sky) const { return sky == Sky::Any || under_sky == (sky == Sky::Open); }
    bool appears_at(const float distance) const { return distance >= nearest && distance <= farthest; }
    // Beyond it a flock is let go.
    float reach() const { return farthest * g_usual->let_go; }

    // What drives them off by its speed: how near it has to come for them to run, and to make off quietly. 0 is not at all.
    bool is_shy() const { return wary_radius > 0 || rush_radius > 0; }
    float runs_within(const float speed) const { return speed >= rush_speed ? rush_radius : wary_radius * g_usual->runs_from_slow; }
    float wary_within(const float speed) const { return speed >= rush_speed ? 0.f : wary_radius; }

    // The effect that is one flock: an emitter `flock` like the behaviour, with the model, the numbers and the voices.
    std::string effect_text() const;
};

// Numbers drawn from what they are about: the same ones whenever they are asked for.
class Drawn
{
    static constexpr u64 step = 0x9e3779b97f4a7c15;

    u64 m_state{};

    static constexpr u64 mixed(u64 bits)
    {
        bits = (bits ^ bits >> 30) * 0xbf58476d1ce4e5b9;
        bits = (bits ^ bits >> 27) * 0x94d049bb133111eb;
        return bits ^ bits >> 31;
    }

public:
    constexpr explicit Drawn(const std::initializer_list<u32> about)
    {
        for (const u32 one : about)
            m_state = mixed(m_state + step + one);
    }

    constexpr u32 next() { return u32(mixed(m_state += step) >> 32); }
    // From 0 to below 1.
    constexpr float share() { return float(next() >> 8) / float(1 << 24); }
};

// Where a flock may live in one night: a square of the level, and one floor of it.
struct Cell
{
    u32 level, kind; // hashes of the names
    u32 night;
    s32 x, z;

    static float side() { return g_usual->cell; } // metres
    static s32 number_at(const float along) { return s32(std::floor(along / side())); }

    Drawn points() const { return Drawn{level, kind, night, u32(x), u32(z)}; }
    // First the number the flock is known by, then its luck.
    Drawn flock(const float height) const
    {
        return Drawn{level, kind, night, u32(x), u32(z), u32(s32(std::floor(height / g_usual->storey)))};
    }
};
} // namespace Animals

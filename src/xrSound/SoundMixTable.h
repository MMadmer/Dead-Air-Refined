// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCommon/xr_string.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/_vector3d.h"

#include <array>
#include <initializer_list>

class CInifile;
namespace XMS::Assets
{
struct SoundMix;
}

// Sounds that are turned up and down, muted and heard in rooms together.
struct SoundBus
{
    xr_string name;
    u8 parent{};            // stands before it in the table
    float volume{ 1.f };    // the table's own, beside the player's
    const float* slider{};  // the player's, if he has one for it
    float room{ 1.f };      // how much of the room there is on what sounds in the world,
    float flat_room{};      // and on what somebody plays without a place in it
    float crossfade{};      // seconds in which one sound of an owner takes over from another
    float fade_out{};       // seconds in which what is stopped goes out; none is at once
    float vary_pitch{};     // how much higher or lower than recorded a playing may be, as a share
    float vary_level{};     // and how much quieter, in decibels
};

// While some buses are heard others step back.
struct SoundDuck
{
    xr_string name;
    u32 by{}, of{};                // buses, a bit each
    float from{ -40.f }, full{ -20.f }; // the loudness at which it begins, and has gone all the way
    float amount{};                // decibels
    float attack{ .05f }, release{ .5f }; // seconds to 63 % of the way, down and back
};

// What the game may be in for a while - a man is stunned, somebody talks to him - and what every bus sounds like then.
struct SoundState
{
    // One bus as the state has it once it is there, all that belongs to it included.
    struct Change
    {
        u8 bus{};
        float volume{ 1.f };
        float highs{ 1.f }; // what is left of the tones above 5 kHz: a wall of water, a stunned ear
    };

    xr_string name;
    float enter{ .3f }, leave{ .6f }; // seconds from nothing to the whole of it, and back
    xr_vector<Change> changes;
};

// Of some sounds there are only so many at once, whatever room there is.
struct SoundLimit
{
    xr_string name;
    u32 at_once{};
    xr_vector<u32> types; // whose sounds it is for when their rule names no limit
};

// How far apart the loudest and the quietest may be, in LUFS and decibels.
struct SoundRange
{
    float ceiling{ -1.f }; // the highest the wave of the whole mix may go
    float loud{ 0.f }, loud_ratio{ 1.f };      // what is louder is brought nearer to it by so many times,
    float quiet{ -120.f }, quiet_ratio{ 1.f }; // and so is what is quieter,
    float raise{};                             // but by no more than this

    // What a sound of that loudness is changed by, in decibels.
    [[nodiscard]] float change(float loudness) const;
};

// The setting: Options, Sound, Dynamic range (snd_dynamic_range).
enum class SoundRanges : u32
{
    Auto, // as the output is: a pair of headphones or speakers
    Headphones,
    Speakers,
    Night,
};

// Where on the player what he holds, wears and does is heard: it goes along with him.
struct SoundPlace
{
    xr_string name;
    Fvector at{}; // to the right, up and ahead of the head, in metres
    float size{ .3f };
    bool with_view{}; // turns with his eyes, as what he holds does, not with his body
};

// The mix as a table: the buses with their routing, what steps back for what, the states, the limits, the ranges, the
// places on the body. Read once before the sound engine starts and the same from then on, for every thread. The file and
// its words are described in docs/dead-air/SOUND.md, "The mix".
class SoundMixTable final
{
public:
    static constexpr u32 BUSES = 32; // a mask of them is one u32
    static constexpr u32 STATES = 16;
    static constexpr u8 NONE = u8(-1);
    // Those everything else belongs to: the player's volume of effects, his volume of music, and the one of the music he
    // hears in the menu and while a level loads.
    static constexpr u8 EFFECTS = 0, MUSIC = 1, MENU = 2, ROOTS = 3;

    using Gains = std::array<float, BUSES>;
    using Shares = std::array<float, STATES>; // of the states: 0 is out of it, 1 the whole of it

    // Without a table there are the roots alone.
    SoundMixTable();
    explicit SoundMixTable(const CInifile& ini);
    // What a module says of the mix goes over the table it is read from.
    static void lay_over(CInifile& ini, const XMS::Assets::SoundMix& mix);

    [[nodiscard]] const xr_vector<SoundBus>& buses() const { return m_buses; }
    [[nodiscard]] const xr_vector<SoundDuck>& ducks() const { return m_ducks; }
    [[nodiscard]] const xr_vector<SoundState>& states() const { return m_states; }
    [[nodiscard]] const xr_vector<SoundLimit>& limits() const { return m_limits; }
    // Of an output, never `Auto`.
    [[nodiscard]] const SoundRange& range(SoundRanges which) const { return m_ranges[u32(which)]; }

    // NONE when there is none of that name, in any case of its letters.
    [[nodiscard]] u8 find(const xr_string& bus) const;
    [[nodiscard]] u8 find_state(const xr_string& state) const;
    [[nodiscard]] u8 find_limit(const xr_string& limit) const;
    // The last limit there is of what plays with this type; NONE when there is none.
    [[nodiscard]] u8 limit_of(u32 type) const;
    // The root a bus belongs to.
    [[nodiscard]] u8 root(u8 bus) const;
    // The bus of one playing: the first of those asked for that there is and that fits. Music is on a bus of the
    // music's, whatever is asked for, and nothing else is.
    [[nodiscard]] u8 route(std::initializer_list<u8> asked, bool music) const;
    // NONE when there is no place of that name.
    [[nodiscard]] u8 find_place(const xr_string& place) const;
    [[nodiscard]] const SoundPlace& place(u8 index) const { return m_places[index]; }

    // What the table and the player's sliders make of every bus, its parents included.
    [[nodiscard]] Gains volumes() const;

private:
    xr_vector<SoundBus> m_buses;
    xr_vector<SoundDuck> m_ducks;
    xr_vector<SoundState> m_states;
    xr_vector<SoundLimit> m_limits;
    xr_vector<SoundPlace> m_places;
    std::array<SoundRange, u32(SoundRanges::Night) + 1> m_ranges;

    void read_bus(const CInifile& ini, const xr_string& name);
    void read_duck(const CInifile& ini, const xr_string& name);
    void read_state(const CInifile& ini, const xr_string& name);
    void read_limit(const CInifile& ini, const xr_string& name);
    void read_place(const CInifile& ini, const xr_string& name);
    void read_range(const CInifile& ini, SoundRanges which, pcstr section);
};

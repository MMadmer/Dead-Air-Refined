// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCommon/xr_string.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/_vector3d.h"

#include <array>
#include <initializer_list>

class CInifile;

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

// The mix as a table: the buses with their routing, what steps back for what, the ranges, the places on the body. Read
// once before the sound engine starts and the same from then on, for every thread. The file and its words are described
// in docs/dead-air/SOUND.md, "The mix".
class SoundMixTable final
{
public:
    static constexpr u32 BUSES = 16;
    static constexpr u8 NONE = u8(-1);
    // The two everything else belongs to: the player's volume of effects and his volume of music.
    static constexpr u8 EFFECTS = 0, MUSIC = 1;

    using Gains = std::array<float, BUSES>;

    // Without a table there are the two alone.
    SoundMixTable();
    explicit SoundMixTable(const CInifile& ini);

    [[nodiscard]] const xr_vector<SoundBus>& buses() const { return m_buses; }
    [[nodiscard]] const xr_vector<SoundDuck>& ducks() const { return m_ducks; }
    // Of an output, never `Auto`.
    [[nodiscard]] const SoundRange& range(SoundRanges which) const { return m_ranges[u32(which)]; }

    // NONE when there is no bus of that name.
    [[nodiscard]] u8 find(const xr_string& bus) const;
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
    xr_vector<SoundPlace> m_places;
    std::array<SoundRange, u32(SoundRanges::Night) + 1> m_ranges;

    [[nodiscard]] bool musical(u8 bus) const;
    void read_bus(const CInifile& ini, const xr_string& name);
    void read_duck(const CInifile& ini, const xr_string& name);
    void read_place(const CInifile& ini, const xr_string& name);
    void read_range(const CInifile& ini, SoundRanges which, pcstr section);
};

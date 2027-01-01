// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/_vector3d.h"
#include "xrCore/Tuning.h"

#include <algorithm>
#include <array>
#include <cmath>

// Decibels in three bands: around 250 Hz, 1250 Hz and 5 kHz.
struct SoundBands
{
    float low{}, mid{}, high{};

    SoundBands& operator+=(const SoundBands& b)
    {
        low += b.low;
        mid += b.mid;
        high += b.high;
        return *this;
    }
    friend SoundBands operator+(SoundBands a, const SoundBands& b) { return a += b; }
    friend SoundBands operator*(const SoundBands& a, float k) { return { a.low * k, a.mid * k, a.high * k }; }

    // Each band by itself.
    template <typename Function>
    [[nodiscard]] static SoundBands each(Function&& function, const SoundBands& a, const SoundBands& b)
    {
        return { function(a.low, b.low), function(a.mid, b.mid), function(a.high, b.high) };
    }
};

[[nodiscard]] inline float gain_to_decibels(float gain) { return 20.f * std::log10(std::max(gain, 1e-6f)); }
[[nodiscard]] inline float decibels_to_gain(float decibels) { return std::pow(10.f, decibels / 20.f); }
[[nodiscard]] inline float decibels_to_energy(float decibels) { return std::pow(10.f, decibels / 10.f); }

// "low, middle, high" of a table.
inline void read_bands(const Tuning::Section& in, SoundBands& bands, pcstr key)
{
    std::array<float, 3> read{};
    in(read, key);
    bands = { read[0], read[1], read[2] };
}

// Seconds that are held against a clock, which counts in doubles.
inline void read_seconds(const Tuning::Section& in, double& seconds, pcstr key)
{
    std::array<double, 1> read{};
    in(read, key);
    seconds = read[0];
}

// configs\engine\sound_air.ltx: this and the two tables after it.
struct SoundAirData
{
    float temperature, humidity; // before the weather has told
    float temperature_step, humidity_step;
    float silence;

    void Read(const Tuning::Section& in)
    {
        in(temperature, "temperature");
        in(humidity, "humidity");
        in(temperature_step, "temperature_step");
        in(humidity_step, "humidity_step");
        in(silence, "silence", 1e-30f, 1.f);
    }
};
inline const Tuning::Table<SoundAirData> g_sound_air{"engine_sound_air"};

struct SoundBendData
{
    float steep, most;

    void Read(const Tuning::Section& in)
    {
        in(steep, "steep", 0.f);
        in(most, "most");
    }
};
inline const Tuning::Table<SoundBendData> g_sound_bend{"engine_sound_bend"};

struct SoundWindData
{
    float height, heights, loudest;
    float settling, calm, strong;
    SoundBands with, against;

    void Read(const Tuning::Section& in)
    {
        in(height, "height", 0.f);
        in(heights, "heights", 0.f);
        in(loudest, "loudest");
        in(settling, "settling", .001f);
        in(calm, "calm");
        in(strong, "strong", .001f);
        read_bands(in, with, "with");
        read_bands(in, against, "against");
    }

    // Metres under which it has no say in any way.
    [[nodiscard]] float nearest() const { return height * heights; }
};
inline const Tuning::Table<SoundWindData> g_sound_wind{"engine_sound_wind"};

// What a bend takes (after Maekawa) by its detour in metres.
[[nodiscard]] inline SoundBands bend_loss(float detour)
{
    constexpr SoundBands HALF_WAVES{ 1.46f, 7.3f, 29.f }; // in a metre
    const SoundBendData& bend = *g_sound_bend;
    return SoundBands::each(
        [&bend](float turns, float) { return std::min(10.f * std::log10(1.f + bend.steep * turns), bend.most); },
        HALF_WAVES * std::max(detour, 0.f), {});
}

[[nodiscard]] inline SoundBands bend_loss(const Fvector& from, const Fvector& corner, const Fvector& to)
{
    return bend_loss(from.distance_to(corner) + corner.distance_to(to) - from.distance_to(to));
}

// The point of a line between its ends that is nearest to another one.
[[nodiscard]] inline Fvector nearest_between(const Fvector& from, const Fvector& to, const Fvector& at)
{
    Fvector along, reach;
    along.sub(to, from);
    reach.sub(at, from);
    const float share = reach.dotproduct(along) / std::max(along.square_magnitude(), EPS_S);
    return Fvector(from).mad(along, std::clamp(share, 0.f, 1.f));
}

// What the one filter of a path to the listener is told: how much passes, and how much of it at 5 kHz.
struct SoundTone
{
    float gain{ 1.f }, highs{ 1.f };

    SoundTone() = default;
    SoundTone(float gain, float highs) : gain(gain), highs(highs) {}
    // The filter's shelf has half its decibels at the frequency it is given for, and the middle band lies under it:
    // the two lower bands share the gain, the shelf goes twice as deep as the highs are to.
    explicit SoundTone(const SoundBands& loss)
    {
        const float all = .5f * (loss.low + loss.mid);
        gain = decibels_to_gain(-all);
        highs = decibels_to_gain(-std::clamp(2.f * (loss.high - all), 0.f, 60.f));
    }

    bool operator==(const SoundTone&) const = default;
};

// The air sound travels through: how fast, and what a metre of it takes (ISO 9613-1).
class SoundAir
{
    float m_temperature{}, m_humidity{}; // until it is told there is none
    float m_speed{};
    SoundBands m_loss;

    [[nodiscard]] float loss_of(float frequency) const
    {
        const float kelvin = m_temperature + 273.15f;
        const float warm = kelvin / 293.15f;
        const float saturated = std::pow(10.f, 4.6151f - 6.8346f * std::pow(273.16f / kelvin, 1.261f));
        const float water = 100.f * m_humidity * saturated;
        const float oxygen = 24.f + 4.04e4f * water * (.02f + water) / (.391f + water);
        const float nitrogen =
            (9.f + 280.f * water * std::exp(-4.17f * (std::pow(warm, -1.f / 3.f) - 1.f))) / std::sqrt(warm);
        const float square = frequency * frequency;
        return 8.686f * square *
            (1.84e-11f * std::sqrt(warm) +
                std::pow(warm, -2.5f) *
                    (.01275f * std::exp(-2239.1f / kelvin) / (oxygen + square / oxygen) +
                        .1068f * std::exp(-3352.f / kelvin) / (nitrogen + square / nitrogen)));
    }

public:
    // As it is before the weather has told.
    void rest() { set(g_sound_air->temperature, g_sound_air->humidity); }

    // Degrees Celsius, and the share of the water the air could hold.
    void set(float temperature, float humidity)
    {
        m_temperature = std::clamp(temperature, -40.f, 50.f);
        m_humidity = std::clamp(humidity, .1f, 1.f);
        m_speed = 331.3f * std::sqrt(1.f + m_temperature / 273.15f);
        m_loss = { loss_of(250.f), loss_of(1250.f), loss_of(5000.f) };
    }
    [[nodiscard]] bool is(float temperature, float humidity) const
    {
        return std::abs(m_temperature - temperature) < g_sound_air->temperature_step &&
            std::abs(m_humidity - humidity) < g_sound_air->humidity_step;
    }

    [[nodiscard]] float speed() const { return m_speed; } // metres a second
    [[nodiscard]] const SoundBands& loss() const { return m_loss; } // of a metre
};

// The wind on a long way over the ground. It blows the faster the higher it is, so a sound that goes with it is bent
// down and passes over what the ground takes, and one that goes against it is bent up and leaves a shadow. Where the
// numbers come from is in docs/dead-air/SOUND.md, "The wind".
class SoundWind
{
public:
    // A way as the wind finds it.
    struct Way
    {
        float share{};  // of it that lies under the open sky
        float height{}; // metres over the ground, of that share
    };

    void tell(const Fvector& velocity) { m_told = velocity; } // metres a second
    void follow(float dt)
    {
        m_velocity.lerp(Fvector(m_velocity), m_told, 1.f - std::exp(-dt / g_sound_wind->settling));
    }

    // Hard enough for any sound to be heard otherwise.
    [[nodiscard]] bool blows() const { return m_velocity.square_magnitude() > _sqr(g_sound_wind->calm); }

    // What it takes of a sound, in decibels, below zero what it brings; `line` goes from the sound to the listener.
    [[nodiscard]] SoundBands loss(const Fvector& line, const Way& way) const
    {
        const SoundWindData& wind = *g_sound_wind;
        const float length = line.magnitude();
        const float open = length * way.share, nearest = wind.heights * std::max(way.height, wind.height);
        if (open <= nearest)
            return {};
        const float along = line.dotproduct(m_velocity) / length;
        const float strength = std::abs(along) - wind.calm;
        if (strength <= 0.f)
            return {};
        return (along > 0.f ? wind.with : wind.against) *
            ((1.f - nearest / open) * (1.f - std::exp(-strength / wind.strong)));
    }

private:
    Fvector m_told{}, m_velocity{};
};

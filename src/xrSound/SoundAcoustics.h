// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/_vector3d.h"

#include <algorithm>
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

// What a bend takes (after Maekawa) by its detour in metres.
[[nodiscard]] inline SoundBands bend_loss(float detour)
{
    constexpr SoundBands HALF_WAVES{ 1.46f, 7.3f, 29.f }; // in a metre
    static constexpr float STEEP = 5.f, MOST = 24.f;
    return SoundBands::each([](float turns, float) { return std::min(10.f * std::log10(1.f + STEEP * turns), MOST); },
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
    float m_temperature{ 15.f }, m_humidity{ .6f };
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
    SoundAir() { set(m_temperature, m_humidity); }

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
        return std::abs(m_temperature - temperature) < .5f && std::abs(m_humidity - humidity) < .02f;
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

    static constexpr float HEIGHT = 2.5f; // metres over the ground: of the lowest way there is, and of the wind it is told
    static constexpr float HEIGHTS = 20.f; // of a way: so far it goes before the wind has a say in it
    static constexpr float NEAREST = HEIGHT * HEIGHTS;
    static constexpr float LOUDEST = 1.5f; // times as loud as in still air, and so as far, at the most

    void tell(const Fvector& velocity) { m_told = velocity; } // metres a second
    void follow(float dt)
    {
        m_velocity.lerp(Fvector(m_velocity), m_told, 1.f - std::exp(-dt / SETTLING));
    }

    // Hard enough for any sound to be heard otherwise.
    [[nodiscard]] bool blows() const { return m_velocity.square_magnitude() > CALM * CALM; }

    // What it takes of a sound, in decibels, below zero what it brings; `line` goes from the sound to the listener.
    [[nodiscard]] SoundBands loss(const Fvector& line, const Way& way) const
    {
        const float length = line.magnitude();
        const float open = length * way.share, nearest = HEIGHTS * std::max(way.height, HEIGHT);
        if (open <= nearest)
            return {};
        const float along = line.dotproduct(m_velocity) / length;
        const float strength = std::abs(along) - CALM;
        if (strength <= 0.f)
            return {};
        return (along > 0.f ? WITH : AGAINST) * ((1.f - nearest / open) * (1.f - std::exp(-strength / STRONG)));
    }

private:
    static constexpr float SETTLING = 3.f; // seconds to 63 % of a change: a gust is heard, a flutter is not
    static constexpr float CALM = .35f;    // metres a second along the way that change nothing
    static constexpr float STRONG = 1.4f;  // and past them to 63 % of all there is
    static constexpr SoundBands WITH{ -3.f, -4.f, -5.f }, AGAINST{ 6.f, 10.f, 12.f };

    Fvector m_told{}, m_velocity{};
};

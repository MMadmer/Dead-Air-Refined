// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The rain of a place (docs/dead-air/WEATHER.md, "What falls"). The weather says how much falls in the mean of the
// country; the cells of the cloud deck, which drift with the wind, say where: heavy rain falls everywhere, light rain in
// showers with dry ground between them. A storm of a timeline adds its own, by the place along its way.
#pragma once

#include "WeatherFrame.h"

#include <array>

class CEnvDescriptorMixer;

namespace env
{
// The cells of the deck about the eye, for whoever asks many places at once and for the haze (r3\da_haze.cs): the share of
// the sky with less cloud than a place has. It lies in the deck's own metres, a place less the drift.
struct RainMap
{
    static constexpr u32 side = 64;
    static constexpr float texel = 128.f;
    static constexpr float extent = side * texel;

    Fvector2 corner{};
    std::array<u16, side * side> cells{};

    // Where the map about an eye begins: it moves by whole texels.
    static Fvector2 CornerAbout(const Fvector2& eye, const Fvector2& drift);
    void Fill(const Fvector2& from);
    float At(float x, float z) const;
};

struct RainFrame
{
    static constexpr float everywhere = 1.f; // the rain that leaves no place out: the heaviest of all

    float asked{}; // the mean of the country, 0..1, without a storm's
    float dry{}; // the share of the country it does not fall on, for r3\da_rain_field.h; negative where there is none
    float top{}; // what falls in the middle of a shower
    float clouds{}; // how far the deck says where it falls, 0..1: a weather without clouds rains everywhere
    Fvector2 drift{}; // of the deck, metres
    Fvector2 eye{};
    FrontFrame front;
    float here{}; // at the eye, as it comes and goes over seconds

    // Whether it falls in one place and not in another by the clouds alone.
    bool HasGaps() const { return clouds > 0.f && asked > 0.f && asked < everywhere; }
    // By the share of the sky with less cloud than the place has.
    float FromClouds(float share) const;
    float FromStorm(float x, float z) const;
    // Under the open sky, 0..1. Any thread.
    float At(const Fvector& pos) const;
    // The same number for many places, the cells read from a map.
    float At(float x, float z, const RainMap& map) const;

    // A rain of the mean `asked` over the country (0..1): sets what depends on it.
    void Ask(float mean);
};

class RainField
{
public:
    // `open`: the level lies under the sky. The rain comes and goes over seconds, but `at_once` - a level's first moments, a
    // jump of the clock - takes it as it is.
    void Update(const CEnvDescriptorMixer& weather, const Fvector2& drift, const Fvector& eye, bool open, float delta, bool at_once);
    void Reset();
    const RainFrame& State() const { return m_now; }

private:
    RainFrame m_now;
};
} // namespace env

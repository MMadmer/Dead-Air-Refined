// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "env/WeatherLayers.h"

#include "env/Weather.h"

#include <algorithm>

namespace env
{
namespace
{
constexpr float color_most = 4.f, distance_most = 9000.f;

constexpr std::array<WeatherLayers::KeyRow, WeatherLayers::key_count> key_rows{{
    {"fog_color", 3, 0.f, color_most},
    {"fog_tint", 3, 0.f, color_most},
    {"sky_color", 3, 0.f, color_most},
    {"sky_tint", 3, 0.f, color_most},
    {"ambient", 3, 0.f, color_most},
    {"ambient_tint", 3, 0.f, color_most},
    {"hemi_color", 3, 0.f, color_most},
    {"hemi_tint", 3, 0.f, color_most},
    {"sun_color", 3, 0.f, color_most},
    {"sun_tint", 3, 0.f, color_most},
    {"clouds_color", 3, 0.f, color_most},
    {"clouds_tint", 3, 0.f, color_most},
    {"fog_density", 1, 0.f, 1.f},
    {"fog_distance", 1, 1.f, distance_most},
    {"far_plane", 1, 50.f, distance_most},
    {"clouds", 1, 0.f, 1.f},
    {"rain", 1, 0.f, 1.f},
    {"sun_shafts", 1, 0.f, 1.f},
}};

float toward(float from, float to, float share) { return from + (to - from) * share; }
} // namespace

std::span<const WeatherLayers::KeyRow, WeatherLayers::key_count> WeatherLayers::Keys() { return key_rows; }

WeatherLayers::Layer* WeatherLayers::Find(const shared_str& owner)
{
    const auto found = std::find_if(m_layers.begin(), m_layers.end(), [&](const Layer& layer) { return layer.owner == owner; });
    return found == m_layers.end() ? nullptr : &*found;
}

void WeatherLayers::Layer::Go(const Shares& shares, float time)
{
    from = now;
    to = shares;
    // A number that comes or goes does so by its weight alone.
    for (size_t key = 0; key < key_count; ++key)
    {
        if (from[key].weight <= 0.f)
            from[key].value = to[key].value;
        if (to[key].weight <= 0.f)
            to[key].value = from[key].value;
    }
    passed = 0.f;
    seconds = time;
    now = seconds > 0.f ? from : to;
}

bool WeatherLayers::Set(const shared_str& owner, const Shares& shares, float seconds)
{
    Layer* layer = Find(owner);
    if (!layer)
    {
        if (m_layers.size() >= most)
            std::erase_if(m_layers, [](const Layer& other) { return other.leaves; });
        if (m_layers.size() >= most)
            return false;
        layer = &m_layers.emplace_back();
        layer->owner = owner;
    }
    layer->leaves = false;
    layer->Go(shares, seconds);
    return true;
}

void WeatherLayers::Remove(const shared_str& owner, float seconds)
{
    Layer* const layer = Find(owner);
    if (!layer || layer->leaves)
        return;
    layer->leaves = true;
    layer->Go({}, seconds);
}

void WeatherLayers::Step(float seconds)
{
    for (Layer& layer : m_layers)
    {
        if (layer.passed >= layer.seconds)
            continue;
        layer.passed += std::max(seconds, 0.f);
        const float share = std::min(layer.passed / layer.seconds, 1.f);
        for (size_t key = 0; key < key_count; ++key)
        {
            const Share& from = layer.from[key];
            const Share& to = layer.to[key];
            layer.now[key] = {{toward(from.value.x, to.value.x, share), toward(from.value.y, to.value.y, share),
                                  toward(from.value.z, to.value.z, share), 0.f},
                toward(from.weight, to.weight, share)};
        }
    }
    std::erase_if(m_layers, [](const Layer& layer) { return layer.leaves && layer.passed >= layer.seconds; });
}

void WeatherLayers::Apply(CEnvDescriptorMixer& now) const
{
    if (m_layers.empty())
        return;

    for (const Layer& layer : m_layers)
    {
        const auto color = [&](auto& it, Key own, Key tint)
        {
            const Share& to = layer.now[own];
            const Share& by = layer.now[tint];
            const auto channel = [&](float& value, float wanted, float factor)
            { value = toward(value, wanted, to.weight) * toward(1.f, factor, by.weight); };
            channel(it.x, to.value.x, by.value.x);
            channel(it.y, to.value.y, by.value.y);
            channel(it.z, to.value.z, by.value.z);
        };
        color(now.fog_color, fog_color, fog_tint);
        color(now.sky_color, sky_color, sky_tint);
        color(now.ambient, ambient, ambient_tint);
        color(now.hemi_color, hemi_color, hemi_tint);
        color(now.sun_color, sun_color, sun_tint);
        color(now.clouds_color, clouds_color, clouds_tint);

        const auto number = [&](float& value, Key key) { value = toward(value, layer.now[key].value.x, layer.now[key].weight); };
        number(now.fog_density, fog_density);
        number(now.fog_distance, fog_distance);
        number(now.far_plane, far_plane);
        number(now.clouds_color.w, clouds);
        number(now.m_fSunShaftsIntensity, sun_shafts);

        // What the country has, what falls over the eye and how wet it is; of the rain a storm brings a layer only takes.
        number(now.rain_density, rain);
        number(now.own_rain, rain);
        number(now.wetness, rain);
        for (float& place : now.front.rain)
        {
            float here = place;
            number(here, rain);
            place = std::min(place, here);
        }
    }
    now.derive();
}
} // namespace env

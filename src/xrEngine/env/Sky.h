// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The sky's pictures: the two the moment lies between and how far it is from one to the other, with the next one read
// ahead of its hour. CEnvironment owns the one there is.
#pragma once

#include "WeatherFrame.h"

#include "Include/xrRender/EnvironmentRender.h"
#include "Include/xrRender/FactoryPtr.h"

namespace env
{
class Weather;

class Sky
{
public:
    // The skies of the weather's keys, every frame after its mix.
    void Update(const Weather& weather);
    void Clear();

    // How far the sky is between the two pictures that are up, 0..1: the weather's weight, or the last one of the old pair
    // while the pictures of a new one are being read.
    float Weight() const { return m_weight; }
    // The sun of the moment, with the heights the two pictures that are up were painted for.
    const SkySun& Sun() const { return m_sun; }

    // The dome with the sun on it, and the clouds.
    void Render(const WeatherFrame& weather, CLensFlare& sun) { m_render->RenderSky(weather, sun); }
    void RenderClouds(const WeatherFrame& weather);

private:
    FactoryPtr<IEnvironmentRender> m_render;
    float m_weight{};
    SkySun m_sun;
};
} // namespace env

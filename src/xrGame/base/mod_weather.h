// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "base/ModApi.h"
#include "xrEngine/env/WeatherLayers.h"

#include <functional>
#include <string_view>

namespace ModApi
{
// xms.weather: the air of now, and the layers of the modules over it (xrEngine/env/WeatherLayers.h).
extern const Part weather;
} // namespace ModApi

namespace ModWeather
{
// Tells weather_changed. Once a frame, after the environment's own.
void Watch();

// A layer out of the table at that place of the stack, every number of it with that weight. What is wrong is told and left out.
env::WeatherLayers::Shares ReadLayer(lua_State* L, int at, float weight, const std::function<void(std::string_view)>& wrong);
} // namespace ModWeather

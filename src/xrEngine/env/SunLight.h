// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The sun of the weather (docs/dead-air/WEATHER.md, "Day and night" and "The sky"): the stock one, what is left of a sun's
// light at the horizon and what the air takes of a key's.
#pragma once

#include "xrCore/_vector3d.h"
#include "xrEngine/da_climate.h"

#include <optional>
#include <utility>

namespace env
{
// The stock sun at a time of the day, by the key's own turn: the 29th of June of a place near Kyiv, whatever the season.
SDaSun stock_sun(float fGameTime, float azimuth);
// The way the light goes and how much of it there is.
std::pair<Fvector3, float> held_over_horizon(const SDaSun& sun);
// A key's colour of the sun's light under a sun of another height than the one it was painted for: redder the longer its way
// through the air, as bright as it is written.
Fvector3 through_air(const Fvector3& color, std::optional<float> painted, float height);
} // namespace env

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/_vector3d.h"

// The air about the bodies (docs/dead-air/MODDING.md, "Wind"). The physics asks, the weather answers: it stands above the
// physics and defines these (src/xrEngine/env/BodyWeather.cpp).

// Whether there is a level whose air moves.
bool ph_wind_blows();
// Whether a local source (a blast, an anomaly, a rotor) moves the air at the point: it changes from step to step there.
bool ph_wind_stirs(const Fvector& pos);
// The velocity of the air at a body that lies at the point, m/s.
Fvector ph_wind_at(const Fvector& pos);

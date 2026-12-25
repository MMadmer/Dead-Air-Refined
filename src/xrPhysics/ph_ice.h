// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/_vector3d.h"

// The season's ice on a liquid triangle (docs/dead-air/WEATHER.md, ice; xrEngine da_ice.h). The water mesh is
// passable: what touches it from above sinks to the bed. Where the ice holds, a contact on that triangle is a contact
// on the ice material instead, and everything resting on the surface stands on it. Only a body lying on the surface
// takes it - one already standing through it (a man wading in a hole, a body on the bed) keeps passing.
// The physics and the game ask, the weather answers: it stands above the physics and defines these
// (src/xrEngine/env/BodyWeather.cpp).

// Whether still water may bear anything now: without that no contact need be asked about.
bool ph_water_bears();
// The material of a contact at pos with a triangle of material `material`, the body that far under its plane.
u16 ph_contact_material(u16 material, const float* pos, float depth);
// The material a character's feet at `feet` report (steps, the dose of the water): a liquid one is the ice where the
// ice holds over the water there and the feet are on it or within a contact's depth under its plane.
u16 ph_foot_material(u16 material, const Fvector& feet);

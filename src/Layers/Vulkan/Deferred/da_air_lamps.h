// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

namespace xray::render
{
class light;

// The lamps in the air (docs/dead-air/VOLUMETRIC_LIGHT.md, section 4; r4_rendertarget_phase_froxels.cpp): what a lamp's
// light gives the froxel volume. The light volumes' records and the world light grid's carry it to the shaders.
struct DaAirLamp
{
    float gain = 0.f; // the share of its light the air scatters toward the eye per metre of view depth, 0: none
    float inv_reach2 = 0.f; // 1 / its reach in the air ^2
};

// The lamps' light in the air is switched on (r2_volumetric_lights and the lighting's quality).
bool da_air_lamps_on();
// A lamp authored volumetric scatters by its quality and distance in any weather, every lamp by the weather's haze - while
// something stops its light: `shadowed` false is a lamp without a map or a ray, whose haze would stand before the walls
// round it.
DaAirLamp da_air_lamp(const light& L, bool shadowed);
// A light of an effect: `volumetric` is its share in the air.
DaAirLamp da_air_glow(float range, float volumetric);
} // namespace xray::render

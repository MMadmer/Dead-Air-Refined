// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Particles that light: lamps without a shadow and without an object, as many as a shower of sparks has. They go to the
// instanced volumes of the lamps (Deferred/da_light_volumes.cpp) and to the grid of the world's light (da_light_grid.cpp).
#pragma once

#include "xrEffects/Play/Show.h"

namespace xray::render
{
struct EffectLight
{
    Fvector place;
    float range;
    Fvector color;
    float falloff;    // 1: as every lamp's; more: the light keeps closer to its middle
    float volumetric; // how much of it the air shows
};

class EffectLights
{
    xr_vector<EffectLight> m_all;

public:
    static constexpr u32 most = 512;

    // Those that lie close together become one when there are too many of them, and the weakest for the eye are left out.
    void Take(const effects::Show& show, const Fvector& eye);
    void Clear() { m_all.clear(); }
    std::span<const EffectLight> All() const { return m_all; }
};
} // namespace xray::render

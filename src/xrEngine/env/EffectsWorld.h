// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the effects ask of the world while they are simulated: what stands in the way, the wind, and what stirs the air.
#pragma once

#include "xrEffects/Program/World.h"

namespace env
{
class EffectsWorld final : public effects::World
{
public:
    void cast(const effects::Question& question) const override;
    void find_solid(const Fmatrix& place, const std::array<u32, 3>& cells, std::span<u32> bits) const override;
    float exposure(const Fvector& point) const override;
    void feel_wind(const effects::Question& question) const override;
    void feel_stir(const effects::Question& question) const override;
    void ask_stirred(const effects::Question& question) const override;
    void feel_rain(const effects::Question& question) const override;
};
} // namespace env

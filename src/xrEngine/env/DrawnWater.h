// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Which of a level's liquid faces are water. The levels carry liquid faces nothing draws: window frames, cellars, whole
// floors of buildings. Only what the renderer draws a water surface over is water; to everybody else - the ice, the snow,
// the waves, the ground's waterline - the rest does not exist.
#pragma once

#include "xrCDB/xrCDB.h"
#include "xrCommon/xr_vector.h"

namespace env
{
// One byte per triangle of the model's own: 1 where it is a liquid surface (no steeper than 45 degrees) that is drawn.
// `materials` holds the flags of SGameMtl by the triangle's material, `drawn` the boxes of the water surfaces.
[[nodiscard]] xr_vector<u8> drawn_water(
    const CDB::MODEL& model, const xr_vector<u32>& materials, const xr_vector<Fbox>& drawn);
// The same by the game's materials (GMLib) and the level's surfaces (CEnvironment::level_water).
[[nodiscard]] xr_vector<u8> drawn_water(const CDB::MODEL& model);
} // namespace env

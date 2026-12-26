// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The fog volumes of a level (level.fog_vol, or [fog:...] of a module's overlay.things): a box, the boxes the fog flows
// round and a profile of the game's configs that says what pours it. Each is written as an effect of cells.
#pragma once

#include <span>
#include <string>

class CInifile;

namespace effects::classic
{
// `box` and `solids`: the unit cube scaled, turned and moved to where it stands. The effect is played at the place of the box
// without its scale. The profile has to be a whole one (XMS::FogProfileReads).
std::string written_fog(const CInifile& profile, const Fmatrix& box, std::span<const Fmatrix> solids);
// Where it is played.
Fmatrix place_of_fog(const Fmatrix& box);
} // namespace effects::classic

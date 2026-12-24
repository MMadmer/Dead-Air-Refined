// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/xrCore.h"
#include "xrCommon/xr_vector.h"

#include <array>

namespace CDB
{
class MODEL;
}

namespace LevelFaces
{
enum class Water : u8
{
    Stops,
    LetsThrough,
};

// What stops a creature's body in a part of a level, for those who make their ways out of it. On any thread. A wall that
// stops nobody but the player is none.
xr_vector<std::array<Fvector, 3>> in(const CDB::MODEL& level, const Fbox& box, Water water);
} // namespace LevelFaces

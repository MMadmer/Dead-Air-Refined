// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/xrCore.h"
#include "xrCommon/xr_vector.h"

#include <array>
#include "xrEngine/Feel_Touch.h"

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

using Faces = xr_vector<std::array<Fvector, 3>>;

// What stops a creature's body in a part of a level, for those who make their ways out of it: the faces are that and
// nothing else afterwards. On any thread. A wall that stops nobody but the player is none.
void in(const CDB::MODEL& level, const Fbox& box, Water water, Faces& faces);
} // namespace LevelFaces

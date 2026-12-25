// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "level/level_surfaces.h"

#include "level/level_tiles.h"

#include <cmath>
#include <memory>
#include "object/Level.h"
#include "level/level_faces.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/IGame_Level.h"
#include "xrNav/SurfaceSpace.h"
#include "xrNav/SurfaceTile.h"

namespace LevelSurfaces
{
namespace
{
constexpr u32 TilesInFrame = 16;

// Nobody walks on water, and what crawls goes through leaves like everybody.
CLevelTiles<Nav::SurfaceSpace> spaces(LevelFaces::Water::LetsThrough, TilesInFrame);
} // namespace

const Nav::SurfaceSpace& of(const float radius)
{
    // Bodies of about one size share their surfaces.
    const float size = std::ceil(radius * 10.f) / 10.f;
    return spaces.of([&](const Nav::SurfaceSpace& space) { return space.radius() == size; },
        [&] { return std::make_unique<Nav::SurfaceSpace>(Level().ObjectSpace.GetBoundingVolume(), size, LevelTilesRoom); });
}

void changed(const Fbox& box) { spaces.changed(box); }

void update()
{
    spaces.update([](const Nav::SurfaceSpace& space, const u32 tile) {
        return [&space, tile](const auto& faces) { return space.make(tile, faces); };
    });
}

void unload()
{
    spaces.unload([](const Nav::SurfaceSpace& space) {
        Msg("* Surfaces of the level: a body of %.1f m, cells of %.2f m, %u tiles, %zu KB", 2.f * space.radius(),
            space.grid().cell, space.known(), space.memory() >> 10);
    });
}
} // namespace LevelSurfaces

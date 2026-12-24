// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where a body that climbs can be: a ball that rides on the surface, among the triangles of the level around it.
#pragma once

#include "Leap.h"
#include "SurfaceTile.h"

#include <optional>
#include <span>

namespace Nav::Foothold
{
using Level = std::span<const SurfaceTriangle>;

// The nearest to a point within a reach where there is room for it. It is on the side of the surface the point is on; for a
// point on the surface itself that is the side the surface looks to.
std::optional<SurfacePlace> nearest(Level level, const Fvector& point, float reach, float radius);

// Where it comes to stand when it lets go, so many metres straight down at most.
std::optional<SurfacePlace> below(Level level, const SurfacePlace& from, float radius, float deepest);

// Whether there is a surface under it still.
bool bears(Level level, const SurfacePlace& place, float radius);

// Whether it does a leap without meeting anything on the way.
bool lets_through(Level level, const Leap& leap, float radius);
// The part of the level a leap goes through.
Fbox box_of(const Leap& leap, float radius);
} // namespace Nav::Foothold

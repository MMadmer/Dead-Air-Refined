// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ground as whoever crawls sees it: the graph of those who walk, whatever it is kept in. Asked on the thread the
// search runs on.
#pragma once

#include "Path.h"

#include "xrCommon/xr_vector.h"

#include <array>

namespace Nav
{
class SurfaceFloor
{
public:
    static constexpr u32 None = u32(-1);
    using Neighbours = std::array<u32, 4>; // None where there is none

    virtual ~SurfaceFloor() = default;

    // The nearest node under a place, or None.
    virtual u32 node_under(const Fvector& place) const = 0;
    virtual Fvector place_of(u32 node) const = 0;
    // Of the ground of the node at a place.
    virtual float height(u32 node, const Fvector& place) const = 0;
    virtual Neighbours neighbours(u32 node) const = 0;
    virtual float cell() const = 0; // the side of a node, metres

    // Whether this creature may go there, and whether it may be anywhere above it.
    virtual bool is_open(u32 node) const = 0;
    virtual bool is_open_above(u32 node) const = 0;

    // Adds the points of the straight way from a place to a place over the nodes between them, the last among them. False
    // when there is none: what was added means nothing then.
    virtual bool go_straight(
        u32 from_node, const Fvector& from, u32 to_node, const Fvector& to, xr_vector<PathPoint>& points) const = 0;
};
} // namespace Nav

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ground as whoever crawls sees it.
#pragma once

#include "Floor.h"
#include "Path.h"

#include "xrCommon/xr_vector.h"

namespace Nav
{
class SurfaceFloor : public Floor
{
public:
    // Whether this creature may be anywhere above the node.
    virtual bool is_open_above(u32 node) const = 0;

    // Adds the points of the straight way from a place to a place over the nodes between them, the last among them. False
    // when there is none: what was added means nothing then.
    virtual bool go_straight(
        u32 from_node, const Fvector& from, u32 to_node, const Fvector& to, xr_vector<PathPoint>& points) const = 0;
};
} // namespace Nav

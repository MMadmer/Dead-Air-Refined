// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ground as those see it who go over it without walking, crawlers and vehicles: the graph of those who walk, whatever
// it is kept in. Asked on the thread the search runs on.
#pragma once

#include "xrCore/xrCore.h"

#include <array>

namespace Nav
{
class Floor
{
public:
    static constexpr u32 None = u32(-1);
    using Neighbours = std::array<u32, 4>; // towards -x, +z, +x and -z; None where there is none

    virtual ~Floor() = default;

    // Whether there is a node of this number: one that was written down may be of another floor.
    virtual bool holds(u32 node) const = 0;
    // The nearest node under a place, or None.
    virtual u32 node_under(const Fvector& place) const = 0;
    virtual Fvector place_of(u32 node) const = 0;
    // Of the ground of the node at a place.
    virtual float height(u32 node, const Fvector& place) const = 0;
    virtual Neighbours neighbours(u32 node) const = 0;
    virtual float cell() const = 0; // the side of a node, metres
    // Whether this one may go there.
    virtual bool is_open(u32 node) const = 0;
};
} // namespace Nav

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/xrCore.h"

namespace effects
{
// Where something is and how it is turned: first the scale, then the turn, then the place.
struct Placement
{
    Fvector position{0, 0, 0};
    Fvector4 rotation{0, 0, 0, 1};
    Fvector scale{1, 1, 1};

    static Placement of(const Fmatrix& matrix);
    Fvector way(const Fvector& local) const; // a direction, turned but not scaled
    Fvector point(const Fvector& local) const;
    Fvector inner_point(const Fvector& point) const; // back again
    // First the other one, then this.
    Placement of_inner(const Placement& inner) const;
};
} // namespace effects

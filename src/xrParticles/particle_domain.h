// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A region of space (or of velocities, sizes, colours) an action draws from or tests against, as action lists hold it.
#pragma once

#include "particle.h"

namespace particles
{
enum class Shape : u32
{
    Point,
    Line,
    Triangle,
    Plane,
    Box, // along the axes
    Sphere,
    Cylinder,
    Cone,
    Blob, // a normal distribution around a point
    Disc,
    Rectangle,
};

struct Domain
{
    Shape shape;
    Vector p1, p2; // the corners of a box, a centre, the ends of a cylinder; p2 is the normal of what is flat
    Vector u, v; // the edges of a triangle and of a rectangle, the frame across an axis
    float radius1; // the outer radius; the plane's distance of a plane, a triangle and a rectangle
    float radius2; // the inner radius
    float radius1Sqr; // the plane's distance of a disc, the length of u of a triangle and of a rectangle
    float radius2Sqr; // the length of v of a triangle and of a rectangle

    bool contains(const Vector& at, Sequence& random) const;
    Vector generate(Sequence& random) const;

    // The domain moved from the effect's space into the world, as a place or as a direction.
    Domain placed(const Fmatrix& frame) const;
    Domain turned(const Fmatrix& frame) const;
};
static_assert(sizeof(Domain) == 68 && std::is_trivially_copyable_v<Domain>);
} // namespace particles

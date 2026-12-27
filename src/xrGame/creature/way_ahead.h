// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The way a body still has to go and how it goes along it. The movement of a frame and the look ahead of the animation are
// one function, so nobody is told one way and goes another.
#pragma once

#include "xrCore/xrCore.h"

#include <array>

namespace way
{
struct Point
{
    Fvector place{};
    float along{}; // metres from the first point
    // Metres a second from here to the next one. Of the last one: beyond it, where the body does not stop; 0 is not known.
    float most_speed{};
};

// Copied out of the path, for jobs to read: what lies within a second and a half.
struct Ahead
{
    static constexpr u32 most_points = 12;

    std::array<Point, most_points> points{};
    u32 count{};
    bool ends{}; // the body is to stop at the last point

    float length() const { return count ? points[count - 1].along : 0.f; }
};

struct State
{
    float along{}; // metres of the way that are behind
    float speed{};
};

// How fast a speed may rise and fall, metres a second in a second. Zero: at once, as scripts and scenes have it.
struct Pull
{
    float rises{}, falls{};
};

// A speed rises to what the place allows and falls in time for the next slower place and for the end. Where there is no room
// left for that, the body comes too fast into a corner, but it never passes the end. Any split of the time leads to the same.
State advance(const Ahead& ahead, const State& state, const Pull& pull, float seconds);
Fvector place_at(const Ahead& ahead, float along);
// Where the way goes there, on the ground, of length one: zero without a way.
Fvector direction_at(const Ahead& ahead, float along);
} // namespace way

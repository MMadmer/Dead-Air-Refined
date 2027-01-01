// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ways of a vehicle over open ground: arcs of its radius and straight pieces, forwards and backwards. The shortest one
// is among those that are made of five of them at most (Reeds and Shepp, "Optimal paths for a car that goes both forwards
// and backwards", 1990).
#pragma once

#include "Vehicle.h"

#include "xrCore/FixedVector.h"
#include "xrCore/Tuning.h"

#include <algorithm>
#include <array>

namespace Nav
{
struct Turn
{
    float curvature; // to the left, 1/m
    float length; // metres, less than zero backwards
};
using Turns = svector<Turn, 5>;

// Where a piece of an arc leads.
RoadPose follow(const RoadPose& from, const Turn& turn);

struct TurnsTaste
{
    float backwards{}; // what a metre of it is worth
    float change{}; // from forwards to backwards or the other way, in metres

    void Read(const Tuning::Section& in)
    {
        in(backwards, "backwards");
        in(change, "change");
    }
};
float cost_of(const Turns& turns, const TurnsTaste& taste);

// All of them, up to 48; one that is not the shortest may be the one there is room for.
using AllTurns = svector<Turns, 48>;
void turns_between(const RoadPose& from, const RoadPose& to, float radius, AllTurns& turns);
// What the cheapest of them costs.
float cost_between(const RoadPose& from, const RoadPose& to, float radius, const TurnsTaste& taste);
} // namespace Nav

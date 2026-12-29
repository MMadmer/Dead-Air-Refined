// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A ledge that can be climbed onto: a flat top within reach, with a drop before it, room above it and a free way up. It is
// looked for by rays that go down one after another, away from the body. Scripts have the search as `ledge_search`
// (MODDING.md, "First-person animation scenes").
#pragma once

#include "Common/world/BodyFrame.h"

struct LedgeFace
{
    float range{};
    Fvector normal{}; // towards where the ray came from
    bool holds{}; // a body can stand on it
};

// What the rays meet.
class LedgeFaces
{
public:
    virtual bool Meet(const Fvector& from, const Fvector& dir, float range, LedgeFace& face) const = 0;

protected:
    ~LedgeFaces() = default;
};

struct LedgeSearch
{
    // The top is looked for so high above the feet.
    float lowest{1.4f};
    float highest{2.53f};
    // Along the view: who looks steeply reaches less far.
    float depth{1.3f};
    u32 steps{15};
    float headroom{1.7f}; // above the top, and where who looks down looks for it
    float low_room{}; // above the top, for who gets lower on it; none: the headroom
    bool by_gaze{true}; // not higher than he looks
    bool wide{true}; // a top that ends in a step behind its edge is none

    Fvector top{};
    Fvector normal{};
    Fvector wall{}; // the last free point before the wall under the top
    Fvector pass{}; // over the edge: the way up goes through it
    float height{}; // of the top above the feet
    float room{}; // above the top, no more than the headroom
    pcstr miss{""}; // why there is none

    // `feet` is where the body stands, `eye` and `look` are where it looks from and where to.
    bool Find(const BodyFrame& feet, const Fvector& eye, const Fvector& look, const LedgeFaces& faces);
};

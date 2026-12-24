// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SolverBody.h"

namespace Solver
{
// A point where two shapes met in a step, as the game hears of it once the step is over. What moved then is told as it
// was before the two acted on each other.
struct Touch
{
    struct Side
    {
        BodyId body{BodyId::none}; // `none` for the level
        u16 bone{u16(-1)};
        u16 material{};
        Fvector middle{}; // of the shape, in the world
        float energy{}; // the body brings along the normal, J
        float comes{}; // the speed of the point along the normal towards the other shape, m/s
        float impact{}; // the size of that speed by the root of the body's mass
    };
    Side first, second; // the level is the second one
    u32 triangle{u32(-1)}; // of the level, by the number the static collision gives it
    Fvector point;
    Fvector normal; // out of the second shape into the first one
    float depth;
    float energy; // the two lose if they stop along the normal, J
    bool held; // the two push each other apart, and do not pass through
};
} // namespace Solver

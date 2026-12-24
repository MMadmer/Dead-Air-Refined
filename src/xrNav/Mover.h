// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What moves a body to where its path leads it, one for each way of moving. It is told a step at a time and knows
// nothing of how the path was found; what it keeps of the body between the steps is its own.
#pragma once

#include "Path.h"

namespace Nav
{
class Mover
{
public:
    virtual ~Mover() = default;
    // Each answers with the place of the body then.
    virtual Fvector move(const Step& step, const MotionTarget& target, float dt) = 0;
    virtual Fvector stand() = 0;
};
} // namespace Nav

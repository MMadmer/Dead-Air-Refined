// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a path hands to a body: where to go next, in what frame, how fast and by which means. The ground graph, a volume
// for flyers, a surface graph for crawlers and a road for vehicles all speak this, and the body does not know which one.
#pragma once

#include "BodyFrame.h"

struct MotionTarget
{
    Fvector point{};
    Fvector up{0.f, 1.f, 0.f};
    float speed{};
    Locomotion mode{Locomotion::Walk};
    bool last{}; // the end of the path: stop there
};

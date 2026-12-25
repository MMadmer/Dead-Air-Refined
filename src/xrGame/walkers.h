// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <span>
#include "xrEngine/Feel_Touch.h"

// Creatures that move about near the camera, for the loose things on the ground their feet disturb. The speed is that of
// the body's own movement: positions of the others come interpolated and jitter by metres a second while they stand.
struct Walker
{
    Fvector position;
    Fvector velocity;
};

inline constexpr float walkers_reach = 30.f;

// Found once a frame, for the thread of the frame.
std::span<const Walker> walkers_near();

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a creature is to the ways: the space it moves in and what it can do there.
#pragma once

#include "Space.h"

namespace Nav
{
struct Profile
{
    const Space* space{};
    u32 links{}; // the kinds of a level's links it goes by, a bit each
};
} // namespace Nav

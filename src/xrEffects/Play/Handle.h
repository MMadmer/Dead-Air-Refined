// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/xrCore.h"

namespace effects
{
// An effect that plays. It may end by itself: a handle of one that is gone does nothing.
struct Handle
{
    u32 index = ~0u;
    u32 generation = 0;

    explicit operator bool() const { return index != ~0u; }
    bool operator==(const Handle&) const = default;
};
} // namespace effects

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a body is to the snow it goes through, as words of a config:
//
//   <foot radius>, <body radius>, <belly height> [, <reach> [, <pack>]]  |  none
#pragma once

#include <optional>

struct SnowProfile
{
    float foot_r = 0.f;  // m, 0 = no feet stamps
    float body_r = 0.f;  // m, 0 = no body disc
    float belly = 0.f;   // m above the body's position: the lowest point of the trunk
    float sink = 0.f;    // m under the snow surface a foot or the body reaches at most
    float pack = 0.f;    // kg/m3 a planted foot packs loose snow to (its weight over the paw's area)
    bool skip = false;

    // Words without a reach or a pack keep the ones of `base`; nothing when they are none of these.
    static std::optional<SnowProfile> read(pcstr words, const SnowProfile& base);

    static const SnowProfile& usual();
};

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/xrstring.h"

#include <array>

// What the interface tells of the item in the hands.
struct ItemBrief
{
    // Instead of a count: there is none, and it never ends.
    static constexpr int NONE = -2;
    static constexpr int UNLIMITED = -1;

    using Kinds = std::array<int, 3>;

    shared_str icon; // the section whose icon is shown

    int rounds{ NONE }; // in the magazine, or how many such items there are
    int total{ NONE };  // carried for what fires now
    Kinds kinds{ NONE, NONE, NONE }; // carried of the weapon's kinds of ammunition
    int kind{ NONE };   // the one that fires now

    int burst{ NONE }; // the shots of a pull
    bool jammed{};     // the bolt has to be worked first

    int grenades{ NONE }; // carried for the launcher
    bool launcher{};      // the launcher is what fires

    bool operator==(const ItemBrief&) const = default;
};

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrEngine/xr_level_controller.h"

#include <functional>

// What a button or a key does in a window. The window says it once: the gamepad, the keyboard and the strip of hints read
// the same rows.
struct SInputRow
{
    EGameActions action{kNOTBINDED}; // of the interface's context: a button of the gamepad
    EGameActions with{kNOTBINDED};   // the other button of a pair, as the bumpers
    int key{};                       // of the keyboard, a scancode; 0: there the mouse does it
    shared_str words;                // the id of a string; empty: nothing is written about it
    // -1 and 1 for the buttons of a pair, 0 for one alone. None: the window takes the button in its own way.
    std::function<void(int way)> act;
    std::function<bool()> can; // none: always
    bool left{};               // at the left end of the strip, with the pages: filters

    [[nodiscard]] bool Can() const { return !can || can(); }
    [[nodiscard]] bool Is(EGameActions a) const { return a != kNOTBINDED && (a == action || a == with); }
};

// What is written: at most three rows of the window's own and the way back.
struct SHint
{
    int key{}, with{}; // scancodes or buttons of the gamepad
    shared_str words;
    bool left{};
    u8 order{};

    bool operator==(const SHint&) const = default;
};

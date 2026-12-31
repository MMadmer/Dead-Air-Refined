// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

namespace xray::devices
{
// What a device said, and when.
struct Event
{
    enum class Kind : u8
    {
        Key, // `code`: a scancode
        Text, // `code`: a character; `down`: the text goes on with the next one
        Layout, // the keys stand for other letters now
        MouseMove, // `x`, `y`: to the right and down, in counts of the mouse or in pixels
        MouseButton, // `code`: from 1, as the window's library numbers them
        MouseWheel, // `x`, `y`: steps
        PadAttached,
        PadDetached,
        PadButton, // `code`: as the window's library numbers them
        PadTrigger, // pulled or let go; `code`: 0 the left one, 1 the right one; `x`: how deep, 0..1
        PadDepth, // of a trigger that stays pulled, told in the same way
        PadStick, // `code`: 0 the left one, 1 the right one; `x`, `y`: -1..1, as the gamepad says it
        PadFinger, // came down on the touchpad
        PadTouch, // `x`, `y`: how far the finger slid, in widths and heights of the touchpad
        PadTurn, // `x`, `y`: how far the gamepad was turned to the right and down, in radians
        FocusLost, // whatever is held down is nobody's from here on
    };

    u64 time{}; // in nanoseconds, by SDL_GetTicksNS
    u32 device{}; // the number of the gamepad, 0 for the keyboard, the mouse and the window
    Kind kind{};
    bool down{};
    u32 code{};
    float x{}, y{};
};

// What only moves: a part of it that is late or added to another one changes nothing. All the rest are acts.
[[nodiscard]] constexpr bool is_motion(const Event::Kind kind)
{
    switch (kind)
    {
    case Event::Kind::MouseMove:
    case Event::Kind::MouseWheel:
    case Event::Kind::PadDepth:
    case Event::Kind::PadStick:
    case Event::Kind::PadTouch:
    case Event::Kind::PadTurn: return true;
    default: return false;
    }
}
} // namespace xray::devices

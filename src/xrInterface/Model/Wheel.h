// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The wheel of weapons and devices: what lies in its places and what is in the hands. Every place is always the same
// thing, so that the hand learns it.
#pragma once

#include "xrInterface/Model/Items.h"

namespace ui
{
// Clockwise from the top: what fires on the upper half, what helps on the lower.
enum class WheelSlot : u8
{
    Main,
    Second,
    Sidearm,
    Grenade,
    Bolt,
    Detector,
    Pda,
    NightVision,
    Torch,
    Binocular,
    Knife,
    Count
};

struct WheelPlace
{
    WheelSlot slot{};
    std::optional<ItemView> item; // none: the place is empty
    int magazine{};               // 0: it holds no rounds
    int loaded{};
    int left{}; // how many the player has, of what is thrown; 0: it does not count
    bool held{};

    [[nodiscard]] WheelSlot key() const { return slot; }
    bool operator==(const WheelPlace&) const = default;
};

struct Wheel final : Model
{
    // Somebody is there to open it, and his hands are free to choose.
    Field<bool> usable{*this};
    List<WheelPlace> places{*this};

    Command<WheelSlot> take;
    Command<> take_last; // the weapon that was in the hands before this one
};
Wheel& wheel();
} // namespace ui

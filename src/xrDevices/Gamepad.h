// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCommon/xr_string.h"
#include "xrCore/xr_types.h"

// Whose words and signs a gamepad's buttons carry.
enum class GamepadFamily : u8
{
    Xbox,
    PlayStation,
    Nintendo,
};

// What a gamepad may have besides its buttons and sticks.
enum class GamepadPart : u8
{
    Gyro,
    Triggers, // that resist the finger
    Light,
};

// What the motor of a DualSense trigger does with the finger. Zones run from 0 (released) to 9 (pulled home).
struct GamepadTriggerEffect
{
    enum Kind : u8
    {
        Off,
        Resistance, // from `start` on
        Weapon, // a resistance between `start` (2..7) and `end` (up to 8) that gives way, as a trigger breaks
        Vibration, // from `start` on, `frequency` times a second
    };

    Kind kind{ Off };
    u8 start{};
    u8 end{};
    u8 strength{}; // 1..8
    u8 frequency{};

    bool operator==(const GamepadTriggerEffect&) const = default;
};

namespace xray::devices
{
// A gamepad that is attached, as it was when it came.
struct PadInfo
{
    u32 id{};
    xr_string name; // as the gamepad calls itself
    pcstr model{ "" }; // as the window's library calls its kind
    GamepadFamily family{};
    bool gyro{}, triggers{}, light{};

    [[nodiscard]] bool has(const GamepadPart part) const
    {
        switch (part)
        {
        case GamepadPart::Gyro: return gyro;
        case GamepadPart::Triggers: return triggers;
        case GamepadPart::Light: return light;
        }
        return false;
    }
};
} // namespace xray::devices

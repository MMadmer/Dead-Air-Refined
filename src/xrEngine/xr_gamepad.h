// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/_flags.h"

struct ControllerAxisState;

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

extern u32 psGamepadGlyphs; // 0 as the gamepad itself says, then GamepadFamily + 1
extern u32 psGamepadGyro;
extern float psGamepadVibration;
extern float psGamepadLookX; // degrees a second at full deflection
extern float psGamepadLookY;
extern float psGamepadAimLook; // of these, while aiming
extern float psGamepadLookCurve;
extern float psGamepadGyroSens; // degrees of the view for a degree of the gamepad
extern Flags32 psGamepadFlags;

enum EGamepadFlags
{
    GamepadInvertX = 1 << 0,
    GamepadInvertY = 1 << 1,
    GamepadTriggerEffects = 1 << 2,
    GamepadLight = 1 << 3,
};

enum EGamepadGyro
{
    GyroOff,
    GyroAiming,
    GyroAlways,
};

// The look stick as a turn of the view: a curve that is fine near the middle, and a rise of the turn's speed while
// the stick is held at its edge, which aiming does without.
class CGamepadLook
{
    float m_at_edge{}; // seconds

public:
    // Radians for this frame, right and down. `zoom` is the share of the full field of view in sight.
    Fvector2 Turn(const ControllerAxisState& stick, bool aiming, float zoom);
    void Reset() { m_at_edge = 0.f; }
};

// The gamepad's own turn as a turn of the view, right and down, in radians.
Fvector2 GamepadGyroTurn(const Fvector& change, float zoom);


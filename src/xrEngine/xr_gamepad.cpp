// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The gamepad's own side of the input: its kind, what is wanted of its motors and its light, the look stick.
// Its buttons, sticks and sensors are heard in xr_input.cpp.

#include "stdafx.h"

#include "xr_input.h"

u32 psGamepadGlyphs = 0;
u32 psGamepadGyro = GyroOff;
float psGamepadVibration = 1.f;
float psGamepadLookX = 190.f;
float psGamepadLookY = 120.f;
float psGamepadAimLook = 0.6f;
float psGamepadLookCurve = 1.7f;
float psGamepadGyroSens = 1.5f;
Flags32 psGamepadFlags = { GamepadTriggerEffects | GamepadLight };

Fvector2 CGamepadLook::Turn(const ControllerAxisState& stick, bool aiming, float zoom, float seconds)
{
    constexpr float Edge = 0.95f;
    constexpr float BoostDelay = 0.12f, BoostRise = 0.4f, Boost = 0.8f;

    if (stick.magnitude <= EPS)
    {
        Reset();
        return {};
    }

    m_at_edge = stick.magnitude > Edge && !aiming ? m_at_edge + seconds : 0.f;
    const float rise = clampr((m_at_edge - BoostDelay) / BoostRise, 0.f, 1.f);
    const float boost = 1.f + Boost * rise * rise * (3.f - 2.f * rise);

    const float speed = std::pow(stick.magnitude, psGamepadLookCurve - 1.f) * deg2rad(1.f) * seconds * zoom *
        (aiming ? psGamepadAimLook : 1.f);
    return { stick.x * speed * psGamepadLookX * boost * (psGamepadFlags.test(GamepadInvertX) ? -1.f : 1.f),
        stick.y * speed * psGamepadLookY * (psGamepadFlags.test(GamepadInvertY) ? -1.f : 1.f) };
}

Fvector2 GamepadGyroTurn(const Fvector& change, float zoom)
{
    return { change.x * psGamepadGyroSens * zoom, change.y * psGamepadGyroSens * zoom };
}

GamepadFamily CInput::GetGamepadFamily() const
{
    if (psGamepadGlyphs)
        return static_cast<GamepadFamily>(psGamepadGlyphs - 1);
    const Pad* const pad = ActivePad();
    return pad ? pad->info.family : pads.empty() ? GamepadFamily::Xbox : pads.front().info.family;
}

bool CInput::GamepadHas(GamepadPart part) const
{
    const Pad* const pad = ActivePad();
    return pad && pad->info.has(part);
}

void CInput::Feedback(FeedbackType type, float s1, float s2, float duration)
{
    if (!ActivePad() || currentInputType != Controller)
        return;

    s1 = clampr(s1 * psGamepadVibration, 0.f, 1.f);
    s2 = clampr(s2 * psGamepadVibration, 0.f, 1.f);
    switch (type)
    {
    case FeedbackController:
        if (fis_zero(s1) && fis_zero(s2))
            devices.output().hold_still();
        else
            devices.output().shake(s1, s2, duration);
        break;

    case FeedbackTriggers: devices.output().shake_triggers(s1, s2, duration); break;
    default: NODEFAULT;
    }
}

void CInput::SetTriggerEffects(GamepadTriggerEffect left, GamepadTriggerEffect right)
{
    if (!GamepadHas(GamepadPart::Triggers))
        return;
    if (!psGamepadFlags.test(GamepadTriggerEffects) || currentInputType != Controller)
        left = right = {};
    devices.output().resist(left, right);
}

void CInput::SetGamepadLight(u32 color)
{
    if (currentInputType == Controller && psGamepadFlags.test(GamepadLight) && GamepadHas(GamepadPart::Light))
        devices.output().shine(color);
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The gamepad's own side of the input: its kind, vibration, the DualSense triggers and light, the look stick.
// Buttons, sticks and sensors are read in xr_input.cpp.

#include "stdafx.h"

#include "xr_input.h"
#include "device.h"

u32 psGamepadGlyphs = 0;
u32 psGamepadGyro = GyroOff;
float psGamepadVibration = 1.f;
float psGamepadLookX = 190.f;
float psGamepadLookY = 120.f;
float psGamepadAimLook = 0.6f;
float psGamepadLookCurve = 1.7f;
float psGamepadGyroSens = 1.5f;
Flags32 psGamepadFlags = { GamepadTriggerEffects | GamepadLight };

Fvector2 CGamepadLook::Turn(const ControllerAxisState& stick, bool aiming, float zoom)
{
    constexpr float Edge = 0.95f;
    constexpr float BoostDelay = 0.12f, BoostRise = 0.4f, Boost = 0.8f;

    if (stick.magnitude <= EPS)
    {
        Reset();
        return {};
    }

    const float dt = Device.fTimeDeltaReal;
    m_at_edge = stick.magnitude > Edge && !aiming ? m_at_edge + dt : 0.f;
    const float rise = clampr((m_at_edge - BoostDelay) / BoostRise, 0.f, 1.f);
    const float boost = 1.f + Boost * rise * rise * (3.f - 2.f * rise);

    const float speed = std::pow(stick.magnitude, psGamepadLookCurve - 1.f) * deg2rad(1.f) * dt * zoom *
        (aiming ? psGamepadAimLook : 1.f);
    return { stick.x * speed * psGamepadLookX * boost * (psGamepadFlags.test(GamepadInvertX) ? -1.f : 1.f),
        stick.y * speed * psGamepadLookY * (psGamepadFlags.test(GamepadInvertY) ? -1.f : 1.f) };
}

Fvector2 GamepadGyroTurn(const Fvector& change, float zoom)
{
    return { change.x * psGamepadGyroSens * zoom, change.y * psGamepadGyroSens * zoom };
}

SDL_Gamepad* CInput::ActiveGamepad() const
{
    return controllerState.id ? SDL_GetGamepadFromID(controllerState.id) : nullptr;
}

GamepadFamily CInput::GetGamepadFamily() const
{
    if (psGamepadGlyphs)
        return static_cast<GamepadFamily>(psGamepadGlyphs - 1);

    SDL_Gamepad* pad = ActiveGamepad();
    if (!pad && !controllers.empty())
        pad = controllers.front();

    switch (pad ? SDL_GetGamepadType(pad) : SDL_GAMEPAD_TYPE_UNKNOWN)
    {
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5: return GamepadFamily::PlayStation;

    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
    case SDL_GAMEPAD_TYPE_GAMECUBE: return GamepadFamily::Nintendo;

    default: return GamepadFamily::Xbox;
    }
}

void CInput::Feedback(FeedbackType type, float s1, float s2, float duration)
{
    const auto pad = ActiveGamepad();
    if (!pad || currentInputType != Controller)
        return;

    s1 = clampr(s1 * psGamepadVibration, 0.f, 1.f);
    s2 = clampr(s2 * psGamepadVibration, 0.f, 1.f);
    const u32 duration_ms = duration < 0.f ? 0 : iFloor(duration * 1000.f);

    switch (type)
    {
    case FeedbackController:
        if (fis_zero(s1) && fis_zero(s2))
            rumbles.clear();
        else if (duration_ms)
            rumbles.push_back({ s1, s2, Device.dwTimeContinual + duration_ms });
        break;

    case FeedbackTriggers:
        SDL_RumbleGamepadTriggers(pad, u16(s1 * type_max<u16>), u16(s2 * type_max<u16>), duration_ms);
        break;

    default: NODEFAULT;
    }
}

// Vibrations that overlap are felt together, the stronger of them on each motor.
void CInput::UpdateRumble()
{
    const auto pad = ActiveGamepad();
    const u32 now = Device.dwTimeContinual;
    std::erase_if(rumbles, [now](const Rumble& it) { return it.until <= now; });

    float low = 0.f, high = 0.f;
    for (const Rumble& it : rumbles)
    {
        low = std::max(low, it.low);
        high = std::max(high, it.high);
    }

    // SDL ends a vibration by itself, so one that goes on is asked for again before it does.
    constexpr u32 Length = 400, Renewal = 200;
    const bool same = fsimilar(low, rumbleLow) && fsimilar(high, rumbleHigh);
    if (!pad || (same && ((fis_zero(low) && fis_zero(high)) || now < rumbleSent + Renewal)))
        return;

    rumbleLow = low;
    rumbleHigh = high;
    rumbleSent = now;
    SDL_RumbleGamepad(pad, u16(low * type_max<u16>), u16(high * type_max<u16>), Length);
}

namespace
{
// The output report of a DualSense from its first enable byte on, as SDL takes it.
struct DualSenseEffects
{
    u8 enable_1, enable_2;
    u8 rumble_right, rumble_left;
    u8 volumes[3], audio, microphone_light, mute;
    u8 trigger_right[11], trigger_left[11];
    u8 unknown_1[6];
    u8 led_flags, unknown_2[2], led_animation, led_brightness, player_lights;
    u8 red, green, blue;
};
static_assert(sizeof(DualSenseEffects) == 47);

void Encode(const GamepadTriggerEffect& effect, u8 (&out)[11])
{
    const u32 strength = clampr<u32>(effect.strength, 1, 8) - 1;

    u32 zones = 0, strengths = 0;
    for (u32 zone = effect.start; zone < 10; ++zone)
    {
        zones |= 1u << zone;
        strengths |= strength << (3 * zone);
    }

    switch (effect.kind)
    {
    case GamepadTriggerEffect::Off: out[0] = 0x05; break;

    case GamepadTriggerEffect::Weapon:
        zones = (1u << effect.start) | (1u << effect.end);
        out[0] = 0x25;
        out[1] = u8(zones);
        out[2] = u8(zones >> 8);
        out[3] = u8(strength);
        break;

    case GamepadTriggerEffect::Resistance:
    case GamepadTriggerEffect::Vibration:
        out[0] = effect.kind == GamepadTriggerEffect::Resistance ? 0x21 : 0x26;
        out[1] = u8(zones);
        out[2] = u8(zones >> 8);
        std::memcpy(&out[3], &strengths, sizeof(strengths));
        if (effect.kind == GamepadTriggerEffect::Vibration)
            out[9] = effect.frequency;
        break;
    }
}
} // namespace

bool CInput::GamepadHas(GamepadPart part) const
{
    const auto pad = ActiveGamepad();
    if (!pad)
        return false;
    switch (part)
    {
    case GamepadPart::Gyro: return SDL_GamepadHasSensor(pad, SDL_SENSOR_GYRO);
    case GamepadPart::Triggers: return SDL_GetGamepadType(pad) == SDL_GAMEPAD_TYPE_PS5;
    case GamepadPart::Light:
        return SDL_GetBooleanProperty(SDL_GetGamepadProperties(pad), SDL_PROP_GAMEPAD_CAP_RGB_LED_BOOLEAN, false);
    }
    return false;
}

void CInput::SetTriggerEffects(GamepadTriggerEffect left, GamepadTriggerEffect right)
{
    if (!psGamepadFlags.test(GamepadTriggerEffects) || currentInputType != Controller)
        left = right = {};

    const auto pad = ActiveGamepad();
    if (!pad || SDL_GetGamepadType(pad) != SDL_GAMEPAD_TYPE_PS5)
        return;
    if (effectsPad == controllerState.id && left == triggerEffects[0] && right == triggerEffects[1])
        return;

    effectsPad = controllerState.id;
    triggerEffects[0] = left;
    triggerEffects[1] = right;

    DualSenseEffects effects{};
    effects.enable_1 = 0x04 | 0x08; // the right trigger and the left one, nothing else
    Encode(right, effects.trigger_right);
    Encode(left, effects.trigger_left);
    SDL_SendGamepadEffect(pad, &effects, sizeof(effects));
}

void CInput::SetGamepadLight(u32 color)
{
    const auto pad = ActiveGamepad();
    if (!pad || currentInputType != Controller || !psGamepadFlags.test(GamepadLight))
        return;
    if (lightPad == controllerState.id && light == color)
        return;

    lightPad = controllerState.id;
    light = color;
    SDL_SetGamepadLED(pad, u8(color_get_R(color)), u8(color_get_G(color)), u8(color_get_B(color)));
}

// Leaves the gamepad as the system had it.
void CInput::ReleaseGamepad(SDL_Gamepad* pad)
{
    rumbles.clear();
    rumbleLow = rumbleHigh = 0.f;
    SDL_RumbleGamepad(pad, 0, 0, 0);

    if (effectsPad == SDL_GetGamepadID(pad))
    {
        DualSenseEffects effects{};
        effects.enable_1 = 0x04 | 0x08;
        Encode({}, effects.trigger_right);
        Encode({}, effects.trigger_left);
        SDL_SendGamepadEffect(pad, &effects, sizeof(effects));
        triggerEffects[0] = triggerEffects[1] = {};
        effectsPad = 0;
    }
}

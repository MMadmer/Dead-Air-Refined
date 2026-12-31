// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "GamepadOutput.h"

#include "xrCore/_color.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstring>

namespace xray::devices
{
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

void encode(const GamepadTriggerEffect& effect, u8 (&out)[11])
{
    const u32 strength = std::clamp<u32>(effect.strength, 1, 8) - 1;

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

u16 motor(const float share) { return u16(std::clamp(share, 0.f, 1.f) * 65535.f); }

void tell(const PadWishes::Orders& orders)
{
    // It stays open until all of it is told. One that has gone meanwhile is told nothing.
    SDL_LockJoysticks();
    if (SDL_Gamepad* const pad = SDL_GetGamepadFromID(orders.pad))
    {
        if (orders.body)
            SDL_RumbleGamepad(pad, motor(orders.body->first), motor(orders.body->second), orders.body->milliseconds);
        if (orders.triggers)
            SDL_RumbleGamepadTriggers(pad, motor(orders.triggers->first), motor(orders.triggers->second), orders.triggers->milliseconds);
        if (orders.effects)
        {
            DualSenseEffects effects{};
            effects.enable_1 = 0x04 | 0x08; // the right trigger and the left one, nothing else
            encode((*orders.effects)[0], effects.trigger_left);
            encode((*orders.effects)[1], effects.trigger_right);
            SDL_SendGamepadEffect(pad, &effects, sizeof(effects));
        }
        if (orders.light)
            SDL_SetGamepadLED(pad, u8(color_get_R(*orders.light)), u8(color_get_G(*orders.light)), u8(color_get_B(*orders.light)));
        if (orders.player)
            SDL_SetGamepadPlayerIndex(pad, int(*orders.player));
    }
    SDL_UnlockJoysticks();
}
} // namespace

void GamepadOutput::start()
{
    m_thread = Threading::OwnThread("Gamepad output", [this](const std::stop_token& stop) { run(stop); });
}

void GamepadOutput::stop() { m_thread = {}; }

void GamepadOutput::run(const std::stop_token& stop)
{
    const std::stop_callback wake(stop, [this] { m_notice.raise(); });
    while (!stop.stop_requested())
    {
        const u64 now = SDL_GetTicksNS();
        if (const PadWishes::Orders orders = m_wishes.take(now))
            tell(orders);
        else
            m_notice.wait(orders.again == ~0ull ? Platform::kForever : u32((orders.again - now) / 1'000'000) + 1);
    }

    m_wishes.use(0);
    while (const PadWishes::Orders last = m_wishes.take(SDL_GetTicksNS()))
        tell(last);
}

void GamepadOutput::use(const u32 pad)
{
    m_wishes.use(pad);
    m_notice.raise();
}

void GamepadOutput::rest()
{
    m_wishes.rest();
    m_notice.raise();
}

void GamepadOutput::shake(const float heavy, const float light, const float seconds)
{
    m_wishes.shake(heavy, light, SDL_GetTicksNS(), seconds);
    m_notice.raise();
}

void GamepadOutput::hold_still()
{
    m_wishes.hold_still();
    m_notice.raise();
}

void GamepadOutput::shake_triggers(const float left, const float right, const float seconds)
{
    m_wishes.shake_triggers(left, right, seconds);
    m_notice.raise();
}

void GamepadOutput::resist(const GamepadTriggerEffect& left, const GamepadTriggerEffect& right)
{
    if (m_wishes.resist({ left, right }))
        m_notice.raise();
}

void GamepadOutput::shine(const u32 color)
{
    if (m_wishes.shine(color))
        m_notice.raise();
}
} // namespace xray::devices

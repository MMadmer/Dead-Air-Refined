// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Gamepad.h"

#include "xrCommon/xr_vector.h"
#include "xrCore/Threading/Lock.hpp"

#include <array>
#include <optional>

namespace xray::devices
{
// What the game wants of the gamepad that is played with. Of every kind the latest wish alone is kept, and what the gamepad
// does already is not told again. The game writes here and goes on; whoever tells the gamepad asks what there is to tell.
// Of what the game says every frame, true: it is something new.
class PadWishes final : Noncopyable
{
public:
    using Effects = std::array<GamepadTriggerEffect, 2>; // of the left trigger and of the right one

    // Motors, from 0 to 1: of the body the heavy one and the light one, of the triggers the left one and the right one.
    struct Shake
    {
        float first, second;
        u32 milliseconds;

        bool operator==(const Shake&) const = default;
    };

    struct Orders
    {
        u32 pad{};
        std::optional<Shake> body, triggers;
        std::optional<Effects> effects;
        std::optional<u32> light;
        std::optional<u32> player;
        u64 again{ ~0ull }; // when there will be more without a new wish

        explicit operator bool() const { return body || triggers || effects || light || player; }
    };

    // From here on they are of this gamepad, 0: of none. The one before it is left at rest.
    void use(u32 pad);
    // Neither shakes nor resists the finger. The light stays.
    void rest();

    // Vibrations that overlap are felt together, the stronger of them on each motor.
    void shake(float heavy, float light, u64 now, float seconds);
    void hold_still();
    void shake_triggers(float left, float right, float seconds);
    [[nodiscard]] bool resist(const Effects& effects);
    [[nodiscard]] bool shine(u32 color);

    // All there is to tell at the moment, which is then told: of one gamepad at a time.
    [[nodiscard]] Orders take(u64 now);

private:
    struct Rumble
    {
        float heavy, light;
        u64 until;
    };

    // What a gamepad has been told and goes on doing.
    struct Told
    {
        float heavy{}, light{};
        u64 shaken{};
        Effects effects{};
        std::optional<u32> color;
        bool player{};

        [[nodiscard]] bool rests() const { return heavy <= 0.f && light <= 0.f && effects == Effects{}; }
    };

    Lock m_lock;
    u32 m_pad{};
    xr_vector<Rumble> m_rumbles;
    std::optional<Shake> m_triggers;
    Effects m_effects{};
    std::optional<u32> m_color;
    Told m_told;
    xr_vector<std::pair<u32, Told>> m_left; // and not yet at rest

    [[nodiscard]] static Orders to_rest(u32 pad, const Told& told);
};
} // namespace xray::devices

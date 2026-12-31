// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "Gamepads.h"

#include "EventQueue.h"

#include "xrCore/Cpu.h"
#include "xrCore/Threading/ScopeLock.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <span>

namespace xray::devices
{
namespace
{
constexpr u64 READING = 1'000'000; // nanoseconds between two readings
constexpr u32 RESTING = 100; // milliseconds between two while nobody is heard
constexpr u64 MEASURE = 500'000'000;

GamepadFamily family_of(const SDL_GamepadType type)
{
    switch (type)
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

PadInfo describe(SDL_Gamepad* pad)
{
    const SDL_GamepadType type = SDL_GetGamepadType(pad);
    pcstr const name = SDL_GetGamepadName(pad);
    pcstr const model = SDL_GetGamepadStringForType(type);
    return {
        .id = SDL_GetGamepadID(pad),
        .name = name ? name : "",
        .model = model ? model : "gamepad",
        .family = family_of(type),
        .gyro = SDL_GamepadHasSensor(pad, SDL_SENSOR_GYRO),
        .triggers = type == SDL_GAMEPAD_TYPE_PS5,
        .light = SDL_GetBooleanProperty(SDL_GetGamepadProperties(pad), SDL_PROP_GAMEPAD_CAP_RGB_LED_BOOLEAN, false),
    };
}
} // namespace

void Gamepads::start()
{
    // The window's thread reads them no more.
    SDL_SetHint(SDL_HINT_AUTO_UPDATE_JOYSTICKS, "0");
    m_thread = Threading::OwnThread("Gamepads", [this](const std::stop_token& stop) { run(stop); });
}

void Gamepads::stop() { m_thread = {}; }

void Gamepads::look_again()
{
    m_changed = true;
    m_notice.raise();
}

void Gamepads::set_focused(const bool focused)
{
    if (m_focused.exchange(focused) != focused)
        m_notice.raise();
}

bool Gamepads::heard() const { return m_focused || SDL_GetHintBoolean(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, false); }

std::optional<PadInfo> Gamepads::info(const u32 pad) const
{
    ScopeLock lock(&m_lock);
    const auto found = std::ranges::find(m_known, pad, &PadInfo::id);
    return found == m_known.end() ? std::nullopt : std::optional{ *found };
}

xr_vector<PadInfo> Gamepads::list() const
{
    ScopeLock lock(&m_lock);
    return m_known;
}

void Gamepads::run(const std::stop_token& stop)
{
    CPU::InitializeThread();
    const std::stop_callback wake(stop, [this] { m_notice.raise(); });
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD))
    {
        Msg("! The gamepads cannot be read: %s", SDL_GetError());
        return;
    }
    Platform::set_thread_priority(Platform::ThreadPriority::highest);

    read(stop);

    for (SDL_Gamepad* pad : m_open)
        close(pad);
    m_open.clear();
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
}

void Gamepads::read(const std::stop_token& stop)
{
    u64 next = SDL_GetTicksNS(), measured = next;
    u32 readings = 0;
    while (!stop.stop_requested())
    {
        if (m_changed.exchange(false))
            look();
        SDL_UpdateGamepads();
        // The library makes the events of a gamepad out of those of a joystick, which it keeps for whoever would read them.
        if (m_unread.exchange(false))
            SDL_FlushEvents(SDL_EVENT_JOYSTICK_AXIS_MOTION, SDL_EVENT_JOYSTICK_UPDATE_COMPLETE);
        feel();

        const u64 now = SDL_GetTicksNS();
        ++readings;
        if (now - measured >= MEASURE)
        {
            m_rate = float(double(readings) * 1e9 / double(now - measured));
            measured = now;
            readings = 0;
        }

        next += READING;
        if (m_open.empty() || !heard())
            m_notice.wait(RESTING);
        else if (next > now)
            Platform::sleep_finely(std::chrono::nanoseconds(next - now));
        else
            next = now;
    }
}

// Opens the ones that have come and closes the ones that are gone.
void Gamepads::look()
{
    std::erase_if(m_open, [this](SDL_Gamepad* pad)
    {
        if (SDL_GamepadConnected(pad))
            return false;
        close(pad);
        return true;
    });

    int count = 0;
    SDL_JoystickID* const ids = SDL_GetGamepads(&count);
    for (const SDL_JoystickID id : std::span(ids, size_t(count)))
    {
        if (SDL_GetGamepadFromID(id))
            continue;
        SDL_Gamepad* const pad = SDL_OpenGamepad(id);
        if (!pad)
        {
            Msg("! A gamepad cannot be opened: %s", SDL_GetError());
            continue;
        }
        m_open.push_back(pad);
        PadInfo info = describe(pad);
        // Without the name, which may hold its owner's: the log goes into reports.
        Msg("* A gamepad is attached: %s", info.model);
        {
            ScopeLock lock(&m_lock);
            m_known.push_back(std::move(info));
        }
        m_queue.put({ .time = SDL_GetTicksNS(), .device = id, .kind = Event::Kind::PadAttached });
    }
    SDL_free(ids);
}

void Gamepads::close(SDL_Gamepad* pad)
{
    const u32 id = SDL_GetGamepadID(pad);
    SDL_CloseGamepad(pad);
    {
        ScopeLock lock(&m_lock);
        std::erase_if(m_known, [id](const PadInfo& info) { return info.id == id; });
    }
    m_queue.put({ .time = SDL_GetTicksNS(), .device = id, .kind = Event::Kind::PadDetached });
}

void Gamepads::feel()
{
    const u32 wanted = m_turned;
    if (wanted == m_felt)
        return;
    for (const u32 id : { m_felt, wanted })
    {
        if (SDL_Gamepad* const pad = id ? SDL_GetGamepadFromID(id) : nullptr)
            SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_GYRO, id == wanted);
    }
    m_felt = wanted;
}
} // namespace xray::devices

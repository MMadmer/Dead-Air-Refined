// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "EventQueue.h"
#include "GamepadOutput.h"
#include "Gamepads.h"
#include "KeyTimes.h"
#include "Motion.h"

#include <array>

union SDL_Event;

namespace xray::devices
{
// The keyboard, the mouse and the gamepads on their way to the game (docs/dead-air/DEVICES.md). What the window's library says
// of them goes from the thread it is said on right into the queue, the rest of its events stay with it.
class Input final : Noncopyable
{
public:
    ~Input() { stop(); }

    // `window`: the number the library has for the window of the game.
    void start(u32 window, bool gamepads);
    void stop();

    // From any thread, as if a device had said it.
    void put(const Event& event) { m_queue.put(event); }
    // What has come since the last time; the events that already lie there keep their places in the order of time.
    void take(xr_vector<Event>& events) { m_queue.take(events); }

    [[nodiscard]] Gamepads& gamepads() { return m_gamepads; }
    [[nodiscard]] const Gamepads& gamepads() const { return m_gamepads; }
    [[nodiscard]] GamepadOutput& output() { return m_output; }

private:
    // A gamepad as its last events have it.
    struct Pad
    {
        u32 id{};
        std::array<Fvector2, 2> sticks{};
        std::array<bool, 2> pulled{};
        GyroPath gyro;
        Fvector2 finger{};
        bool touched{};
    };

    EventQueue m_queue;
    Gamepads m_gamepads{ m_queue };
    GamepadOutput m_output;
    KeyTimes m_key_times;
    Threading::OwnThread m_key_listener;
    bool m_started{};

    // Of the filter, which the library runs one event at a time.
    u32 m_window{};
    xr_vector<Pad> m_pads;
    std::array<u64, 3> m_last{};

    static bool filter(void* self, SDL_Event* event);
    [[nodiscard]] bool stays(const SDL_Event& event);
    void tell(Event event);
    void tell_text(u64 time, pcstr text);
    void tell_axis(Event event, u32 axis, float value);
    Pad& pad_of(u32 id);
};
} // namespace xray::devices

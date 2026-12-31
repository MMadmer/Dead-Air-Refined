// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Gamepad.h"

#include "xrCommon/xr_vector.h"
#include "xrCore/Threading/Lock.hpp"
#include "xrCore/Threading/OwnThread.h"

#include <atomic>
#include <optional>

struct SDL_Gamepad;

namespace xray::devices
{
class EventQueue;

// Reads the gamepads on a thread of its own, a thousand times a second while one is played with, and opens and closes them as
// they come and go. The window's library has them from this thread alone: what looks for a new one may take its time.
class Gamepads final : Noncopyable
{
public:
    explicit Gamepads(EventQueue& queue) : m_queue(queue) {}
    ~Gamepads() { stop(); }

    void start();
    void stop();

    // From any thread: one has come or gone; the library has kept an event of its own for nobody.
    void look_again();
    void clear_up() { m_unread = true; }
    // A window of the program has the focus, or none has: then the library hears no gamepad, unless a test told it to.
    void set_focused(bool focused);
    [[nodiscard]] bool heard() const;

    // The gyroscope of that gamepad alone works, 0: none.
    void feel_turns(u32 pad) { m_turned = pad; }

    [[nodiscard]] std::optional<PadInfo> info(u32 pad) const;
    [[nodiscard]] xr_vector<PadInfo> list() const;
    // Times a second, by the last half of it.
    [[nodiscard]] float rate() const { return m_rate; }

private:
    EventQueue& m_queue;
    Platform::Signal m_notice;
    std::atomic_bool m_changed{ true }, m_unread{}, m_focused{ true };
    std::atomic<u32> m_turned{};
    std::atomic<float> m_rate{};

    mutable Lock m_lock;
    xr_vector<PadInfo> m_known;

    // Of the thread.
    xr_vector<SDL_Gamepad*> m_open;
    u32 m_felt{}; // m_turned as it has been carried out

    Threading::OwnThread m_thread; // the last: it uses all of the above

    void run(const std::stop_token& stop);
    void read(const std::stop_token& stop);
    void look();
    void close(SDL_Gamepad* pad);
    void feel();
};
} // namespace xray::devices

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "PadWishes.h"

#include "xrCore/Threading/OwnThread.h"

namespace xray::devices
{
// Tells the gamepad what the game wants of it, on a thread of its own: over the air an answer may take many frames. At the end
// the gamepad is left at rest.
class GamepadOutput final : Noncopyable
{
public:
    ~GamepadOutput() { stop(); }

    void start();
    void stop();

    void use(u32 pad);
    void rest();
    void shake(float heavy, float light, float seconds);
    void hold_still();
    void shake_triggers(float left, float right, float seconds);
    void resist(const GamepadTriggerEffect& left, const GamepadTriggerEffect& right);
    void shine(u32 color);

private:
    PadWishes m_wishes;
    Platform::Signal m_notice;
    Threading::OwnThread m_thread;

    void run(const std::stop_token& stop);
};
} // namespace xray::devices

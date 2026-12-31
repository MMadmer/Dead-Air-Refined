// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCommon/xr_vector.h"
#include "xrCore/Threading/Lock.hpp"

namespace xray::devices
{
// When a key really went down or up. What is pressed is told by the window's own messages alone: they come after the layout, the
// input method and the programs that give keys another meaning. Their clock, though, goes in steps of fifteen milliseconds,
// so whoever listens to the keyboard itself notes the time here.
class KeyTimes final : Noncopyable
{
public:
    void note(u16 key, bool down, u64 time);
    // Of a message of the window: `told` is its own time, which stands where nothing was noted.
    [[nodiscard]] u64 of(u16 key, bool down, u64 told);

private:
    struct Note
    {
        u64 time;
        u16 key;
        bool down;
    };

    Lock m_lock;
    xr_vector<Note> m_notes; // the oldest first
};
} // namespace xray::devices

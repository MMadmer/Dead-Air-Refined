// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the thread that makes the frames waits for anyway: the card and the limit of frames. Work that is due but in no
// hurry is done at the end of a frame in place of a part of that wait, and no frame comes later for it.
#pragma once

#include "xrCore/xrCore.h"

#include <algorithm>

namespace xray::frame
{
class SpareTime
{
    s64 m_waited{}; // nanoseconds, since the end of the last frame
    s64 m_used{};
    s64 m_before{};
    s64 m_left{};

public:
    void waited(s64 nanoseconds) { m_waited += nanoseconds; }

    // Of the frame that is over but for this work. What was done in place of waiting was time to spare as well. One long
    // wait tells nothing of the next frame, so the shorter of two counts, and half of it stays a wait.
    void frame_ends()
    {
        const s64 idle = m_waited + m_used;
        m_left = std::min(idle, m_before) / 2;
        m_before = idle;
        m_waited = m_used = 0;
    }

    u32 microseconds() const { return u32(std::clamp<s64>(m_left / 1000, 0, 1'000'000)); }

    void use(u32 microseconds)
    {
        m_used += s64(microseconds) * 1000;
        m_left -= s64(microseconds) * 1000;
    }
};
} // namespace xray::frame

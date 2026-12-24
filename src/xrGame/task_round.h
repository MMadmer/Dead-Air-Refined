// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/xr_types.h"

#include <algorithm>

// Asks a list of questions again and again, in its order and a part of it a frame: as many as fit the time a frame has
// for them, but never so few that a question waits longer than LongestMs for its turn. A list that fits is asked whole
// in every frame.
class TaskRound
{
public:
    static constexpr u32 LongestMs = 100;
    static constexpr s64 BudgetUs = 100;

    void BeginFrame(size_t questions, u32 frame_ms)
    {
        m_least = std::max<size_t>(1, (questions * frame_ms + LongestMs - 1) / LongestMs);
        m_asked = 0;
        m_spent = false;
        if (m_next >= questions)
            m_next = 0;
    }

    // Whether the question at `place` has its turn in this frame. Asked for every place in order; `spent_us()` is the
    // time the frame has used up.
    template <typename Spent>
    [[nodiscard]] bool Takes(const size_t place, Spent&& spent_us)
    {
        if (m_spent || place < m_next)
            return false;
        if (m_asked >= m_least && spent_us() > BudgetUs)
        {
            m_next = place;
            m_spent = true;
            return false;
        }
        ++m_asked;
        return true;
    }

    void EndFrame()
    {
        if (!m_spent)
            m_next = 0;
    }

    // The question the next frame begins with. A list that changed says where it is now.
    [[nodiscard]] size_t Next() const { return m_next; }
    void GoOnAt(const size_t place) { m_next = place; }

private:
    size_t m_next{};
    size_t m_least{};
    size_t m_asked{};
    bool m_spent{};
};

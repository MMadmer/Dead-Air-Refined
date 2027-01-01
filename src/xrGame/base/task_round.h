// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

#include <algorithm>

// configs\engine\quests.ltx.
struct TaskRoundRules
{
    u32 longest_wait; // milliseconds
    s64 budget; // microseconds

    void Read(const Tuning::Section& in)
    {
        in(longest_wait, "longest_wait", 1);
        in(budget, "budget", 1);
    }
};
inline const Tuning::Table<TaskRoundRules> g_task_round{"engine_quest_checks"};

// Asks a list of questions again and again, in its order and a part of it a frame: as many as fit the time a frame has
// for them, but never so few that a question waits longer than it may for its turn, or than a frame that is longer
// itself; the frames ahead are taken to be as long as this one. A list that fits is asked whole in every frame.
class TaskRound
{
public:
    void BeginFrame(size_t questions, u32 frame_ms)
    {
        const size_t frames = std::max(1u, g_task_round->longest_wait / std::max(1u, frame_ms));
        m_least = std::max<size_t>(1, (questions + frames - 1) / frames);
        m_asked = 0;
        m_spent = false;
        if (m_next >= questions)
            m_next = 0;
        // A round that ends in this frame before the least is asked goes on with the next one.
        const size_t end = m_next + m_least;
        m_of_next = end > questions ? std::min(end - questions, m_next) : 0;
    }

    // Whether the question at `place` has its turn in this frame. Asked for every place in order; `spent_us()` is the
    // time the frame has used up.
    template <typename Spent>
    [[nodiscard]] bool Takes(const size_t place, Spent&& spent_us)
    {
        if (place < m_of_next)
        {
            ++m_asked;
            return true;
        }
        if (m_spent || place < m_next)
            return false;
        if (m_asked >= m_least && spent_us() > g_task_round->budget)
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
            m_next = m_of_next;
    }

    // The question the next frame begins with. A list that changed says where it is now.
    [[nodiscard]] size_t Next() const { return m_next; }
    void GoOnAt(const size_t place) { m_next = place; }

private:
    size_t m_next{};
    size_t m_of_next{}; // so many from the beginning of the list have their turn as well
    size_t m_least{};
    size_t m_asked{};
    bool m_spent{};
};

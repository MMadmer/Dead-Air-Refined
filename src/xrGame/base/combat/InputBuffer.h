// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The presses an item in the hands could not take when they came. Each is kept for a moment, so that a key pressed a few
// frames before the item is free is not lost:
//
//     buffer.press(action, now);                   // the item is busy
//     buffer.release(action, a_tap_counts);
//
//     if (const auto press = buffer.take(listens)) // once a frame
//         give(*press);
//     else
//         buffer.wait(now);
#pragma once

#include "xrCore/Tuning.h"

#include <algorithm>
#include <array>
#include <optional>

namespace combat
{
// configs\engine\weapons.ltx.
struct EarlyPress
{
    u32 patience; // milliseconds a press is kept

    void Read(const Tuning::Section& in) { in(patience, "patience"); }
};
inline const Tuning::Table<EarlyPress> g_early_press{"engine_early_press"};

class InputBuffer
{
public:
    struct Press
    {
        u32 at{};
        u16 action{};
        bool released{}; // let go of already
    };

    void press(u16 action, u32 now)
    {
        forget(action);
        if (m_count == m_presses.size())
            erase(0);
        m_presses[m_count++] = {now, action};
    }

    // The key is let go of: a tap is given all the same, a hold that never began is no longer wanted.
    void release(u16 action, bool tap_counts)
    {
        if (!tap_counts)
            return forget(action);
        for (u32 i = 0; i < m_count; ++i)
            m_presses[i].released |= m_presses[i].action == action;
    }

    void forget(u16 action)
    {
        erase_if([action](const Press& press) { return press.action == action; });
    }

    // The item has been busy till then: what is too old is forgotten.
    void wait(u32 till)
    {
        erase_if([till, patience = s32(g_early_press->patience)](const Press& press) { return s32(till - press.at) > patience; });
    }

    // The first press, by time, whose action is `wanted`.
    template <typename Wanted>
    std::optional<Press> take(Wanted&& wanted)
    {
        for (u32 i = 0; i < m_count; ++i)
        {
            if (const Press press = m_presses[i]; wanted(press.action))
            {
                erase(i);
                return press;
            }
        }
        return {};
    }

    template <typename Wanted>
    bool any(Wanted&& wanted) const
    {
        const auto end = m_presses.begin() + m_count;
        return std::any_of(m_presses.begin(), end, [&](const Press& press) { return wanted(press.action); });
    }

    bool empty() const { return !m_count; }
    void clear() { m_count = 0; }

private:
    std::array<Press, 4> m_presses{};
    u32 m_count{};

    template <typename Predicate>
    void erase_if(Predicate&& predicate)
    {
        m_count = u32(std::remove_if(m_presses.begin(), m_presses.begin() + m_count, predicate) - m_presses.begin());
    }
    void erase(u32 index)
    {
        std::copy(m_presses.begin() + index + 1, m_presses.begin() + m_count, m_presses.begin() + index);
        --m_count;
    }
};
} // namespace combat

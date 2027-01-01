// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where a driver goes, when the way there is asked for, and what is known of it. Of two places in a row he goes by the
// first without a stop: the line that leads to it goes on to the second once there is a way from the one to the other.
#pragma once

#include "Pursuit.h"

#include <utility>

namespace Nav
{
class DriveGoals
{
public:
    // He asks again no sooner than after so many milliseconds.
    explicit constexpr DriveGoals(const u32 again) : m_pursuit(again) {}

    // He was told something new, or passes a place over: he goes to this one next, and nothing that was known of the ones
    // before counts for it. What is known of the way to the same place stays.
    void turn_to(const Fvector& place)
    {
        m_first.reset();
        m_no_second = false;
        if (are_same(m_pursuit.goal(), place))
            return;
        m_is_there = false;
        // The last answer said that no way leads there: this place is asked for at once.
        if (std::exchange(m_nowhere, false))
            m_pursuit.ends();
    }

    // Said again as long as he goes: the place he goes to first, and the one after it or null.
    template <typename Holds>
    Pursuit::Look look(Agent& agent, const Fvector& at, const Fvector& first, const Fvector* second, const u32 now,
        const Holds& holds)
    {
        m_goal = m_first && second ? *second : first;
        m_is_there = m_is_there && leads_there();
        return m_pursuit.look(agent, at, m_goal, g_way_goals->same_place, now, holds);
    }

    // What is asked for now: a way to the first place from where he is,
    void asks_first(const Fvector& first, const u32 now)
    {
        m_first.reset();
        m_is_there = m_no_second = false;
        m_pursuit.asks(first, now);
    }
    // the next section of the way he is on,
    void asks_section(const u32 now) { m_pursuit.asks(m_pursuit.goal(), now); }
    // or the way from the first place, where the line ends with this point of it, to the second.
    void asks_second(const Fvector& second, const u32 end, const u32 now)
    {
        m_first = {end, m_pursuit.goal()};
        m_pursuit.asks(second, now);
    }
    // The way to the second place is neither known nor looked for in vain.
    [[nodiscard]] bool wants_second() const { return !m_first && !m_no_second; }

    // The answer.
    void finds()
    {
        m_nowhere = false;
        m_leads_to = m_pursuit.goal();
    }
    void finds_nothing()
    {
        m_first.reset();
        m_nowhere = true;
    }
    // None leads on to the second place: he stops at the first and looks from there. False: he has been told to go
    // elsewhere meanwhile.
    bool stops_at_first(const u32 now)
    {
        if (!m_first)
            return false;
        m_pursuit.asks(m_first->place, now);
        m_first.reset();
        return m_no_second = true;
    }

    // The points of the line before this one are gone.
    void cut(const u32 passed)
    {
        if (m_first)
            m_first->end -= std::min(m_first->end, passed);
    }
    // True once when he has gone by the first of two places at this point of the line.
    bool take_passed(const u32 point)
    {
        if (!m_first || point < m_first->end)
            return false;
        m_first.reset();
        return true;
    }
    void stands_at_end(const bool at_end) { m_is_there = at_end && leads_there(); }

    // The place the way is asked for to.
    [[nodiscard]] const Fvector& asked() const { return m_pursuit.goal(); }
    // He stands where he goes to, or as near to it as there is room.
    [[nodiscard]] bool is_there() const { return m_is_there; }
    [[nodiscard]] bool leads_nowhere() const { return m_nowhere; }

private:
    struct First
    {
        u32 end; // the point of the line there
        Fvector place;
    };

    Pursuit m_pursuit;
    Fvector m_goal{};
    Fvector m_leads_to{}; // the end of the line
    std::optional<First> m_first; // while the line goes on to the second place or is to
    bool m_no_second{};
    bool m_nowhere{};
    bool m_is_there{};

    static bool are_same(const Fvector& one, const Fvector& other)
    {
        return one.distance_to(other) <= g_way_goals->same_place;
    }
    // Until another way is known he has the old one, which ends elsewhere.
    [[nodiscard]] bool leads_there() const { return are_same(m_leads_to, m_goal); }
};
} // namespace Nav

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A place somebody goes to, said again as long as he goes there, and when the way there is looked for again: at once when
// the place is another one, now and then when the way he has is good no longer, and never while it is being looked for.
#pragma once

#include "Service.h"

#include "xrCore/Tuning.h"

#include <algorithm>
#include <optional>

namespace Nav
{
// configs\engine\way_goals.ltx.
struct WayGoals
{
    float moved, same_place;

    void Read(const Tuning::Section& in)
    {
        in(moved, "moved");
        in(same_place, "same_place");
    }
};
inline const Tuning::Table<WayGoals> g_way_goals{"engine_way_goals"};

class Pursuit
{
public:
    enum class Look : u8
    {
        Waits, // for the answer, or for the time to ask again
        Holds, // the way leads there still
        Again,
        Anew, // the way it has leads elsewhere
    };

    // It asks again no sooner than after so many milliseconds.
    explicit constexpr Pursuit(const u32 again) : m_again(again) {}

    // The goal is the same while it has moved by no more than `same` metres; `holds` tells whether the way there does.
    template <typename Holds>
    Look look(Agent& agent, const Fvector& place, const Fvector& goal, const float same, const u32 now, const Holds& holds) const
    {
        const float moved = m_goal.distance_to(goal);
        // A goal that goes on, as one that is followed does, is still reached by the way to where it was: a search for it is
        // let finish, or none ever would.
        if (!m_asked_at || moved > std::max(same, place.distance_to(goal) * g_way_goals->moved))
        {
            agent.forget_failures();
            return Look::Anew;
        }
        if (agent.waits())
            return Look::Waits;
        if (moved <= same && holds())
            return Look::Holds;
        return now - *m_asked_at < m_again ? Look::Waits : Look::Again;
    }

    // The way to this place is asked for now.
    void asks(const Fvector& goal, const u32 now)
    {
        m_goal = goal;
        m_asked_at = now;
    }
    void ends() { m_asked_at.reset(); }

    const Fvector& goal() const { return m_goal; }

private:
    const u32 m_again;
    Fvector m_goal{};
    std::optional<u32> m_asked_at;
};
} // namespace Nav

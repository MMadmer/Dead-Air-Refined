// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What happens within a state of an item in the hands, and when. A state lasts as long as its motion. Its act - the rounds
// are in, the blade strikes, the grenade leaves the hand - comes at a moment of it, at its end when nothing names one; from
// each of the other moments on the player may end the state by the action of that name. Every moment comes once and in
// order, whatever the length of a frame:
//
//     timeline.start(now, length);
//     timeline.add(Moment::Act, 900);
//     timeline.add(Moment::Fire, 1200);
//
//     timeline.move_to(now);
//     while (const auto moment = timeline.next())
//         answer(*moment);
//     if (timeline.over())
//         ...
#pragma once

#include "xrCore/xr_types.h"

#include <algorithm>
#include <array>
#include <optional>
#include <string_view>
#include <utility>

namespace combat
{
enum class Moment : u8
{
    Act,
    Fire,
    Aim,
    Reload,
    Sprint,
};

// By the word a section or a mark of a motion says it with.
constexpr std::optional<Moment> moment_named(std::string_view word)
{
    constexpr std::string_view words[] = {"act", "fire", "aim", "reload", "sprint"};
    const auto found = std::ranges::find(words, word);
    if (found == std::end(words))
        return {};
    return Moment(found - words);
}

// The times are in milliseconds.
class StateTimeline
{
public:
    // An act and what may be added to a state.
    static constexpr size_t max_moments = 16;

    void start(u32 now, u32 length)
    {
        *this = {};
        m_running = true;
        m_start = now;
        m_length = length;
        m_moments[m_count++] = {length, Moment::Act};
    }

    void stop() { *this = {}; }

    // The moment comes `after` so long; one that lies past the end of the state comes at the end.
    void add(Moment moment, u32 after)
    {
        if (!m_running)
            return;
        const auto begin = m_moments.begin();
        if (moment == Moment::Act && !std::exchange(m_act_named, true))
        {
            const auto is_act = [](const Entry& entry) { return entry.moment == Moment::Act; };
            m_count = u8(std::remove_if(begin, begin + m_count, is_act) - begin);
        }
        if (m_count == max_moments)
            return;
        after = std::min(after, m_length);
        const auto end = begin + m_count++;
        const auto place = std::find_if(begin, end, [after](const Entry& entry) { return entry.after > after; });
        std::move_backward(place, end, end + 1);
        *place = {after, moment};
    }

    void move_to(u32 now)
    {
        if (m_running)
            m_passed = std::max(m_passed, now - m_start);
    }

    // The rest of the state is left out, not what was to happen in it.
    void finish()
    {
        if (m_running)
            m_passed = std::max(m_passed, m_length + 1);
    }

    // The next moment that has come, given out once.
    std::optional<Moment> next()
    {
        if (m_given == m_count || m_moments[m_given].after > m_passed)
            return {};
        return m_moments[m_given++].moment;
    }

    // How many times the moment has come and was given out.
    u32 given(Moment moment) const
    {
        const auto end = m_moments.begin() + m_given;
        return u32(std::count_if(m_moments.begin(), end, [moment](const Entry& entry) { return entry.moment == moment; }));
    }

    bool running() const { return m_running; }
    bool over() const { return m_running && m_passed > m_length; }
    // Something named the moment of the act.
    bool act_named() const { return m_act_named; }

    // How much of the state is left.
    u32 left() const { return m_length - std::min(m_passed, m_length); }
    // When the state began and when it ends.
    u32 from() const { return m_start; }
    u32 till() const { return m_start + m_length; }

private:
    struct Entry
    {
        u32 after{};
        Moment moment{};
    };

    std::array<Entry, max_moments> m_moments{};
    u32 m_start{};
    u32 m_length{};
    u32 m_passed{};
    u8 m_count{};
    u8 m_given{};
    bool m_running{};
    bool m_act_named{};
};
} // namespace combat

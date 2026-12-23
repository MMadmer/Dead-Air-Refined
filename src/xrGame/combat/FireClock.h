// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// When a weapon fires. The clock runs in the game's time and knows by how much a shot is late against the frame it leaves
// in, so the rate of fire is the configured one at any length of a frame:
//
//     clock.advance(dt, trigger_held);
//     while (clock.due() && there_is_a_round)
//     {
//         fire(clock.age());
//         clock.shot(interval);
//     }
#pragma once

#include <algorithm>

namespace combat
{
class FireClock
{
    // Seconds until the next shot may leave, below zero once it is late.
    float m_left{};
    bool m_firing{};

public:
    // Of a long frame no more than this is made up for: a hitch does not empty the magazine.
    static constexpr float max_backlog = 0.1f;

    // A frame of `dt` seconds has passed. The time is owed to a weapon that was firing at both ends of the frame; one
    // whose trigger went down within it fires now at the earliest.
    void advance(float dt, bool firing)
    {
        m_left = std::max(m_left - dt, firing && m_firing ? -max_backlog : 0.f);
        m_firing = firing;
    }

    // The interval since the last shot is over.
    bool due() const { return m_left <= 0.f; }

    // How long before the end of the frame the shot that is due left the barrel, in seconds.
    float age() const { return std::max(-m_left, 0.f); }

    // A shot has left; the next one may follow after `interval` seconds.
    void shot(float interval) { m_left += interval; }
};
} // namespace combat

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What makes a weapon fire: its trigger, its clock and the line its shots leave along. Whoever holds it, and whatever is seen
// and heard of a shot, is not its business:
//
//     core.advance(dt, core.firing());
//     core.fire(mount.aim(), [&](const combat::Line& line) { ...; return interval; });
#pragma once

#include "base/combat/Ballistics.h"
#include "base/combat/FireClock.h"
#include "base/combat/WeaponMount.h"

namespace combat
{
class WeaponCore
{
public:
    WeaponCore() = default;
    explicit WeaponCore(const RandomStream& spread) : m_spread(spread) {}

    // The trigger.
    void pull() { m_firing = true; }
    void release() { m_firing = false; }
    bool firing() const { return m_firing; }

    // A frame of `dt` seconds has passed; `held`: the weapon fires through it.
    void advance(float dt, bool held);

    // The interval since the last shot is over.
    bool due() const { return m_clock.due(); }
    // By how much the shot that is leaving is late against its frame, in seconds.
    float late() const { return m_clock.age(); }

    // The shots that are due in this frame, each along the line of its own moment; `line` is the one of the frame's end.
    // `shoot(line)` fires one and answers the seconds until the next, 0 when none has left.
    template <class Shoot>
    void fire(const Line& line, Shoot&& shoot)
    {
        aim(line);
        while (m_clock.due())
        {
            const float interval = shoot(line_of_shot());
            if (interval <= 0.f)
                return;
            m_clock.shot(interval);
        }
    }

    // A shot leaves at `now`: whether the weapon had been silent for `hold` seconds before it.
    bool rested(float now, float hold);

    // The way of one of the bullets of a shot along `ahead`, a unit vector.
    Fvector scattered(const Fvector& ahead, float dispersion) { return scatter(ahead, dispersion, m_spread); }

private:
    void aim(const Line& line);
    Line line_of_shot() const;

    FireClock m_clock;
    RandomStream m_spread;
    Line m_line, m_last_line;
    float m_dt{};
    float m_last_shot{};
    u32 m_frame{};
    u32 m_line_frame{u32(-2)};
    bool m_follows{}; // the last line is that of the frame before
    bool m_firing{};
    bool m_has_fired{};
};
} // namespace combat

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Places in the world only one of a crowd can be at: a seat, a spot at a fire, a hole to come out of. Who has taken one
// keeps it for as long as he looks at it.
#pragma once

#include "xrCore/xrCore.h"

#include <atomic>
#include <deque>
#include <vector>

namespace crowd
{
class Places
{
public:
    struct Place
    {
        u32 kind = 0; // 0 for one that is there no more
        Fvector position{}, way{};
    };

    // Between two ticks. A place is known by a number above 0 that never comes to mean another one.
    u32 add(const Place& place);
    void remove(u32 number);
    void clear();
    void pass(float seconds);
    size_t size() const { return m_count; }

    // While the crowds think, from any thread. The nearest free one of a kind; 0 when there is none.
    u32 take(u32 kind, const Fvector& position, float radius) const;
    // It is still his: he goes on holding it. Nothing when it is not.
    const Place* hold(u32 number) const;
    void leave(u32 number) const;
    bool is_taken(u32 number) const;

private:
    static constexpr u32 lease = 3000; // milliseconds
    struct Spot
    {
        Place place;
        u32 generation = 0;
        mutable std::atomic<u32> until{0}; // milliseconds of the clock below, 0 for nobody's
    };
    static constexpr u32 number_bits = 20;

    std::deque<Spot> m_spots;
    std::vector<u32> m_free;
    u32 m_clock = 1;
    float m_rest = 0;
    size_t m_count = 0;

    const Spot* find(u32 number) const;
};
} // namespace crowd

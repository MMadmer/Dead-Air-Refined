// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Places in the world only one of a crowd can be at: a seat, a spot at a fire, a hole to come out of. Who has taken one
// keeps it for as long as he looks at it.
#pragma once

#include "xrCore/xrCore.h"

#include <atomic>
#include <chrono>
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

    // While the crowds think, from any thread. The nearest free one of a kind is his who gets a ticket for it; 0 when there
    // is none.
    u32 take(u32 kind, const Fvector& position, float radius) const;
    // It is still his: he goes on holding it. Nothing when it is not.
    const Place* hold(u32 ticket) const;
    void leave(u32 ticket) const;
    bool is_taken(u32 number) const;

private:
    static constexpr u32 lease = 3000; // milliseconds
    struct Spot
    {
        Place place;
        u32 generation = 0;
        // How often it has been taken, above, and the milliseconds of the clock below until which it is his, 0 for nobody's.
        mutable std::atomic<u64> holding{0};
    };
    static constexpr u32 number_bits = 20, slot_mask = (1u << number_bits) - 1;
    static constexpr u32 number_of(const u32 generation, const u32 slot) { return (generation & 0x7ff) << number_bits | (slot + 1); }

    std::deque<Spot> m_spots;
    std::vector<u32> m_free;
    u32 m_clock = 1;
    float m_rest = 0;
    size_t m_count = 0;
    // Another one every time: a ticket out of a save is nobody's.
    static u32 new_turn() { return u32(std::chrono::steady_clock::now().time_since_epoch().count() >> 8); }
    u32 m_first_turn = new_turn();

    const Spot* find(u32 number) const;
    const Spot* held_by(u32 ticket) const;
};
} // namespace crowd

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Places.h"

#include "xrCore/Tuning.h"

#include <algorithm>

namespace crowd
{
// Whose a spot is: how often it was taken, and until when it is his.
namespace
{
constexpr u64 held(const u32 turn, const u32 until) { return u64(turn) << 32 | until; }
constexpr u32 turn_of(const u64 holding) { return u32(holding >> 32); }
constexpr u32 until_of(const u64 holding) { return u32(holding); }

// configs\engine\crowds.ltx
struct PlaceRules
{
    u32 lease; // milliseconds

    void Read(const Tuning::Section& in) { in(lease, "lease", 1); }
};
const Tuning::Table<PlaceRules> g_places{"engine_crowds_places"};
} // namespace

u32 Places::add(const Place& place)
{
    u32 slot = u32(m_spots.size());
    if (!m_free.empty())
    {
        slot = m_free.back();
        m_free.pop_back();
    }
    else
        m_spots.emplace_back().holding = held(m_first_turn, 0);
    Spot& spot = m_spots[slot];
    spot.place = place;
    ++m_count;
    return number_of(spot.generation, slot);
}

const Places::Spot* Places::find(const u32 number) const
{
    const u32 slot = (number & slot_mask) - 1;
    if (!number || slot >= m_spots.size() || !m_spots[slot].place.kind)
        return nullptr;
    return number_of(m_spots[slot].generation, slot) == number ? &m_spots[slot] : nullptr;
}

void Places::remove(const u32 number)
{
    Spot* const spot = const_cast<Spot*>(find(number));
    if (!spot)
        return;
    spot->place.kind = 0;
    ++spot->generation;
    spot->holding = held(turn_of(spot->holding) + 1, 0);
    m_free.push_back((number & slot_mask) - 1);
    --m_count;
}

void Places::clear()
{
    m_spots.clear();
    m_free.clear();
    m_count = 0;
    m_first_turn = new_turn();
}

void Places::pass(const float seconds)
{
    m_rest += seconds * 1000;
    const u32 whole = u32(m_rest);
    m_rest -= float(whole);
    m_clock += whole;
}

u32 Places::take(const u32 kind, const Fvector& position, const float radius) const
{
    // Another may be quicker: then it is the next nearest.
    while (kind)
    {
        const Spot* nearest = nullptr;
        u32 its_slot = 0;
        float distance = radius * radius;
        for (u32 slot = 0; slot < m_spots.size(); ++slot)
        {
            const Spot& spot = m_spots[slot];
            if (spot.place.kind != kind || until_of(spot.holding.load(std::memory_order_relaxed)) > m_clock)
                continue;
            if (const float its = spot.place.position.distance_to_sqr(position); its <= distance)
            {
                distance = its;
                nearest = &spot;
                its_slot = slot;
            }
        }
        if (!nearest)
            return 0;
        u64 free = nearest->holding.load(std::memory_order_relaxed);
        const u32 turn = turn_of(free) + 1;
        if (until_of(free) <= m_clock && nearest->holding.compare_exchange_strong(free, held(turn, m_clock + g_places->lease)))
            return number_of(turn, its_slot);
    }
    return 0;
}

const Places::Spot* Places::held_by(const u32 ticket) const
{
    const u32 slot = (ticket & slot_mask) - 1;
    if (!ticket || slot >= m_spots.size() || !m_spots[slot].place.kind)
        return nullptr;
    return number_of(turn_of(m_spots[slot].holding.load(std::memory_order_relaxed)), slot) == ticket ? &m_spots[slot] : nullptr;
}

const Places::Place* Places::hold(const u32 ticket) const
{
    const Spot* const spot = held_by(ticket);
    if (!spot)
        return nullptr;
    // Late, but nobody has come in between: it is his still.
    u64 was = spot->holding.load(std::memory_order_relaxed);
    const u64 now = held(turn_of(was), m_clock + g_places->lease);
    return until_of(was) && spot->holding.compare_exchange_strong(was, now) ? &spot->place : nullptr;
}

void Places::leave(const u32 ticket) const
{
    if (const Spot* const spot = held_by(ticket))
    {
        u64 was = spot->holding.load(std::memory_order_relaxed);
        spot->holding.compare_exchange_strong(was, held(turn_of(was), 0));
    }
}

bool Places::is_taken(const u32 number) const
{
    const Spot* const spot = find(number);
    return spot && until_of(spot->holding.load(std::memory_order_relaxed)) > m_clock;
}
} // namespace crowd

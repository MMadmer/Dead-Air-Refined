// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Places.h"

#include <algorithm>

namespace crowd
{
u32 Places::add(const Place& place)
{
    u32 slot = u32(m_spots.size());
    if (!m_free.empty())
    {
        slot = m_free.back();
        m_free.pop_back();
    }
    else
        m_spots.emplace_back();
    Spot& spot = m_spots[slot];
    spot.place = place;
    spot.until = 0;
    ++m_count;
    return (spot.generation & ((1u << (31 - number_bits)) - 1)) << number_bits | (slot + 1);
}

const Places::Spot* Places::find(const u32 number) const
{
    const u32 slot = (number & ((1u << number_bits) - 1)) - 1;
    if (!number || slot >= m_spots.size())
        return nullptr;
    const Spot& spot = m_spots[slot];
    const bool is_same = (spot.generation & ((1u << (31 - number_bits)) - 1)) == number >> number_bits;
    return is_same && spot.place.kind ? &spot : nullptr;
}

void Places::remove(const u32 number)
{
    Spot* const spot = const_cast<Spot*>(find(number));
    if (!spot)
        return;
    spot->place.kind = 0;
    ++spot->generation;
    m_free.push_back((number & ((1u << number_bits) - 1)) - 1);
    --m_count;
}

void Places::clear()
{
    m_spots.clear();
    m_free.clear();
    m_count = 0;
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
        u32 number = 0;
        float distance = radius * radius;
        for (u32 slot = 0; slot < m_spots.size(); ++slot)
        {
            const Spot& spot = m_spots[slot];
            if (spot.place.kind != kind || spot.until.load(std::memory_order_relaxed) > m_clock)
                continue;
            if (const float its = spot.place.position.distance_to_sqr(position); its <= distance)
            {
                distance = its;
                nearest = &spot;
                number = (spot.generation & ((1u << (31 - number_bits)) - 1)) << number_bits | (slot + 1);
            }
        }
        if (!nearest)
            return 0;
        u32 free = nearest->until.load(std::memory_order_relaxed);
        if (free <= m_clock && nearest->until.compare_exchange_strong(free, m_clock + lease))
            return number;
    }
    return 0;
}

const Places::Place* Places::hold(const u32 number) const
{
    const Spot* const spot = find(number);
    if (!spot || spot->until.load(std::memory_order_relaxed) <= m_clock)
        return nullptr;
    spot->until.store(m_clock + lease, std::memory_order_relaxed);
    return &spot->place;
}

void Places::leave(const u32 number) const
{
    if (const Spot* const spot = find(number))
        spot->until.store(0, std::memory_order_relaxed);
}

bool Places::is_taken(const u32 number) const
{
    const Spot* const spot = find(number);
    return spot && spot->until.load(std::memory_order_relaxed) > m_clock;
}
} // namespace crowd

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Which of the items lying about the player means without pointing at one.
#pragma once

#include "xrCore/_vector3d.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <span>

namespace focus
{
// Metres to the middle of an item: from the feet and from the line of sight.
constexpr float reach = 2.f;
constexpr float widest_miss = 1.f;
// Of two in one line the nearer is meant.
constexpr float miss_per_metre = 0.02f;
// The one that is meant stays it until another is clearly nearer to the line.
constexpr float kept_for = 0.03f;

struct Sight
{
    Fvector feet;
    Fvector eyes;
    Fvector direction;
};

// The less, the more it is meant; no value: it is out of reach.
inline std::optional<float> miss(const Sight& sight, const Fvector& middle, const bool meant, const float within = reach,
    const float beside = widest_miss)
{
    if (middle.distance_to_sqr(sight.feet) > within * within)
        return {};
    const Fvector way = Fvector(middle).sub(sight.eyes);
    const float along = way.dotproduct(sight.direction);
    const float off = Fvector(way).mad(sight.direction, -along).magnitude();
    if (off > beside)
        return {};
    return off + miss_per_metre * along - (meant ? kept_for : 0.f);
}

// The few with the least miss, the best first; of equal ones the first offered.
template <typename T, size_t most>
class BestFew
{
    struct Offer
    {
        T what;
        float miss;
    };

    std::array<Offer, most> m_offers{};
    size_t m_count{};

public:
    void offer(const T& what, const float miss)
    {
        size_t place = m_count;
        while (place && miss < m_offers[place - 1].miss)
            --place;
        if (place == most)
            return;
        if (m_count < most)
            ++m_count;
        std::move_backward(m_offers.begin() + place, m_offers.begin() + m_count - 1, m_offers.begin() + m_count);
        m_offers[place] = {what, miss};
    }

    // The best of those that pass; T{}: none does.
    template <typename Passes>
    [[nodiscard]] T first(const Passes& passes) const
    {
        for (const Offer& offer : std::span(m_offers).first(m_count))
        {
            if (passes(offer.what))
                return offer.what;
        }
        return {};
    }
};
} // namespace focus

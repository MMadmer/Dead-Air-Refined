// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "base/combat/Volley.h"

#include <algorithm>
#include <ranges>

namespace combat
{
namespace
{
// How far from the first one an impact is still beside it.
constexpr float side_by_side = 0.5f;
constexpr u32 dust_of_group = 3;
constexpr float loudest = 2.f; // 6 dB
} // namespace

float loudness_of(const u32 count) { return std::min(_sqrt(float(count)), loudest); }

std::span<const ImpactShow> VolleyShow::arrange(const std::span<const VolleyImpact> impacts)
{
    m_groups.clear();
    m_shows.clear();
    for (const VolleyImpact& impact : impacts)
    {
        // The bullets of a volley fly side by side in their list, so its groups are the last ones.
        auto recent = m_groups | std::views::reverse |
            std::views::take_while([&](const Group& group) { return group.first.volley == impact.volley; });
        const auto same = std::ranges::find_if(recent,
            [&](const Group& group)
            {
                return group.first.matter == impact.matter && group.first.object == impact.object &&
                    group.first.point.distance_to_sqr(impact.point) <= side_by_side * side_by_side;
            });
        Group& group = same == recent.end() ? m_groups.emplace_back(impact, u32(m_shows.size()), 0u) : *same;
        m_shows.push_back({0.f, group.count++ < dust_of_group});
    }
    for (const Group& group : m_groups)
        m_shows[group.speaker].loudness = loudness_of(group.count);
    return m_shows;
}
} // namespace combat

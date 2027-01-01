// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "FarSight.h"

#include <algorithm>
#include <utility>

namespace crowd::far_life
{
void Verdict::look(const bool in_view, const float now)
{
    if (std::exchange(is_in_view, in_view) != in_view && in_view && now - asked_at > g_far_sight->forgotten)
        seen_until = now + g_far_sight->grace;
}

void Rays::ask(const u32 target, const Verdict& verdict, const Fvector& to)
{
    const Asked asked{verdict.asked_at, target, to};
    if (m_count < most)
    {
        m_asked[m_count++] = asked;
        return;
    }
    Asked& last = *std::ranges::max_element(m_asked, {}, &Asked::since);
    if (asked.since < last.since)
        last = asked;
}

std::span<Rays::Ray> Rays::choose(const Fvector& eye)
{
    const FarSight& rules = *g_far_sight;
    const u32 count = std::exchange(m_count, 0);
    for (u32 i = 0; i < count; ++i)
    {
        const Asked& asked = m_asked[i];
        const float distance = eye.distance_to(asked.to);
        const Fvector over{asked.to.x, asked.to.y + rules.above + distance * rules.above_by_distance, asked.to.z};
        m_rays[i] = {asked.target, over, std::max(eye.distance_to(over) - rules.short_of, 0.f)};
    }
    return {m_rays.data(), count};
}
} // namespace crowd::far_life

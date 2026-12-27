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
    constexpr float forgotten = 2; // seconds after which the last answer says nothing
    if (std::exchange(is_in_view, in_view) != in_view && in_view && now - asked_at > forgotten)
        seen_until = now + grace;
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
    constexpr float room = 1, share = 0.01f; // over the thing: what comes up behind a hill is seen a little too early
    const u32 count = std::exchange(m_count, 0);
    for (u32 i = 0; i < count; ++i)
    {
        const Asked& asked = m_asked[i];
        const float distance = eye.distance_to(asked.to);
        const Fvector over{asked.to.x, asked.to.y + room + distance * share, asked.to.z};
        m_rays[i] = {asked.target, over, std::max(eye.distance_to(over) - 1, 0.f)};
    }
    return {m_rays.data(), count};
}
} // namespace crowd::far_life

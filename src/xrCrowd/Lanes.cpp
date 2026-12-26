// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Lanes.h"

#include <algorithm>

namespace crowd
{
u32 Lanes::add(const u32 kind, const std::span<const Fvector> points)
{
    Lane lane{.kind = kind};
    lane.box.invalidate();
    for (const Fvector& point : points)
    {
        const float step = lane.points.empty() ? 0.f : lane.points.back().distance_to(point);
        if (!lane.points.empty() && step < 0.01f)
            continue;
        lane.at.push_back(lane.points.empty() ? 0.f : lane.at.back() + step);
        lane.points.push_back(point);
        lane.box.modify(point);
    }
    if (lane.points.size() < 2)
        return 0;
    m_lanes.push_back(std::move(lane));
    return u32(m_lanes.size());
}

bool Lanes::lead(const u32 from, const u32 to)
{
    if (!find(from) || !find(to))
        return false;
    m_lanes[from - 1].next.push_back(to);
    return true;
}

bool Lanes::open(const u32 lane, const bool is_open)
{
    if (!find(lane))
        return false;
    m_lanes[lane - 1].is_open = is_open;
    return true;
}

Lanes::Spot Lanes::along(const u32 number, const float distance, const u32 choice) const
{
    const Lane* const lane = find(number);
    if (!lane)
        return {};
    const float at = std::clamp(distance, 0.f, lane->at.back());
    const size_t end = std::clamp<size_t>(std::ranges::upper_bound(lane->at, at) - lane->at.begin(), 1, lane->at.size() - 1);
    const Fvector &a = lane->points[end - 1], &b = lane->points[end];
    const float length = lane->at[end] - lane->at[end - 1];
    Spot spot;
    spot.way = Fvector().sub(b, a).div(length);
    spot.position = Fvector(a).mad(spot.way, at - lane->at[end - 1]);
    spot.length = lane->at.back();
    if (!lane->next.empty())
    {
        spot.next = lane->next[choice % lane->next.size()];
        spot.goes_on = m_lanes[spot.next - 1].is_open;
    }
    return spot;
}

Lanes::Near Lanes::nearest(const u32 kind, const Fvector& position, const float radius) const
{
    Near found;
    float nearest = radius * radius;
    for (size_t i = 0; i < m_lanes.size(); ++i)
    {
        const Lane& lane = m_lanes[i];
        if (!lane.is_open || (kind && lane.kind != kind) || Fvector(position).max(lane.box.vMin).min(lane.box.vMax).distance_to_sqr(position) >= nearest)
            continue;
        for (size_t end = 1; end < lane.points.size(); ++end)
        {
            const Fvector& a = lane.points[end - 1];
            const float length = lane.at[end] - lane.at[end - 1];
            const Fvector way = Fvector().sub(lane.points[end], a).div(length);
            const float along = std::clamp(Fvector().sub(position, a).dotproduct(way), 0.f, length);
            if (const float distance = Fvector(a).mad(way, along).distance_to_sqr(position); distance < nearest)
            {
                nearest = distance;
                found = {u32(i + 1), lane.at[end - 1] + along};
            }
        }
    }
    return found;
}
} // namespace crowd

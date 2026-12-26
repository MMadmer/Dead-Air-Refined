// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Lanes a crowd goes along where nobody has to look for a way: a pavement, a road, a stair. One leads into others.
#pragma once

#include "xrCore/xrCore.h"
#include "xrCore/_fbox.h"

#include <span>
#include <vector>

namespace crowd
{
class Lanes
{
public:
    struct Spot
    {
        Fvector position{}, way{};
        float length = 0; // of the lane, 0 for one that is not there
        u32 next = 0;
        bool goes_on = false; // the next one is open
    };
    struct Near
    {
        u32 lane = 0; // 0 when there is none
        float at = 0;
    };

    // Between two ticks. A lane is known by a number above 0.
    u32 add(u32 kind, std::span<const Fvector> points);
    // The end of one to the beginning of another. False when there is no such lane.
    bool lead(u32 from, u32 to);
    bool open(u32 lane, bool is_open);
    void clear() { m_lanes.clear(); }
    size_t size() const { return m_lanes.size(); }

    // From any thread. `choice` says which of the lanes behind it is taken.
    Spot along(u32 lane, float distance, u32 choice) const;
    Near nearest(u32 kind, const Fvector& position, float radius) const;

private:
    struct Lane
    {
        u32 kind;
        std::vector<Fvector> points;
        std::vector<float> at; // of each point, metres from the beginning
        std::vector<u32> next;
        Fbox box;
        bool is_open = true;
    };
    std::vector<Lane> m_lanes;

    const Lane* find(const u32 lane) const { return lane && lane <= m_lanes.size() ? &m_lanes[lane - 1] : nullptr; }
};
} // namespace crowd

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ways of far squads: whole ones, over the ground a crowd walks on, found once for the two ends and kept.
#pragma once

#include "Ways.h"

#include <memory>

namespace crowd::far_life
{
class Route
{
    std::vector<Fvector> m_corners;
    std::vector<float> m_far; // of each, along the way

public:
    struct Spot
    {
        Fvector place, way; // the way is level, of the length of one
    };

    explicit Route(std::vector<Fvector> corners);

    // There is none between the two ends.
    bool is_none() const { return m_corners.empty(); }
    float length() const { return is_none() ? 0 : m_far.back(); }
    // What is before the beginning is at it, and what is behind the end is there.
    Spot at(float far) const;
};

using RoutePtr = std::shared_ptr<const Route>;

class Routes
{
public:
    static constexpr u32 most_growing = 2; // goals the ground is searched from at once
    static constexpr size_t most_kept = 512;

    explicit Routes(const Ways& ways) : m_ways(ways) {}

    // None until it is known; it is looked for then, unless others are.
    RoutePtr find(const Fvector& from, u32 from_node, const Fvector& to, u32 to_node);
    // Once a tick.
    void go_on();
    void clear();

    size_t kept() const { return m_routes.size(); }
    const Nav::Floor* floor() const { return m_ways.floor(); }

private:
    struct Search
    {
        Fvector from, to;
        u32 from_node, to_node;
        u32 asked; // the tick
    };

    const Ways& m_ways;
    const RoutePtr m_none = std::make_shared<const Route>(std::vector<Fvector>());
    std::unordered_map<u64, RoutePtr> m_routes;
    std::vector<Search> m_searches;
    std::vector<Fvector> m_corners;
    u32 m_tick = 0;

    static u64 key(const u32 from, const u32 to) { return u64(from) << 32 | to; }
};
} // namespace crowd::far_life

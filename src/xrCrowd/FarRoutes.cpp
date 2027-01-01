// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "FarRoutes.h"

#include "xrCore/Tuning.h"

#include <algorithm>

namespace crowd::far_life
{
namespace
{
// configs\engine\far_squads.ltx
struct FarWays
{
    u32 patience; // ticks
    u32 kept;

    void Read(const Tuning::Section& in)
    {
        in(patience, "patience");
        in(kept, "kept", 1);
    }
};
const Tuning::Table<FarWays> g_far_ways{"engine_far_squads_ways"};
} // namespace

Route::Route(std::vector<Fvector> corners) : m_corners(std::move(corners))
{
    m_far.reserve(m_corners.size());
    float far = 0;
    for (size_t i = 0; i < m_corners.size(); ++i)
        m_far.push_back(i ? far += m_corners[i].distance_to_xz(m_corners[i - 1]) : 0);
}

Route::Spot Route::at(const float far) const
{
    // The end of the piece it is on, the last one at the farthest.
    const size_t end = std::clamp<size_t>(size_t(std::ranges::upper_bound(m_far, far) - m_far.begin()), 1, m_far.size() - 1);
    const Fvector &a = m_corners[end - 1], &b = m_corners[end];
    const float length = m_far[end] - m_far[end - 1];
    const float share = length > 0 ? std::clamp((far - m_far[end - 1]) / length, 0.f, 1.f) : 0;
    Spot spot{Fvector().lerp(a, b, share), {b.x - a.x, 0, b.z - a.z}};
    if (length > 0)
        spot.way.div(length);
    return spot;
}

RoutePtr Routes::find(const Fvector& from, const u32 from_node, const Fvector& to, const u32 to_node)
{
    const Nav::Floor* const floor = m_ways.floor();
    if (!floor || !floor->holds(from_node) || !floor->holds(to_node))
        return m_none;
    if (const auto known = m_routes.find(key(from_node, to_node)); known != m_routes.end())
        return known->second;
    const auto search = std::ranges::find_if(m_searches, [&](const Search& one) { return one.from_node == from_node && one.to_node == to_node; });
    if (search != m_searches.end())
        search->asked = m_tick;
    else
        m_searches.push_back({from, to, from_node, to_node, m_tick});
    return {};
}

void Routes::go_on()
{
    ++m_tick;
    std::erase_if(m_searches, [&](const Search& search) { return m_tick - search.asked > g_far_ways->patience; });
    u32 goals[most_growing]{}, growing = 0;
    for (size_t i = 0; i < m_searches.size();)
    {
        const Search& search = m_searches[i];
        const u32* const known = std::find(goals, goals + growing, search.to_node);
        if (known == goals + growing)
        {
            if (growing == most_growing)
            {
                ++i;
                continue;
            }
            goals[growing++] = search.to_node;
        }
        if (m_ways.trace(search.to, search.to_node, search.from, search.from_node, m_corners) == Ways::Traced::Growing)
        {
            ++i;
            continue;
        }
        if (m_routes.size() >= g_far_ways->kept)
            std::erase_if(m_routes, [](const auto& route) { return route.second.use_count() == 1; });
        if (!m_corners.empty())
            m_routes[key(search.to_node, search.from_node)] = std::make_shared<const Route>(std::vector(m_corners.rbegin(), m_corners.rend()));
        m_routes[key(search.from_node, search.to_node)] = std::make_shared<const Route>(m_corners);
        m_searches.erase(m_searches.begin() + ptrdiff_t(i));
    }
}

void Routes::clear()
{
    m_routes.clear();
    m_searches.clear();
}
} // namespace crowd::far_life

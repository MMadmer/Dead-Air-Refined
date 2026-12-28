// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Map.h"

namespace life
{
Index Map::place_of(const u16 object) const
{
    const auto it = std::ranges::lower_bound(m_objects, object, {}, &std::pair<u16, Index>::first);
    return it != m_objects.end() && it->first == object ? it->second : none;
}

Index Map::place_named(const pcstr name) const
{
    if (!name || !*name)
        return none;
    const auto before = [](const char* a, const char* b) { return xr_strcmp(a, b) < 0; };
    const auto it = std::ranges::lower_bound(m_names, name, before,
        [](const std::pair<xr_string, Index>& entry) { return entry.first.c_str(); });
    return it != m_names.end() && it->first == name ? it->second : none;
}

Index Map::level_named(const pcstr name) const
{
    for (size_t i = 0; i < levels.size(); ++i)
        if (name && levels[i].name == name)
            return Index(i);
    return none;
}

void Map::finish(Team& team)
{
    m_objects.clear();
    m_names.clear();
    for (size_t i = 0; i < places.size(); ++i)
    {
        m_objects.emplace_back(places[i].object, Index(i));
        m_names.emplace_back(places[i].name, Index(i));
    }
    std::ranges::sort(m_objects);
    std::ranges::sort(m_names);

    const size_t count = places.size();
    far.assign(count * count, 0xffff);
    team.each(count, [&](const size_t from) {
        const Index start = places[from].vertex;
        if (start == none)
            return;
        xr_vector<u32> walked_to(vertices.size(), ~0u);
        xr_vector<std::pair<u32, Index>> open;
        const auto later = [](const auto& a, const auto& b) { return a > b; };
        walked_to[start] = 0;
        open.emplace_back(0, start);
        while (!open.empty())
        {
            std::ranges::pop_heap(open, later);
            const auto [walked, at] = open.back();
            open.pop_back();
            if (walked != walked_to[at])
                continue;
            for (const Edge& edge : ways(at))
            {
                const u32 there = walked + edge.length;
                if (there >= walked_to[edge.to])
                    continue;
                walked_to[edge.to] = there;
                open.emplace_back(there, edge.to);
                std::ranges::push_heap(open, later);
            }
        }
        for (size_t to = 0; to < count; ++to)
        {
            const Index goal = places[to].vertex;
            if (goal != none && walked_to[goal] != ~0u)
                far[from * count + to] = u16(std::min<u32>((walked_to[goal] + 5) / 10, 0xfffe));
        }
    });
}
} // namespace life

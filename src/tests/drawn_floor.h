// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Ground to walk on, drawn as a text.
#pragma once

#include "xrNav/Floor.h"

#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace tests
{
// Nodes of half a metre in a field of rows; # is a wall.
class DrawnFloor final : public Nav::Floor
{
    std::vector<std::string> m_rows; // towards +z
    std::vector<u32> m_nodes;
    std::vector<std::pair<int, int>> m_places;
    int m_width;

    u32 node(const int x, const int z) const
    {
        return x < 0 || z < 0 || x >= m_width || z >= int(m_rows.size()) ? None : m_nodes[size_t(z) * m_width + x];
    }

public:
    explicit DrawnFloor(std::vector<std::string> rows) : m_rows(std::move(rows)), m_width(int(m_rows[0].size()))
    {
        m_nodes.assign(m_rows.size() * m_width, None);
        for (int x = 0; x < m_width; ++x)
            for (int z = 0; z < int(m_rows.size()); ++z)
                if (m_rows[z][x] != '#')
                {
                    m_nodes[size_t(z) * m_width + x] = u32(m_places.size());
                    m_places.emplace_back(x, z);
                }
    }
    u32 count() const { return u32(m_places.size()); }
    bool holds(const u32 node) const override { return node < count(); }
    u32 node_under(const Fvector& place) const override { return node(int(std::floor(place.x / cell())), int(std::floor(place.z / cell()))); }
    Fvector place_of(const u32 node) const override
    {
        Fvector place{(float(m_places[node].first) + 0.5f) * cell(), 0, (float(m_places[node].second) + 0.5f) * cell()};
        place.y = height(node, place);
        return place;
    }
    float height(u32, const Fvector& place) const override { return place.x * 0.1f; }
    Neighbours neighbours(const u32 of) const override
    {
        const auto [x, z] = m_places[of];
        return {node(x - 1, z), node(x, z + 1), node(x + 1, z), node(x, z - 1)};
    }
    float cell() const override { return 0.5f; }
    bool is_open(u32) const override { return true; }
};
} // namespace tests

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "Solid.h"

#include <algorithm>
#include <cmath>

namespace effects
{
// The triangle is looked at along the axis it faces most: each column of cells it covers any part of gets the one cell its
// plane is in.
void Solid::add(const std::array<Fvector, 3>& corners)
{
    const Fvector normal = Fvector().crossproduct(Fvector().sub(corners[1], corners[0]), Fvector().sub(corners[2], corners[0]));
    u32 deep = 0;
    for (const u32 axis : {1u, 2u})
        if (std::abs(normal[axis]) > std::abs(normal[deep]))
            deep = axis;
    if (!(std::abs(normal[deep]) > 1e-12f))
        return;
    const u32 across = (deep + 1) % 3, along = (deep + 2) % 3;
    const auto ends = [&](const u32 axis) { return std::minmax({corners[0][axis], corners[1][axis], corners[2][axis]}); };
    const auto cells = [&](const u32 axis) {
        const auto [least, greatest] = ends(axis);
        const float last = float(m_cells[axis]);
        return std::pair(s32(std::floor(std::clamp(least, 0.f, last))), s32(std::ceil(std::clamp(greatest, 0.f, last))));
    };
    const auto [nearest, farthest] = ends(deep);
    if (farthest < 0 || nearest >= float(m_cells[deep]))
        return;
    struct Edge
    {
        float across, along, from;
    };
    std::array<Edge, 3> edges;
    const float side = normal[deep] > 0 ? 1.f : -1.f;
    for (u32 i = 0; i < 3; ++i)
    {
        const Fvector &a = corners[i], &b = corners[(i + 1) % 3];
        Edge& edge = edges[i];
        edge.across = side * (a[along] - b[along]);
        edge.along = side * (b[across] - a[across]);
        edge.from = std::max(edge.across, 0.f) + std::max(edge.along, 0.f) - edge.across * a[across] - edge.along * a[along];
    }
    const auto [left, right] = cells(across);
    const auto [low, high] = cells(along);
    std::array<u32, 3> at;
    for (s32 y = low; y < high; ++y)
        for (s32 x = left; x < right; ++x)
        {
            if (std::ranges::any_of(edges, [&](const Edge& edge) { return edge.across * float(x) + edge.along * float(y) + edge.from < 0; }))
                continue;
            const float depth = corners[0][deep] -
                (normal[across] * (float(x) + 0.5f - corners[0][across]) + normal[along] * (float(y) + 0.5f - corners[0][along])) / normal[deep];
            const float cell = std::floor(std::clamp(depth, nearest, farthest));
            if (cell < 0 || cell >= float(m_cells[deep]))
                continue;
            at[across] = u32(x), at[along] = u32(y), at[deep] = u32(cell);
            m_bits[(size_t(at[2]) * m_cells[1] + at[1]) * m_words + at[0] / 32] |= 1u << at[0] % 32;
        }
}
} // namespace effects

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "VertexCacheOrder.h"

namespace xray::render
{
u32 vertex_cache_misses(const std::span<const u16> indices, const u32 cache)
{
    // The number of the miss that brought a vertex, counted so that no vertex is in the cache at first.
    xr_vector<u32> came(size_t{1} << 16, 0);
    u32 now = cache;
    for (const u16 vertex : indices)
    {
        if (now - came[vertex] >= cache)
            came[vertex] = ++now;
    }
    return now - cache;
}

xr_vector<u32> vertex_cache_order(const std::span<u16> indices, const u32 vertex_count, const u32 cache)
{
    constexpr u32 NONE = u32(-1);
    struct Corner
    {
        u32 first{}; // its triangles in `round`
        u32 left{}; // how many of them are not drawn yet
        u32 came{};
    };
    const xr_vector<u16> source(indices.begin(), indices.end());
    xr_vector<Corner> corners(vertex_count + 1);
    for (const u16 vertex : source)
        ++corners[vertex + 1].first;
    for (u32 i = 1; i <= vertex_count; ++i)
        corners[i].first += corners[i - 1].first;
    xr_vector<u32> round(source.size());
    for (u32 i = 0; i < source.size(); ++i)
    {
        Corner& corner = corners[source[i]];
        round[corner.first + corner.left++] = i / 3;
    }

    xr_vector<bool> drawn(source.size() / 3);
    xr_vector<u16> latest; // the corners drawn so far, the last one first to go on from
    latest.reserve(source.size());
    u32 now = cache, next_unused = 0;
    size_t written = 0;
    for (u32 centre = source.empty() ? NONE : source.front(); centre != NONE;)
    {
        const size_t begun = latest.size();
        for (u32 i = corners[centre].first; i != corners[centre + 1].first; ++i)
        {
            const u32 triangle = round[i];
            if (drawn[triangle])
                continue;
            drawn[triangle] = true;
            for (u32 k = 0; k != 3; ++k)
            {
                const u16 vertex = source[triangle * 3 + k];
                Corner& corner = corners[vertex];
                --corner.left;
                if (now - corner.came >= cache)
                    corner.came = ++now;
                latest.push_back(vertex);
                indices[written++] = vertex;
            }
        }

        // The oldest neighbour that will still be in the cache when all its triangles are drawn.
        centre = NONE;
        u32 best = 0;
        for (size_t i = begun; i != latest.size(); ++i)
        {
            const Corner& corner = corners[latest[i]];
            const u32 age = now - corner.came;
            const u32 worth = age + 2 * corner.left <= cache ? age + 1 : 1;
            if (corner.left && worth > best)
            {
                best = worth;
                centre = latest[i];
            }
        }
        // All of them are done with: back along what was drawn, then on in the order of the vertices.
        for (; centre == NONE && !latest.empty(); latest.pop_back())
            if (corners[latest.back()].left)
                centre = latest.back();
        for (; centre == NONE && next_unused != vertex_count; ++next_unused)
            if (corners[next_unused].left)
                centre = next_unused;
    }

    xr_vector<u32> places(vertex_count, NONE), former;
    former.reserve(vertex_count);
    const auto place = [&](const u32 vertex) {
        if (places[vertex] == NONE)
        {
            places[vertex] = u32(former.size());
            former.push_back(vertex);
        }
        return places[vertex];
    };
    for (u16& index : indices)
        index = u16(place(index));
    for (u32 vertex = 0; vertex != vertex_count; ++vertex)
        place(vertex);
    return former;
}
} // namespace xray::render

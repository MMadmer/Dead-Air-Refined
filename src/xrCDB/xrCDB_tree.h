// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCommon/xr_vector.h"
#include "xrCore/_vector3d.h"

#include <emmintrin.h>
#include <intrin.h>

namespace CDB
{
class TRI;

// A node of the tree over a model's triangles: up to four branches, each a node or one triangle, and their boxes on a grid
// of 255 steps an axis over the node's own. One line of the cache, four boxes to a test.
struct alignas(64) Node
{
    static constexpr u32 none = u32(-1);

    float origin[3];
    float step[3];
    u8 lo[3][4]; // by the axis and the branch
    u8 hi[3][4];
    u32 branch[4]; // a node's number or a triangle's, times two, plus one for a triangle

    // The boxes of the branches in steps from the origin, by the axis.
    struct Boxes
    {
        __m128 lo[3], hi[3];
    };
    ICF Boxes boxes() const
    {
        const __m128i zero = _mm_setzero_si128();
        const __m128i first = _mm_loadu_si128(reinterpret_cast<const __m128i*>(lo));
        const __m128i rest = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(hi[1]));
        const __m128i lo_xy = _mm_unpacklo_epi8(first, zero);
        const __m128i lo_z_hi_x = _mm_unpackhi_epi8(first, zero);
        const __m128i hi_yz = _mm_unpacklo_epi8(rest, zero);
        const auto low = [&](__m128i v) { return _mm_cvtepi32_ps(_mm_unpacklo_epi16(v, zero)); };
        const auto high = [&](__m128i v) { return _mm_cvtepi32_ps(_mm_unpackhi_epi16(v, zero)); };
        return {{low(lo_xy), high(lo_xy), low(lo_z_hi_x)}, {high(lo_z_hi_x), low(hi_yz), high(hi_yz)}};
    }

    // A bit for every lane of `met` whose branch there is.
    ICF u32 branches(__m128 met) const
    {
        const __m128i numbers = _mm_load_si128(reinterpret_cast<const __m128i*>(branch));
        const __m128 absent = _mm_castsi128_ps(_mm_cmpeq_epi32(numbers, _mm_set1_epi32(-1)));
        return u32(_mm_movemask_ps(_mm_andnot_ps(absent, met)));
    }
};
static_assert(sizeof(Node) == 64 && offsetof(Node, hi) == offsetof(Node, lo) + 12);

class Tree
{
    xr_vector<Node> m_nodes;

public:
    // Branches put off at once on the way down, at most: the builder halves a part that is this deep by its count.
    static constexpr u32 kDeepest = 200;
    static constexpr u32 kWaiting = (kDeepest + 32) * 3;

    // At least two triangles. The tree, and with it the order of the answers, does not depend on the threads that make it.
    void build(const Fvector* verts, const TRI* tris, u32 count);
    void clear() { m_nodes = {}; }

    // Null: there are no triangles.
    [[nodiscard]]
    const Node* root() const { return m_nodes.empty() ? nullptr : m_nodes.data(); }
    [[nodiscard]]
    size_t memory() const { return m_nodes.capacity() * sizeof(Node); }
};

// Everything whose box the query meets, in the order of the tree: `query.meets(node)` answers for the branches by bits,
// `query.triangle(number)` takes a triangle, `query.done()` ends it.
template <typename Query>
ICF void walk(const Node* nodes, Query& query)
{
    u32 waiting[Tree::kWaiting];
    u32 count = 0;
    for (u32 branch = 0;;)
    {
        if (branch & 1)
        {
            query.triangle(branch >> 1);
            if (query.done())
                return;
        }
        else
        {
            const Node& node = nodes[branch >> 1];
            for (u32 met = query.meets(node); met;)
            {
                unsigned long last;
                _BitScanReverse(&last, met);
                met ^= 1u << last;
                waiting[count++] = node.branch[last];
            }
        }
        if (!count)
            return;
        branch = waiting[--count];
    }
}
} // namespace CDB

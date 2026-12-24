// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrCDB.h"
#include "xrCore/Threading/ParallelFor.hpp"

#include <limits>

namespace CDB
{
namespace
{
// What the build reads of a triangle, moved along with it: its box (its number in the fourth lane of the lower corner) and
// its centre.
struct Item
{
    __m128 lo, hi, mid;
};

// A run of the triangles: its box, and how many of them stand first once it is cut in two.
struct Part
{
    __m128 lo, hi;
    Item* items;
    u32 count;
    u32 first;
    u32 depth;
};

constexpr u32 kParallel = 16384; // triangles that are worth a task

ICF __m128 load(const Fvector& v) { return _mm_setr_ps(v.x, v.y, v.z, 0.f); }

ICF u32 number(const Item& item)
{
    return u32(_mm_cvtsi128_si32(_mm_shuffle_epi32(_mm_castps_si128(item.lo), _MM_SHUFFLE(3, 3, 3, 3))));
}

struct Lanes
{
    alignas(16) float v[4];
    explicit Lanes(__m128 from) { _mm_store_ps(v, from); }
    float operator[](size_t axis) const { return v[axis]; }
};

template <int Axis>
u32 cut(Item* items, u32 count, __m128 center)
{
    const __m128 middle = _mm_shuffle_ps(center, center, _MM_SHUFFLE(Axis, Axis, Axis, Axis));
    u32 first = 0;
    for (u32 i = 0; i < count; ++i)
    {
        const Item item = items[i];
        if (_mm_comigt_ss(_mm_shuffle_ps(item.mid, item.mid, _MM_SHUFFLE(Axis, Axis, Axis, Axis)), middle))
        {
            items[i] = items[first];
            items[first++] = item;
        }
    }
    return first;
}

// Measures the part and cuts it: across the axis its triangles' centres are spread along the most, at the middle of its
// box, the farther ones first. The order of a query's answers is made here, and so are the sums' last bits: neither
// changes lightly.
void measure(Part& part)
{
    Item* const items = part.items;
    const u32 count = part.count;
    __m128 lo = items[0].lo, hi = items[0].hi, sum = _mm_setzero_ps();
    for (u32 i = 0; i < count; ++i)
    {
        lo = _mm_min_ps(lo, items[i].lo);
        hi = _mm_max_ps(hi, items[i].hi);
        sum = _mm_add_ps(sum, items[i].mid);
    }
    part.lo = lo;
    part.hi = hi;
    if (count < 2)
        return;

    const __m128 mean = _mm_mul_ps(sum, _mm_set1_ps(1.f / float(count)));
    __m128 spread = _mm_setzero_ps();
    for (u32 i = 0; i < count; ++i)
    {
        const __m128 off = _mm_sub_ps(items[i].mid, mean);
        spread = _mm_add_ps(spread, _mm_mul_ps(off, off));
    }
    const Lanes along{_mm_mul_ps(spread, _mm_set1_ps(1.f / float(count - 1)))};
    u32 axis = along[1] > along[0] ? 1 : 0;
    if (along[2] > along[axis])
        axis = 2;

    const __m128 center = _mm_mul_ps(_mm_add_ps(hi, lo), _mm_set1_ps(0.5f));
    u32 first = 0;
    if (part.depth < Tree::kDeepest)
        first = axis == 0 ? cut<0>(items, count, center) : axis == 1 ? cut<1>(items, count, center) : cut<2>(items, count, center);
    part.first = first && first < count ? first : count / 2;
}

void halve(const Part& part, Part& first, Part& second)
{
    const Part whole = part;
    first = {.items = whole.items, .count = whole.first, .depth = whole.depth + 1};
    second = {.items = whole.items + whole.first, .count = whole.count - whole.first, .depth = whole.depth + 1};
    if (whole.count >= kParallel)
        TaskScheduler->ForEachIndex("collision: tree", 2, [&](size_t which) { measure(which ? second : first); });
    else
    {
        measure(first);
        measure(second);
    }
}

float area(const Part& part)
{
    const Lanes size{_mm_sub_ps(part.hi, part.lo)};
    return size[0] * size[1] + size[1] * size[2] + size[2] * size[0];
}

// The parts' boxes on the node's grid, never smaller than they are: the margin is more than the arithmetic of a query
// loses. The branches that are nodes are filled in when those are made.
Node pack(const Part* parts, u32 count)
{
    __m128 lo = parts[0].lo, hi = parts[0].hi;
    for (u32 i = 1; i < count; ++i)
    {
        lo = _mm_min_ps(lo, parts[i].lo);
        hi = _mm_max_ps(hi, parts[i].hi);
    }
    const __m128 sign = _mm_set1_ps(-0.f);
    const __m128 farthest = _mm_max_ps(_mm_andnot_ps(sign, lo), _mm_andnot_ps(sign, hi));
    const __m128 margin = _mm_add_ps(_mm_mul_ps(farthest, _mm_set1_ps(1e-6f)), _mm_set1_ps(1e-6f));
    const __m128 origin = _mm_sub_ps(lo, margin);
    const __m128 step = _mm_mul_ps(_mm_sub_ps(_mm_add_ps(hi, margin), origin), _mm_set1_ps(1.000001f / 255.f));

    Node node;
    const Lanes from{origin}, by{step};
    for (u32 axis = 0; axis < 3; ++axis)
    {
        node.origin[axis] = from[axis];
        node.step[axis] = by[axis];
    }
    for (u32 i = 0; i < 4; ++i)
    {
        node.branch[i] = Node::none;
        alignas(16) int below[4]{}, above[4]{};
        if (i < count)
        {
            if (parts[i].count == 1)
                node.branch[i] = number(parts[i].items[0]) * 2 + 1;
            const __m128 b = _mm_div_ps(_mm_sub_ps(_mm_sub_ps(parts[i].lo, margin), origin), step);
            const __m128 a = _mm_div_ps(_mm_sub_ps(_mm_add_ps(parts[i].hi, margin), origin), step);
            const __m128i whole = _mm_cvttps_epi32(a);
            _mm_store_si128(reinterpret_cast<__m128i*>(below), _mm_cvttps_epi32(b));
            _mm_store_si128(reinterpret_cast<__m128i*>(above),
                _mm_sub_epi32(whole, _mm_castps_si128(_mm_cmplt_ps(_mm_cvtepi32_ps(whole), a))));
        }
        for (u32 axis = 0; axis < 3; ++axis)
        {
            node.lo[axis][i] = u8(std::clamp(below[axis], 0, 255));
            node.hi[axis][i] = u8(std::clamp(above[axis], 0, 255));
        }
    }
    return node;
}

// Adds the node of a part and everything below it, in the order of the tree.
void add(xr_vector<Node>& nodes, const Part& whole)
{
    Part parts[4];
    halve(whole, parts[0], parts[1]);
    u32 count = 2;
    for (; count < 4; ++count)
    {
        u32 largest = count;
        float most = -1.f;
        for (u32 i = 0; i < count; ++i)
        {
            if (parts[i].count < 2)
                continue;
            if (const float a = area(parts[i]); a > most)
            {
                most = a;
                largest = i;
            }
        }
        if (largest == count)
            break;
        std::move_backward(parts + largest + 1, parts + count, parts + count + 1);
        halve(parts[largest], parts[largest], parts[largest + 1]);
    }

    const size_t at = nodes.size();
    nodes.push_back(pack(parts, count));
    if (whole.count < kParallel)
    {
        for (u32 i = 0; i < count; ++i)
        {
            if (parts[i].count < 2)
                continue;
            nodes[at].branch[i] = u32(nodes.size()) * 2;
            add(nodes, parts[i]);
        }
        return;
    }

    xr_vector<Node> below[4];
    TaskScheduler->ForEachIndex("collision: tree", count, [&](size_t i) {
        if (parts[i].count > 1)
            add(below[i], parts[i]);
    });
    nodes.reserve(nodes.size() + below[0].size() + below[1].size() + below[2].size() + below[3].size());
    for (u32 i = 0; i < count; ++i)
    {
        if (parts[i].count < 2)
            continue;
        const u32 base = u32(nodes.size()) * 2;
        nodes[at].branch[i] = base;
        for (Node node : below[i])
        {
            for (u32& branch : node.branch)
                if (!(branch & 1))
                    branch += base;
            nodes.push_back(node);
        }
        below[i] = {};
    }
}
} // namespace

void Tree::build(const Fvector* verts, const TRI* tris, u32 count)
{
    VERIFY(count >= 2 && count < u32(1) << 31);
    const auto items = std::make_unique_for_overwrite<Item[]>(count);
    xr_parallel_for("collision: tree", TaskRange<u32>(0, count, kParallel), [&](const TaskRange<u32>& range) {
        const __m128 third = _mm_set1_ps(0.33333333333333333333f);
        const __m128 corner = _mm_castsi128_ps(_mm_setr_epi32(-1, -1, -1, 0));
        for (u32 i = range.begin(); i != range.end(); ++i)
        {
            const __m128 a = load(verts[tris[i].verts[0]]), b = load(verts[tris[i].verts[1]]), c = load(verts[tris[i].verts[2]]);
            const __m128 lo = _mm_min_ps(_mm_min_ps(a, b), c);
            items[i].lo = _mm_or_ps(_mm_and_ps(lo, corner), _mm_castsi128_ps(_mm_setr_epi32(0, 0, 0, int(i))));
            items[i].hi = _mm_max_ps(_mm_max_ps(a, b), c);
            items[i].mid = _mm_mul_ps(_mm_add_ps(_mm_add_ps(a, b), c), third);
        }
    });

    m_nodes = {};
    Part whole{.items = items.get(), .count = count};
    measure(whole);
    add(m_nodes, whole);
    m_nodes.shrink_to_fit();
}
} // namespace CDB

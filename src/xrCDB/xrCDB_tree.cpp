// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrCDB.h"
#include "xrCore/Threading/ParallelFor.hpp"

#include <bit>
#include <cstring>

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
    float area; // of the box, half its sides; less than nothing for one triangle, which is not cut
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

// The farther ones come first, each in the place of the first one that is not; their number.
template <int Axis>
u32 cut(Item* items, u32 count, __m128 center)
{
    constexpr int only = _MM_SHUFFLE(Axis, Axis, Axis, Axis);
    const __m128 middle = _mm_shuffle_ps(center, center, only);
    u32 first = 0;
    for (u32 begin = 0; begin < count; begin += 64)
    {
        const Item* const some = items + begin;
        const u32 last = std::min<u32>(count - begin, 64);
        u64 farther = 0;
        u32 i = 0;
        for (; i + 4 <= last; i += 4)
        {
            const __m128 mids = _mm_shuffle_ps(_mm_shuffle_ps(some[i].mid, some[i + 1].mid, only),
                _mm_shuffle_ps(some[i + 2].mid, some[i + 3].mid, only), _MM_SHUFFLE(2, 0, 2, 0));
            farther |= u64(_mm_movemask_ps(_mm_cmpgt_ps(mids, middle))) << i;
        }
        for (; i < last; ++i)
            farther |= u64(_mm_movemask_ps(_mm_cmpgt_ps(some[i].mid, center)) >> Axis & 1) << i;
        for (; farther; farther &= farther - 1)
            std::swap(items[begin + u32(std::countr_zero(farther))], items[first++]);
    }
    return first;
}

// The axis the centres are spread along the most, the first of equal ones.
ICF u32 widest(__m128 along)
{
    // By whether y is more than x, z more than x and z more than y.
    constexpr u8 axis[8]{0, 1, 2, 1, 0, 2, 2, 2};
    return axis[_mm_movemask_ps(_mm_cmpgt_ps(_mm_shuffle_ps(along, along, _MM_SHUFFLE(3, 2, 2, 1)),
                    _mm_shuffle_ps(along, along, _MM_SHUFFLE(3, 1, 0, 0)))) & 7];
}

// Measures a part and cuts it across the axis its triangles' centres are spread along the most, at the middle of its box,
// the farther ones first. The order of a query's answers is made here, and so are the sums' last bits: neither changes
// lightly.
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
    {
        part.area = -1.f;
        return;
    }
    const Lanes size{_mm_sub_ps(hi, lo)};
    part.area = size[0] * size[1] + size[1] * size[2] + size[2] * size[0];

    const __m128 mean = _mm_mul_ps(sum, _mm_set1_ps(1.f / float(count)));
    __m128 spread = _mm_setzero_ps();
    for (u32 i = 0; i < count; ++i)
    {
        const __m128 off = _mm_sub_ps(items[i].mid, mean);
        spread = _mm_add_ps(spread, _mm_mul_ps(off, off));
    }
    const __m128 center = _mm_mul_ps(_mm_add_ps(hi, lo), _mm_set1_ps(0.5f));
    u32 first = 0;
    if (part.depth < kDeepest)
        switch (widest(_mm_mul_ps(spread, _mm_set1_ps(1.f / float(count - 1)))))
        {
        case 0: first = cut<0>(items, count, center); break;
        case 1: first = cut<1>(items, count, center); break;
        default: first = cut<2>(items, count, center); break;
        }
    part.first = first && first < count ? first : count / 2;
}

// Into two measured parts, the first of which may lie where the whole does.
void halve(const Part& whole, Part& first, Part& second)
{
    Item* const items = whole.items;
    const u32 count = whole.count, cut_at = whole.first, depth = whole.depth + 1;
    first.items = items;
    first.count = cut_at;
    first.depth = depth;
    second.items = items + cut_at;
    second.count = count - cut_at;
    second.depth = depth;
    if (count >= kParallel)
        TaskScheduler->ForEachIndex("collision: tree", 2, [&](size_t which) { measure(which ? second : first); });
    else
    {
        measure(first);
        measure(second);
    }
}

// The parts' boxes on the node's grid, never smaller than they are: the margin is more than the arithmetic of a query
// loses. The branches that are nodes are filled in when those are made.
void pack(Node& node, const Part* parts, u32 count)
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

    const Lanes from{origin}, by{step};
    for (u32 axis = 0; axis < 3; ++axis)
    {
        node.origin[axis] = from[axis];
        node.step[axis] = by[axis];
    }
    node.there = (1u << count) - 1;
    __m128i below[Node::most]{}, above[Node::most]{};
    for (u32 i = 0; i < count; ++i)
    {
        node.branch[i] = number(parts[i].items[0]) * 2 + 1;
        const __m128 b = _mm_div_ps(_mm_sub_ps(_mm_sub_ps(parts[i].lo, margin), origin), step);
        const __m128 a = _mm_div_ps(_mm_sub_ps(_mm_add_ps(parts[i].hi, margin), origin), step);
        const __m128i whole = _mm_cvttps_epi32(a);
        below[i] = _mm_cvttps_epi32(b);
        above[i] = _mm_sub_epi32(whole, _mm_castps_si128(_mm_cmplt_ps(_mm_cvtepi32_ps(whole), a)));
    }
    // From 0 to 255, those of an axis together.
    const auto by_axis = [](u8 (&to)[3][Node::most], const __m128i (&of)[Node::most]) {
        const auto four = [](const __m128i* v) {
            const auto weave = [](__m128i w) { return _mm_unpacklo_epi8(w, _mm_srli_si128(w, 8)); };
            return weave(weave(_mm_packus_epi16(_mm_packs_epi32(v[0], v[1]), _mm_packs_epi32(v[2], v[3]))));
        };
        const __m128i first = four(of), last = four(of + 4);
        const __m128i xy = _mm_unpacklo_epi32(first, last), z = _mm_unpackhi_epi32(first, last);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(to[0]), xy);
        _mm_storel_epi64(reinterpret_cast<__m128i*>(to[2]), z);
    };
    by_axis(node.lo, below);
    by_axis(node.hi, above);
}

// Fills in the node of a part and adds everything below it: the nodes of one parent side by side, for a query mostly looks
// at several of them, and then what is below each.
void add(xr_vector<Node>& nodes, size_t at, const Part& whole)
{
    Part parts[Node::most];
    halve(whole, parts[0], parts[1]);
    u32 count = 2;
    for (; count < Node::most; ++count)
    {
        u32 largest = 0;
        for (u32 i = 1; i < count; ++i)
            largest = parts[i].area > parts[largest].area ? i : largest;
        if (parts[largest].count < 2)
            break;
        std::move_backward(parts + largest + 1, parts + count, parts + count + 1);
        halve(parts[largest], parts[largest], parts[largest + 1]);
    }

    pack(nodes[at], parts, count);
    const size_t first = nodes.size();
    size_t next = first;
    for (u32 i = 0; i < count; ++i)
        if (parts[i].count > 1)
            nodes[at].branch[i] = u32(next++) * 2;
    nodes.resize(next);
    if (whole.count < kParallel)
    {
        next = first;
        for (u32 i = 0; i < count; ++i)
            if (parts[i].count > 1)
                add(nodes, next++, parts[i]);
        return;
    }

    xr_vector<Node> below[Node::most];
    TaskScheduler->ForEachIndex("collision: tree", count, [&](size_t i) {
        if (parts[i].count < 2)
            return;
        below[i].reserve(parts[i].count / 4);
        below[i].resize(1);
        add(below[i], 0, parts[i]);
    });
    for (const xr_vector<Node>& part : below)
        next += part.empty() ? 0 : part.size() - 1;
    nodes.reserve(next);
    next = first;
    for (xr_vector<Node>& part : below)
    {
        if (part.empty())
            continue;
        const u32 base = u32(nodes.size() - 1) * 2;
        for (Node& node : part)
            for (u32& branch : node.branch)
                if (!(branch & 1))
                    branch += base;
        nodes[next++] = part[0];
        nodes.insert(nodes.end(), part.begin() + 1, part.end());
        part = {};
    }
}
} // namespace

static_assert(sizeof(TRI) == 16 && offsetof(TRI, verts) == 0, "The kernels read the triangles as numbers.");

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
    m_nodes.reserve(count / 4);
    Part whole{.items = items.get(), .count = count};
    measure(whole);
    m_nodes.resize(1);
    add(m_nodes, 0, whole);
    m_nodes.shrink_to_fit();
}
} // namespace CDB

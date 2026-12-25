// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Simd/Lanes.h"
#include "TreeWalk.h"

namespace simd::XR_LEVEL
{
using CDB::Node;
using Number = std::uint32_t;

constexpr Number WAITING = (CDB::kDeepest + 32) * (Node::most - 1) + Node::most;

// Eight numbers, one for every branch of a node.
#if XR_AVX2
using Eight = __m256;
XR_LANES Eight eight(float v) { return _mm256_set1_ps(v); }
XR_LANES Eight eight(const std::uint8_t* at)
{
    return _mm256_cvtepi32_ps(_mm256_cvtepu8_epi32(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(at))));
}
XR_LANES Eight along(Eight from, Eight by, Eight step) { return _mm256_add_ps(from, _mm256_mul_ps(by, step)); }
XR_LANES Eight scaled(Eight a, Eight b) { return _mm256_mul_ps(a, b); }
XR_LANES Eight least(Eight a, Eight b) { return _mm256_min_ps(a, b); }
XR_LANES Eight greatest(Eight a, Eight b) { return _mm256_max_ps(a, b); }
XR_LANES Number ordered(Eight a, Eight b, Eight c, Eight d, Eight e, Eight f) // a <= b, c <= d and e <= f
{
    return Number(_mm256_movemask_ps(_mm256_and_ps(
        _mm256_and_ps(_mm256_cmp_ps(a, b, _CMP_LE_OQ), _mm256_cmp_ps(c, d, _CMP_LE_OQ)), _mm256_cmp_ps(e, f, _CMP_LE_OQ))));
}
XR_LANES void store_eight(float* at, Eight v) { _mm256_storeu_ps(at, v); }
#else
struct Eight
{
    __m128 first, last;
};
XR_LANES Eight eight(float v) { return { _mm_set1_ps(v), _mm_set1_ps(v) }; }
XR_LANES Eight eight(const std::uint8_t* at)
{
    const __m128i zero = _mm_setzero_si128();
    const __m128i wide = _mm_unpacklo_epi8(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(at)), zero);
    return { _mm_cvtepi32_ps(_mm_unpacklo_epi16(wide, zero)), _mm_cvtepi32_ps(_mm_unpackhi_epi16(wide, zero)) };
}
XR_LANES Eight along(Eight from, Eight by, Eight step)
{
    return { _mm_add_ps(from.first, _mm_mul_ps(by.first, step.first)), _mm_add_ps(from.last, _mm_mul_ps(by.last, step.last)) };
}
XR_LANES Eight scaled(Eight a, Eight b) { return { _mm_mul_ps(a.first, b.first), _mm_mul_ps(a.last, b.last) }; }
XR_LANES Eight least(Eight a, Eight b) { return { _mm_min_ps(a.first, b.first), _mm_min_ps(a.last, b.last) }; }
XR_LANES Eight greatest(Eight a, Eight b) { return { _mm_max_ps(a.first, b.first), _mm_max_ps(a.last, b.last) }; }
XR_LANES Number ordered(Eight a, Eight b, Eight c, Eight d, Eight e, Eight f)
{
    const __m128 first =
        _mm_and_ps(_mm_and_ps(_mm_cmple_ps(a.first, b.first), _mm_cmple_ps(c.first, d.first)), _mm_cmple_ps(e.first, f.first));
    const __m128 last =
        _mm_and_ps(_mm_and_ps(_mm_cmple_ps(a.last, b.last), _mm_cmple_ps(c.last, d.last)), _mm_cmple_ps(e.last, f.last));
    return Number(_mm_movemask_ps(first) | _mm_movemask_ps(last) << 4);
}
XR_LANES void store_eight(float* at, Eight v)
{
    _mm_storeu_ps(at, v.first);
    _mm_storeu_ps(at + 4, v.last);
}
#endif

// For every set of branches their places from the last to the first, three bits each, and over them how many there are.
struct Sets
{
    Number of[256]{};
};
constexpr Sets sets_of()
{
    Sets sets;
    for (Number set = 0; set < 256; ++set)
    {
        Number count = 0;
        for (Number place = Node::most; place--;)
            if (set >> place & 1)
                sets.of[set] |= place << count++ * 3;
        sets.of[set] |= count << 24;
    }
    return sets;
}
constexpr Sets SETS = sets_of();

// What a branch leads to, asked for ahead: most of them are looked at soon.
XR_LANES void fetch(const Node* nodes, const Number (*triangles)[4], Number branch)
{
    if (branch & 1)
        _mm_prefetch(reinterpret_cast<const char*>(triangles + (branch >> 1)), _MM_HINT_T0);
    else
    {
        const char* const node = reinterpret_cast<const char*>(nodes + (branch >> 1));
        _mm_prefetch(node, _MM_HINT_T0);
        _mm_prefetch(node + 64, _MM_HINT_T0);
    }
}

struct Ray
{
    Eight start[3], inverse[3];
    std::size_t nearer[4], farther[4]; // where in a node the numbers of the sides are that it comes to first and last
};
XR_LANES Ray ray_of(const float* start, const float* inverse)
{
    Ray ray;
    for (int axis = 0; axis < 3; ++axis)
    {
        ray.start[axis] = eight(start[axis]);
        ray.inverse[axis] = eight(inverse[axis]);
        const std::size_t lo = offsetof(Node, lo) + axis * Node::most, hi = offsetof(Node, hi) + axis * Node::most;
        ray.nearer[axis] = inverse[axis] < 0.f ? hi : lo;
        ray.farther[axis] = inverse[axis] < 0.f ? lo : hi;
    }
    return ray;
}
// The branches met by bits; `enter` is where, negative from inside.
XR_LANES Number meet(const Ray& ray, const Node& node, Eight range, Eight& in)
{
    const std::uint8_t* const bytes = reinterpret_cast<const std::uint8_t*>(&node);
    Eight first[3], last[3];
    for (int axis = 0; axis < 3; ++axis)
    {
#if XR_AVX2
        const Eight from = _mm256_mul_ps(_mm256_sub_ps(eight(node.origin[axis]), ray.start[axis]), ray.inverse[axis]);
#else
        const __m128 origin = _mm_set1_ps(node.origin[axis]);
        const __m128 off = _mm_mul_ps(_mm_sub_ps(origin, ray.start[axis].first), ray.inverse[axis].first);
        const Eight from{ off, off };
#endif
        const Eight step = scaled(eight(node.step[axis]), ray.inverse[axis]);
        first[axis] = along(from, eight(bytes + ray.nearer[axis]), step);
        last[axis] = along(from, eight(bytes + ray.farther[axis]), step);
    }
    in = greatest(greatest(first[0], first[1]), first[2]);
    // (A little farther than computed: the rounding never opens a gap between two boxes.)
    const Eight out = scaled(least(least(last[0], last[1]), last[2]), eight(1.0000006f));
    return ordered(eight(0.f), out, in, out, in, range) & node.there;
}

struct Box
{
    Eight low[3], high[3];
};
XR_LANES Number meet(const Box& box, const Node& node)
{
    Number met = node.there;
    Eight low[3], high[3];
    for (int axis = 0; axis < 3; ++axis)
    {
        const Eight origin = eight(node.origin[axis]), step = eight(node.step[axis]);
        low[axis] = along(origin, eight(node.lo[axis]), step);
        high[axis] = along(origin, eight(node.hi[axis]), step);
    }
    met &= ordered(low[0], box.high[0], low[1], box.high[1], low[2], box.high[2]);
    return met & ordered(box.low[0], high[0], box.low[1], high[1], box.low[2], high[2]);
}

template <typename Look>
XR_LANES void walk(const Node* nodes, const Number (*triangles)[4], Number together, void* taker, CDB::TakeTriangles* take,
    const Look& look)
{
    Number waiting[WAITING], held[TreeWalkKernels::HELD];
    Number count = 0, holds = 0;
    for (Number branch = 0;;)
    {
        if (branch & 1)
        {
            held[holds++] = branch >> 1;
            if (holds == together)
            {
                if (!take(taker, held, holds))
                    return;
                holds = 0;
            }
        }
        else
        {
            // The first of them on top.
            const Node& node = nodes[branch >> 1];
            const Number set = SETS.of[look(node)];
#if XR_AVX2
            const __m256i shifts = _mm256_setr_epi32(0, 3, 6, 9, 12, 15, 18, 21);
            const __m256i places = _mm256_srlv_epi32(_mm256_set1_epi32(int(set)), shifts);
            const __m256i all = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(node.branch));
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(waiting + count), _mm256_permutevar8x32_epi32(all, places));
#else
            for (Number i = 0; i < Node::most; ++i)
                waiting[count + i] = node.branch[set >> i * 3 & 7];
#endif
            for (Number left = set >> 24; left; --left)
                fetch(nodes, triangles, waiting[count++]);
        }
        if (!count)
            break;
        branch = waiting[--count];
    }
    if (holds)
        take(taker, held, holds);
}

static void ray(const Node* nodes, const Number (*triangles)[4], const float* start, const float* inverse, float range,
    Number together, void* taker, CDB::TakeTriangles* take)
{
    const Ray way = ray_of(start, inverse);
    const Eight far_end = eight(range);
    walk(nodes, triangles, together, taker, take, [&](const Node& node) {
        Eight enter;
        return meet(way, node, far_end, enter);
    });
}

static void box(const Node* nodes, const Number (*triangles)[4], const float* low, const float* high, Number together,
    void* taker, CDB::TakeTriangles* take)
{
    Box asked;
    for (int axis = 0; axis < 3; ++axis)
    {
        asked.low[axis] = eight(low[axis]);
        asked.high[axis] = eight(high[axis]);
    }
    walk(nodes, triangles, together, taker, take, [&](const Node& node) { return meet(asked, node); });
}

static void nearest(const Node* nodes, const Number (*triangles)[4], const float* start, const float* inverse, float range,
    void* taker, CDB::TakeNearest* take)
{
    struct Branch
    {
        Number number;
        float enter;
    };
    const Ray way = ray_of(start, inverse);
    Branch waiting[WAITING];
    Number count = 0;
    for (Number branch = 0;;)
    {
        if (branch & 1)
            range = take(taker, branch >> 1);
        else
        {
            const Node& node = nodes[branch >> 1];
            Eight enter;
            Number set = SETS.of[meet(way, node, eight(range), enter)];
            float at[Node::most];
            store_eight(at, enter);
            const Number base = count;
            for (Number left = set >> 24; left; --left, set >>= 3)
            {
                const Branch next{ node.branch[set & 7], at[set & 7] };
                Number place = count++;
                for (; place > base && waiting[place - 1].enter < next.enter; --place)
                    waiting[place] = waiting[place - 1];
                waiting[place] = next;
                fetch(nodes, triangles, next.number);
            }
        }
        do
        {
            if (!count)
                return;
            --count;
        } while (waiting[count].enter > range);
        branch = waiting[count].number;
    }
}

const TreeWalkKernels tree_walk{ ray, box, nearest };
} // namespace simd::XR_LEVEL

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "SpatialIndex.h"

#include "Frustum.h"
#include "ISpatial.h"

#include <algorithm>
#include <bit>
#include <emmintrin.h>
#include <limits>
#include <vector>

namespace
{
constexpr u32 LANES = 8;
constexpr u32 FILLED = 7; // lanes of a block after a layout: the last one is for a newcomer
constexpr u32 MAX_LEVELS = 10;
constexpr float INF = std::numeric_limits<float>::infinity();
constexpr float NAN_ = std::numeric_limits<float>::quiet_NaN();

// How far a box is drawn past what it holds, so that a walker does not touch it every frame.
constexpr float MARGIN = 0.25f;

// Of every thing that has a place, beside the bits of its owner: a question of every thing asks for it, and an empty lane
// answers no question.
constexpr u32 PLACED = 1u << 31;

struct Wide
{
    __m128 a, b;

    Wide() = default;
    ICF Wide(__m128 a_, __m128 b_) : a(a_), b(b_) {}
    ICF Wide(float v) : a(_mm_set1_ps(v)), b(a) {}
    ICF explicit Wide(const float (&v)[LANES]) : a(_mm_load_ps(v)), b(_mm_load_ps(v + 4)) {}

    ICF friend Wide operator+(const Wide& x, const Wide& y) { return {_mm_add_ps(x.a, y.a), _mm_add_ps(x.b, y.b)}; }
    ICF friend Wide operator-(const Wide& x, const Wide& y) { return {_mm_sub_ps(x.a, y.a), _mm_sub_ps(x.b, y.b)}; }
    ICF friend Wide operator*(const Wide& x, const Wide& y) { return {_mm_mul_ps(x.a, y.a), _mm_mul_ps(x.b, y.b)}; }
    ICF friend Wide operator&(const Wide& x, const Wide& y) { return {_mm_and_ps(x.a, y.a), _mm_and_ps(x.b, y.b)}; }
    ICF friend Wide operator|(const Wide& x, const Wide& y) { return {_mm_or_ps(x.a, y.a), _mm_or_ps(x.b, y.b)}; }
    ICF friend Wide operator<(const Wide& x, const Wide& y) { return {_mm_cmplt_ps(x.a, y.a), _mm_cmplt_ps(x.b, y.b)}; }
    ICF friend Wide operator<=(const Wide& x, const Wide& y) { return {_mm_cmple_ps(x.a, y.a), _mm_cmple_ps(x.b, y.b)}; }
    ICF friend Wide operator>(const Wide& x, const Wide& y) { return y < x; }
    ICF friend Wide operator>=(const Wide& x, const Wide& y) { return y <= x; }

    // The second operand where one of them is no number.
    ICF friend Wide lesser(const Wide& x, const Wide& y) { return {_mm_min_ps(x.a, y.a), _mm_min_ps(x.b, y.b)}; }
    ICF friend Wide greater(const Wide& x, const Wide& y) { return {_mm_max_ps(x.a, y.a), _mm_max_ps(x.b, y.b)}; }
    ICF friend Wide root(const Wide& x) { return {_mm_sqrt_ps(x.a), _mm_sqrt_ps(x.b)}; }

    ICF u32 mask() const { return u32(_mm_movemask_ps(a)) | u32(_mm_movemask_ps(b)) << 4; }
    ICF void store(float (&to)[LANES]) const { _mm_store_ps(to, a), _mm_store_ps(to + 4, b); }
};

// Lanes whose bits hold all of `wanted`, and lanes that hold any of it.
ICF u32 lanes_with(const u32 (&bits)[LANES], u32 wanted, u32 compared)
{
    const __m128i want = _mm_set1_epi32(int(wanted)), same = _mm_set1_epi32(int(compared));
    const __m128i a = _mm_cmpeq_epi32(_mm_and_si128(_mm_load_si128((const __m128i*)bits), want), same);
    const __m128i b = _mm_cmpeq_epi32(_mm_and_si128(_mm_load_si128((const __m128i*)(bits + 4)), want), same);
    return u32(_mm_movemask_ps(_mm_castsi128_ps(a))) | u32(_mm_movemask_ps(_mm_castsi128_ps(b))) << 4;
}
ICF u32 lanes_with_all(const u32 (&bits)[LANES], u32 all_of) { return lanes_with(bits, all_of, all_of); }
ICF u32 lanes_with_any(const u32 (&bits)[LANES], u32 any_of) { return ~lanes_with(bits, any_of, 0) & 0xff; }

ICF float least(const Wide& v)
{
    __m128 m = _mm_min_ps(v.a, v.b);
    m = _mm_min_ps(m, _mm_movehl_ps(m, m));
    return _mm_cvtss_f32(_mm_min_ss(m, _mm_shuffle_ps(m, m, 1)));
}
ICF float greatest(const Wide& v)
{
    __m128 m = _mm_max_ps(v.a, v.b);
    m = _mm_max_ps(m, _mm_movehl_ps(m, m));
    return _mm_cvtss_f32(_mm_max_ss(m, _mm_shuffle_ps(m, m, 1)));
}

struct Bounds
{
    float lo[3]{INF, INF, INF}, hi[3]{-INF, -INF, -INF};
    u32 type{};

    float area() const
    {
        const float x = hi[0] - lo[0], y = hi[1] - lo[1], z = hi[2] - lo[2];
        return x >= 0.f ? std::min(x * y + y * z + z * x, 1e12f) : 0.f;
    }
};

// Eight things. An empty lane is of no type and at no place, which fails every test.
struct alignas(64) Things
{
    float at[3][LANES];
    float radius[LANES];
    u32 type[LANES];
    u32 item[LANES];

    Things()
    {
        for (u32 lane = 0; lane < LANES; ++lane)
            clear(lane);
    }
    void clear(u32 lane)
    {
        at[0][lane] = at[1][lane] = at[2][lane] = radius[lane] = NAN_;
        type[lane] = 0;
        item[lane] = SpatialIndex::None;
    }
    void set(u32 lane, const Fsphere& sphere)
    {
        at[0][lane] = sphere.P.x;
        at[1][lane] = sphere.P.y;
        at[2][lane] = sphere.P.z;
        radius[lane] = sphere.R;
    }
    // The lanes nothing lies in.
    u32 room() const { return lanes_with(item, ~0u, SpatialIndex::None); }
    Fsphere sphere(u32 lane) const { return {{at[0][lane], at[1][lane], at[2][lane]}, radius[lane]}; }
    Bounds bounds() const
    {
        Bounds result;
        const Wide r(radius);
        for (u32 axis = 0; axis < 3; ++axis)
        {
            const Wide c(at[axis]);
            result.lo[axis] = least(lesser(c - r, INF)) - MARGIN;
            result.hi[axis] = greatest(greater(c + r, -INF)) + MARGIN;
        }
        for (const u32 bits : type)
            result.type |= bits;
        return result;
    }
};
static_assert(sizeof(Things) == 192);

// The boxes of eight blocks of the level below. An empty lane holds nothing and is of no type.
struct alignas(64) Boxes
{
    float lo[3][LANES], hi[3][LANES];
    u32 type[LANES];
    u32 to_whole_lines[LANES];

    Boxes()
    {
        for (u32 lane = 0; lane < LANES; ++lane)
            set(lane, {});
    }
    void set(u32 lane, const Bounds& bounds)
    {
        for (u32 axis = 0; axis < 3; ++axis)
        {
            lo[axis][lane] = bounds.lo[axis];
            hi[axis][lane] = bounds.hi[axis];
        }
        type[lane] = bounds.type;
    }
    Bounds get(u32 lane) const
    {
        return {{lo[0][lane], lo[1][lane], lo[2][lane]}, {hi[0][lane], hi[1][lane], hi[2][lane]}, type[lane]};
    }
    bool holds(u32 lane, const Bounds& b) const
    {
        return lo[0][lane] <= b.lo[0] && lo[1][lane] <= b.lo[1] && lo[2][lane] <= b.lo[2] && hi[0][lane] >= b.hi[0] &&
            hi[1][lane] >= b.hi[1] && hi[2][lane] >= b.hi[2] && !(b.type & ~type[lane]);
    }
    void extend(u32 lane, const Bounds& b)
    {
        for (u32 axis = 0; axis < 3; ++axis)
        {
            lo[axis][lane] = std::min(lo[axis][lane], b.lo[axis]);
            hi[axis][lane] = std::max(hi[axis][lane], b.hi[axis]);
        }
        type[lane] |= b.type;
    }
    // By how much the areas of the boxes grow when they come to hold `b`.
    void growth(const Bounds& b, float (&by)[LANES]) const
    {
        Wide before[3], after[3];
        for (u32 axis = 0; axis < 3; ++axis)
        {
            const Wide l(lo[axis]), h(hi[axis]);
            before[axis] = greater(h - l, 0.f);
            after[axis] = greater(h, b.hi[axis]) - lesser(l, b.lo[axis]);
        }
        const auto area = [](const Wide (&side)[3]) { return side[0] * side[1] + side[1] * side[2] + side[2] * side[0]; };
        (area(after) - area(before)).store(by);
    }
    Bounds bounds() const
    {
        Bounds result;
        for (u32 axis = 0; axis < 3; ++axis)
        {
            result.lo[axis] = least(Wide(lo[axis]));
            result.hi[axis] = greatest(Wide(hi[axis]));
        }
        for (const u32 bits : type)
            result.type |= bits;
        return result;
    }
};
static_assert(sizeof(Boxes) == 256);

ICF Bounds bounds_of(const Fsphere& s, u32 type)
{
    return {{s.P.x - s.R, s.P.y - s.R, s.P.z - s.R}, {s.P.x + s.R, s.P.y + s.R, s.P.z + s.R}, type};
}

// A thing between two layouts.
struct Loose
{
    float at[3];
    float radius;
    u32 type;
    u32 item;
};

// Sorts so that the things of a block, of eight blocks, of sixty-four... are one neighbourhood: halves along the longest
// side, cut where the blocks of the level end.
void gather(Loose* first, u32 count)
{
    while (count > FILLED)
    {
        u32 run = FILLED;
        while (run * LANES < count)
            run *= LANES;
        const u32 half = run * (((count + run - 1) / run + 1) / 2);

        float lo[3]{INF, INF, INF}, hi[3]{-INF, -INF, -INF};
        for (u32 i = 0; i < count; ++i)
        {
            for (u32 axis = 0; axis < 3; ++axis)
            {
                lo[axis] = std::min(lo[axis], first[i].at[axis]);
                hi[axis] = std::max(hi[axis], first[i].at[axis]);
            }
        }
        u32 longest = 0;
        for (u32 axis = 1; axis < 3; ++axis)
        {
            if (hi[axis] - lo[axis] > hi[longest] - lo[longest])
                longest = axis;
        }
        std::nth_element(first, first + half, first + count, [longest](const Loose& a, const Loose& b) {
            return a.at[longest] != b.at[longest] ? a.at[longest] < b.at[longest] : a.item < b.item;
        });
        gather(first + half, count - half);
        count = half;
    }
}

// The numbers a query found, handed out in ascending order: a bit a thing, and a bit for every word that has any.
class Marks
{
    xr_vector<u64> m_words, m_heads;
    size_t m_count{};

public:
    void prepare(size_t items)
    {
        const size_t words = (items + 63) / 64;
        if (m_words.size() < words)
        {
            m_words.resize(words);
            m_heads.resize((words + 63) / 64);
        }
    }
    ICF void add(u32 item)
    {
        m_words[item >> 6] |= u64(1) << (item & 63);
        m_heads[item >> 12] |= u64(1) << ((item >> 6) & 63);
        ++m_count;
    }
    size_t count() const { return m_count; }
    template <typename Take>
    void drain(Take&& take)
    {
        for (size_t head = 0; m_count; ++head)
        {
            for (u64 words = std::exchange(m_heads[head], 0); words; words &= words - 1)
            {
                const size_t word = head * 64 + std::countr_zero(words);
                for (u64 bits = std::exchange(m_words[word], 0); bits; bits &= bits - 1, --m_count)
                    take(u32(word * 64 + std::countr_zero(bits)));
            }
        }
    }
};
thread_local Marks t_marks;

// The questions. `boxes` answers which of eight boxes may hold what is asked for, `things` which of eight things are it.
// `Rest` is what is left to test below a box.
struct BoxQuery
{
    struct Rest
    {
    };

    Wide lo[3], hi[3];
    u32 any_of;

    ICF u32 touching(const Wide (&l)[3], const Wide (&h)[3]) const
    {
        return ((l[0] <= hi[0]) & (h[0] >= lo[0]) & (l[1] <= hi[1]) & (h[1] >= lo[1]) & (l[2] <= hi[2]) & (h[2] >= lo[2])).mask();
    }
    Rest whole() const { return {}; }
    ICF u32 boxes(const Boxes& block, Rest, Rest (&)[LANES]) const
    {
        const Wide l[3]{Wide(block.lo[0]), Wide(block.lo[1]), Wide(block.lo[2])};
        const Wide h[3]{Wide(block.hi[0]), Wide(block.hi[1]), Wide(block.hi[2])};
        return touching(l, h) & lanes_with_any(block.type, any_of);
    }
    ICF u32 things(const Things& block, Rest) const
    {
        const Wide x(block.at[0]), y(block.at[1]), z(block.at[2]), r(block.radius);
        return touching({x - r, y - r, z - r}, {x + r, y + r, z + r}) & lanes_with_any(block.type, any_of);
    }
};

struct RayQuery
{
    struct Rest
    {
    };

    Wide start[3], dir[3], inverse[3];
    Wide range, square, inverse_square; // of the range
    // Far along a ray the arithmetic of a sphere's test is good to a hundredth of a per cent of the way.
    Wide slack;
    u32 all_of;

    Rest whole() const { return {}; }
    ICF u32 boxes(const Boxes& block, Rest, Rest (&)[LANES]) const
    {
        Wide enters(-INF), leaves(INF);
        for (u32 axis = 0; axis < 3; ++axis)
        {
            const Wide a = (Wide(block.lo[axis]) - slack - start[axis]) * inverse[axis];
            const Wide b = (Wide(block.hi[axis]) + slack - start[axis]) * inverse[axis];
            // The infinity stands second on purpose: a ray in the plane of a side gives no number there.
            enters = greater(enters, lesser(greater(a, -INF), greater(b, -INF)));
            leaves = lesser(leaves, greater(lesser(a, INF), lesser(b, INF)));
        }
        return ((leaves >= Wide(0.f)) & (leaves >= enters) & (enters <= range)).mask() & lanes_with_all(block.type, all_of);
    }
    // Fsphere::intersect, eight at once and in its order of operations.
    ICF u32 things(const Things& block, Wide& enters) const
    {
        const Wide x = start[0] - Wide(block.at[0]), y = start[1] - Wide(block.at[1]), z = start[2] - Wide(block.at[2]);
        const Wide r(block.radius);
        const Wide b = (x * dir[0] + y * dir[1] + z * dir[2]) * range;
        const Wide c = x * x + y * y + z * z - r * r;
        const Wide discriminant = b * b - square * c;
        const Wide zero(0.f);
        const Wide side = root(greater(discriminant, zero));
        const Wide leaves = range * (side - b) * inverse_square;
        enters = range * (zero - b - side) * inverse_square;
        const Wide outside = (enters >= zero) & (enters < range);
        const Wide inside = (enters < zero) & (leaves >= zero);
        return ((discriminant >= zero) & (outside | inside)).mask() & lanes_with_all(block.type, all_of);
    }
    ICF u32 things(const Things& block, Rest) const
    {
        Wide enters;
        return things(block, enters);
    }
};

RayQuery ray_query(u32 all_of, const Fvector& start, const Fvector& dir, float range)
{
    const float square = range * range;
    return {{start.x, start.y, start.z}, {dir.x, dir.y, dir.z}, {1.f / dir.x, 1.f / dir.y, 1.f / dir.z}, range, square,
        1.f / square, 0.05f + 1e-3f * std::min(range, 5000.f), all_of | PLACED};
}

struct FrustumQuery
{
    using Rest = u32; // the planes that cut the box

    struct Plane
    {
        Wide n[3], d;
        // The arithmetic of a corner and of a centre may differ in the last bits.
        Wide slack;
        bool negative[3];
    };
    Plane planes[FRUSTUM_MAXPLANES];
    u32 all;
    u32 any_of;

    Rest whole() const { return all; }
    ICF u32 boxes(const Boxes& block, Rest rest, Rest (&below)[LANES]) const
    {
        u32 hits = lanes_with_any(block.type, any_of);
        u32 clear[FRUSTUM_MAXPLANES];
        for (u32 left = rest; left && hits; left &= left - 1)
        {
            const u32 index = std::countr_zero(left);
            const Plane& plane = planes[index];
            Wide nearest = plane.d, furthest = plane.d;
            for (u32 axis = 0; axis < 3; ++axis)
            {
                const Wide lo(block.lo[axis]), hi(block.hi[axis]);
                nearest = nearest + plane.n[axis] * (plane.negative[axis] ? hi : lo);
                furthest = furthest + plane.n[axis] * (plane.negative[axis] ? lo : hi);
            }
            hits &= (nearest <= plane.slack).mask();
            clear[index] = (furthest + plane.slack <= Wide(0.f)).mask();
        }
        for (u32 lanes = hits; lanes; lanes &= lanes - 1)
        {
            const u32 lane = std::countr_zero(lanes);
            u32 cut = rest;
            for (u32 left = rest; left; left &= left - 1)
            {
                const u32 index = std::countr_zero(left);
                cut &= ~(((clear[index] >> lane) & 1) << index);
            }
            below[lane] = cut;
        }
        return hits;
    }
    ICF u32 things(const Things& block, Rest rest) const
    {
        const Wide x(block.at[0]), y(block.at[1]), z(block.at[2]), r(block.radius);
        u32 hits = lanes_with_any(block.type, any_of);
        for (; rest && hits; rest &= rest - 1)
        {
            const Plane& plane = planes[std::countr_zero(rest)];
            hits &= (plane.n[0] * x + plane.n[1] * y + plane.n[2] * z + plane.d <= r).mask();
        }
        return hits;
    }
};
} // namespace

struct SpatialIndex::Tree
{
    xr_vector<Things> things;
    xr_vector<Boxes> levels[MAX_LEVELS]; // the first over the blocks of things; the last in use is one block
    u32 height{};
    u32 held{}; // things
    u32 laid_out{}; // blocks after the last layout; those after them are of newcomers no box was near to
    float area{}, laid_out_area{}; // of the boxes over the things
    float reach{INF}; // a box may grow by this much for a newcomer
    xr_vector<u64> moved; // a bit a block of things, since the last update
    bool changed{};

    void touch(u32 block)
    {
        if (moved.size() <= block / 64)
            moved.resize(block / 64 + 1);
        moved[block / 64] |= u64(1) << (block % 64);
        changed = true;
    }

    // The boxes over a block come to hold `bounds`.
    void cover(u32 block, Bounds bounds)
    {
        for (u32 level = 0; level < height; ++level)
        {
            const u32 lane = block % LANES;
            block /= LANES;
            auto& boxes = levels[level];
            if (block == boxes.size())
                boxes.emplace_back();
            if (boxes[block].holds(lane, bounds))
                return;
            if (!level)
            {
                for (u32 axis = 0; axis < 3; ++axis)
                {
                    bounds.lo[axis] -= MARGIN;
                    bounds.hi[axis] += MARGIN;
                }
                area -= boxes[block].get(lane).area();
            }
            boxes[block].extend(lane, bounds);
            if (!level)
                area += boxes[block].get(lane).area();
        }
        if (!height || levels[height - 1].size() > 1)
            raise();
    }

    // The lane for a newcomer: down to where the boxes grow least by it, else at the end.
    u32 room_for(const Bounds& bounds)
    {
        u32 block = 0;
        alignas(16) float by[LANES];
        for (u32 level = height; level--;)
        {
            const u32 first = block * LANES, below = u32(level ? levels[level - 1].size() : things.size());
            u32 best = None;
            levels[level][block].growth(bounds, by);
            for (u32 lane = 0; lane < std::min(LANES, below - first); ++lane)
            {
                if ((level || things[first + lane].room()) && (best == None || by[lane] < by[best]))
                    best = lane;
            }
            if (best == None)
                break;
            block = first + best;
            if (!level && !(by[best] > reach + bounds.area()))
                return block * LANES + std::countr_zero(things[block].room());
        }
        // Before the first layout everything comes here, eight to a block.
        if (laid_out || things.empty() || !things.back().room())
            things.emplace_back();
        return u32(things.size() - 1) * LANES + std::countr_zero(things.back().room());
    }

    // Whether the thing would tear its block apart there.
    bool jumps(u32 block, const Bounds& bounds) const
    {
        const Boxes& boxes = levels[0][block / LANES];
        if (boxes.holds(block % LANES, bounds))
            return false;
        Bounds grown = boxes.get(block % LANES);
        const float before = grown.area();
        for (u32 axis = 0; axis < 3; ++axis)
        {
            grown.lo[axis] = std::min(grown.lo[axis], bounds.lo[axis]);
            grown.hi[axis] = std::max(grown.hi[axis], bounds.hi[axis]);
        }
        return grown.area() - before > reach + bounds.area();
    }

    // Another level over the last.
    void raise()
    {
        R_ASSERT(height < MAX_LEVELS);
        auto& boxes = levels[height];
        const u32 below = u32(height ? levels[height - 1].size() : things.size());
        boxes.assign((below + LANES - 1) / LANES, {});
        for (u32 i = 0; i < below; ++i)
        {
            const Bounds bounds = height ? levels[height - 1][i].bounds() : things[i].bounds();
            boxes[i / LANES].set(i % LANES, bounds);
            if (!height)
                area += bounds.area();
        }
        ++height;
    }

    void build()
    {
        for (auto& level : levels)
            level.clear();
        height = 0;
        area = 0.f;
        if (!things.empty())
        {
            do
                raise();
            while (levels[height - 1].size() > 1);
        }
        laid_out = u32(things.size());
        laid_out_area = area;
        reach = laid_out ? 2.f * area / float(laid_out) : INF;
        std::fill(moved.begin(), moved.end(), 0);
        changed = false;
    }

    // Draws the boxes over what has moved back to what they hold.
    void refit(xr_vector<u32>& blocks)
    {
        blocks.clear();
        for (u32 word = 0; word < moved.size(); ++word)
        {
            for (u64 bits = std::exchange(moved[word], 0); bits; bits &= bits - 1)
                blocks.push_back(word * 64 + std::countr_zero(bits));
        }
        for (u32 level = 0; level < height; ++level)
        {
            size_t parents = 0;
            for (const u32 block : blocks)
            {
                Boxes& boxes = levels[level][block / LANES];
                const Bounds bounds = level ? levels[level - 1][block].bounds() : things[block].bounds();
                if (!level)
                    area += bounds.area() - boxes.get(block % LANES).area();
                boxes.set(block % LANES, bounds);
                if (!parents || blocks[parents - 1] != block / LANES)
                    blocks[parents++] = block / LANES;
            }
            blocks.resize(parents);
        }
        changed = false;
    }

    bool worn() const
    {
        const u32 blocks = u32(things.size());
        return blocks > laid_out + std::max(8u, laid_out / 4) || (blocks > 8 && held < blocks * LANES / 3) ||
            area > laid_out_area * 1.5f + 1000.f;
    }
};

struct SpatialIndex::Workspace
{
    xr_vector<u32> blocks;
    xr_vector<Loose> loose;
    xr_vector<Loose> strays;
};

SpatialIndex::SpatialIndex(pcstr name) : m_trees(std::make_unique<Tree[]>(Kinds)), m_workspace(std::make_unique<Workspace>())
{
    xr_strcpy(m_name, name);
}
SpatialIndex::~SpatialIndex() = default;

SpatialIndex::Kind SpatialIndex::kind_of(float radius, u32 type)
{
    if (type & (STYPE_LIGHTSOURCE | STYPE_LIGHTSOURCEHEMI))
        return Lights;
    if (radius > 12.f)
        return Large;
    const bool passing = (type & (STYPE_RENDERABLE | STYPE_COLLIDEABLE)) == STYPE_RENDERABLE; // an effect
    return passing || (type & STYPE_REACTTOSOUND) ? Lively : Still;
}

void SpatialIndex::place(Item item, const Fsphere& sphere)
{
    const u32 type = m_entries[item].type;
    const Kind kind = kind_of(sphere.R, type);
    Tree& tree = m_trees[kind];
    const Bounds bounds = bounds_of(sphere, type);
    const u32 slot = tree.room_for(bounds);
    const u32 block = slot / LANES, lane = slot % LANES;
    Things& things = tree.things[block];
    things.set(lane, sphere);
    things.type[lane] = type;
    things.item[lane] = item;
    m_entries[item].slot = slot;
    m_entries[item].kind = kind;
    ++tree.held;
    tree.touch(block);
    tree.cover(block, bounds);
}

void SpatialIndex::displace(Item item)
{
    const u32 slot = std::exchange(m_entries[item].slot, None);
    if (slot == None)
        return;
    Tree& tree = m_trees[m_entries[item].kind];
    tree.things[slot / LANES].clear(slot % LANES);
    --tree.held;
    tree.touch(slot / LANES);
}

SpatialIndex::Item SpatialIndex::insert(ISpatial* owner, const Fsphere& sphere, u32 type)
{
    std::unique_lock lock(m_lock);
    Item item;
    if (m_free.empty())
    {
        item = Item(m_entries.size());
        m_entries.emplace_back();
    }
    else
    {
        item = m_free.back();
        m_free.pop_back();
    }
    m_entries[item] = {owner, None, type | PLACED, Still};
    if (_valid(sphere.P) && _valid(sphere.R))
        place(item, sphere);
    return item;
}

bool SpatialIndex::move(Item item, const Fsphere& sphere)
{
    if (!_valid(sphere.P) || !_valid(sphere.R))
        return false;
    std::unique_lock lock(m_lock);
    const Entry& entry = m_entries[item];
    if (entry.slot == None)
    {
        place(item, sphere);
        return true;
    }
    Tree& tree = m_trees[entry.kind];
    const u32 block = entry.slot / LANES;
    const Bounds bounds = bounds_of(sphere, entry.type);
    if (tree.jumps(block, bounds))
    {
        displace(item);
        place(item, sphere);
        return true;
    }
    tree.things[block].set(entry.slot % LANES, sphere);
    tree.touch(block);
    tree.cover(block, bounds);
    return true;
}

void SpatialIndex::retype(Item item, u32 type)
{
    type |= PLACED;
    std::unique_lock lock(m_lock);
    Entry& entry = m_entries[item];
    entry.type = type;
    if (entry.slot == None)
        return;
    Tree& tree = m_trees[entry.kind];
    const u32 block = entry.slot / LANES, lane = entry.slot % LANES;
    Things& things = tree.things[block];
    const Fsphere sphere = things.sphere(lane);
    if (kind_of(sphere.R, type) != entry.kind)
    {
        displace(item);
        place(item, sphere);
        return;
    }
    things.type[lane] = type;
    tree.touch(block);
    tree.cover(block, bounds_of(sphere, type));
}

bool SpatialIndex::place_of(Item item, Fsphere& sphere) const
{
    std::shared_lock lock(m_lock);
    const Entry& entry = m_entries[item];
    if (entry.slot == None)
        return false;
    sphere = m_trees[entry.kind].things[entry.slot / LANES].sphere(entry.slot % LANES);
    return true;
}

void SpatialIndex::remove(Item item)
{
    std::unique_lock lock(m_lock);
    displace(item);
    m_entries[item].owner = nullptr;
    m_free.push_back(item);
}

void SpatialIndex::lay_out(Kind kind)
{
    Tree& tree = m_trees[kind];
    auto& [blocks, loose, strays] = *m_workspace;
    loose.clear();
    strays.clear();
    for (const Things& block : tree.things)
    {
        for (u32 lane = 0; lane < LANES; ++lane)
        {
            if (block.item[lane] == None)
                continue;
            // (An effect is born as a point and may grow over a yard.)
            auto& to = kind_of(block.radius[lane], block.type[lane]) == kind ? loose : strays;
            to.push_back({{block.at[0][lane], block.at[1][lane], block.at[2][lane]}, block.radius[lane], block.type[lane], block.item[lane]});
        }
    }
    gather(loose.data(), u32(loose.size()));

    tree.things.clear();
    tree.things.resize((loose.size() + FILLED - 1) / FILLED);
    tree.held = u32(loose.size());
    for (u32 i = 0; i < tree.held; ++i)
    {
        const Loose& thing = loose[i];
        const u32 at = i / FILLED, lane = i % FILLED;
        Things& block = tree.things[at];
        block.set(lane, {{thing.at[0], thing.at[1], thing.at[2]}, thing.radius});
        block.type[lane] = thing.type;
        block.item[lane] = thing.item;
        m_entries[thing.item].slot = at * LANES + lane;
    }
    tree.build();
    for (const Loose& thing : strays)
        place(thing.item, {{thing.at[0], thing.at[1], thing.at[2]}, thing.radius});
    ++m_layouts;
}

void SpatialIndex::update()
{
    std::unique_lock lock(m_lock);
    for (u8 kind = 0; kind < Kinds; ++kind)
    {
        Tree& tree = m_trees[kind];
        if (!tree.changed)
            continue;
        tree.refit(m_workspace->blocks);
        if (tree.worn())
            lay_out(Kind(kind));
    }
}

template <typename Query, typename Take>
void SpatialIndex::visit(const Query& query, Take&& take) const
{
    struct Step
    {
        u32 block;
        u32 level;
        typename Query::Rest rest;
    };

    for (u32 kind = 0; kind < Kinds; ++kind)
    {
        const Tree& tree = m_trees[kind];
        if (!tree.height)
            continue;
        Step steps[MAX_LEVELS * LANES];
        u32 count = 0;
        steps[count++] = {0, tree.height - 1, query.whole()};
        while (count)
        {
            const Step step = steps[--count];
            typename Query::Rest below[LANES];
            for (u32 lanes = query.boxes(tree.levels[step.level][step.block], step.rest, below); lanes; lanes &= lanes - 1)
            {
                const u32 lane = std::countr_zero(lanes);
                const u32 child = step.block * LANES + lane;
                if (step.level)
                    steps[count++] = {child, step.level - 1, below[lane]};
                else
                    take(tree.things[child], below[lane]);
            }
        }
    }
}

template <typename Query>
void SpatialIndex::walk(Found found, const Query& query) const
{
    Marks& marks = t_marks;
    std::shared_lock lock(m_lock);
    marks.prepare(m_entries.size());
    visit(query, [&](const Things& things, const typename Query::Rest& rest) {
        for (u32 hits = query.things(things, rest); hits; hits &= hits - 1)
            marks.add(things.item[std::countr_zero(hits)]);
    });
    ISpatial** next = found.sized(u32(marks.count()));
    marks.drain([&](u32 item) { *next++ = m_entries[item].owner; });
}

void SpatialIndex::q_box(Found found, u32 any_of, const Fvector& center, const Fvector& half_size) const
{
    Fvector lo, hi;
    lo.sub(center, half_size);
    hi.add(center, half_size);
    walk(found, BoxQuery{{lo.x, lo.y, lo.z}, {hi.x, hi.y, hi.z}, any_of});
}

void SpatialIndex::q_sphere(Found found, u32 any_of, const Fvector& center, float radius) const
{
    q_box(found, any_of, center, {radius, radius, radius});
}

void SpatialIndex::q_ray(Found found, u32 all_of, const Fvector& start, const Fvector& dir, float range) const
{
    walk(found, ray_query(all_of, start, dir, range));
}

void SpatialIndex::q_ray(xr_vector<Met>& met, u32 all_of, const Fvector& start, const Fvector& dir, float range) const
{
    met.clear();
    const RayQuery query = ray_query(all_of, start, dir, range);
    {
        std::shared_lock lock(m_lock);
        visit(query, [&](const Things& things, RayQuery::Rest) {
            Wide enters;
            const u32 found = query.things(things, enters);
            if (!found)
                return;
            alignas(16) float at[LANES];
            greater(enters, 0.f).store(at);
            for (u32 hits = found; hits; hits &= hits - 1)
            {
                const u32 lane = std::countr_zero(hits), item = things.item[lane];
                met.push_back({m_entries[item].owner, at[lane], item});
            }
        });
    }
    std::ranges::sort(met, [](const Met& a, const Met& b) { return a.at != b.at ? a.at < b.at : a.item < b.item; });
}

void SpatialIndex::q_frustum(Found found, u32 any_of, const CFrustum& frustum) const
{
    FrustumQuery query;
    query.all = frustum.getMask();
    query.any_of = any_of;
    for (u32 i = 0; i < frustum.p_count; ++i)
    {
        const Fplane& plane = frustum.planes[i];
        query.planes[i] = {{plane.n.x, plane.n.y, plane.n.z}, plane.d, 0.02f + 2e-6f * _abs(plane.d),
            {plane.n.x < 0.f, plane.n.y < 0.f, plane.n.z < 0.f}};
    }
    walk(found, query);
}

SpatialIndex::Counts SpatialIndex::counts() const
{
    std::shared_lock lock(m_lock);
    Counts result{0, 0, m_layouts};
    for (u32 kind = 0; kind < Kinds; ++kind)
    {
        result.things += m_trees[kind].held;
        result.blocks += u32(m_trees[kind].things.size());
    }
    return result;
}

bool SpatialIndex::consistent() const
{
    std::shared_lock lock(m_lock);
    size_t placed = 0;
    for (u32 kind = 0; kind < Kinds; ++kind)
    {
        const Tree& tree = m_trees[kind];
        const size_t before = placed;
        for (u32 slot = 0; slot < tree.things.size() * LANES; ++slot)
        {
            const Things& block = tree.things[slot / LANES];
            const u32 lane = slot % LANES, item = block.item[lane];
            if (item == None)
                continue;
            if (item >= m_entries.size() || m_entries[item].slot != slot || m_entries[item].kind != kind || !m_entries[item].owner)
                return false;
            const Bounds bounds = bounds_of({{block.at[0][lane], block.at[1][lane], block.at[2][lane]}, block.radius[lane]}, block.type[lane]);
            for (u32 level = 0, at = slot / LANES; level < tree.height; ++level, at /= LANES)
            {
                if (at / LANES >= tree.levels[level].size() || !tree.levels[level][at / LANES].holds(at % LANES, bounds))
                    return false;
            }
            ++placed;
        }
        if (tree.held != placed - before || (tree.height && tree.levels[tree.height - 1].size() != 1))
            return false;
    }
    return placed == size_t(std::ranges::count_if(m_entries, [](const Entry& entry) { return entry.slot != None; }));
}

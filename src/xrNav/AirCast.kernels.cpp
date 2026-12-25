// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Simd/Lanes.h"
#include "AirCast.h"

// The test of a triangle against a box of Schwarz and Seidel (2010): the box meets the triangle's plane, and in each of the
// three projections it lies on the inner side of every edge. Four voxels along x by four along z are looked at together, floor
// after floor; what is seen of them from above holds for every floor.

namespace simd::XR_LEVEL
{
using Nav::AirCastGrid;
using Index = std::int32_t;

constexpr Index SIDE = AirCastGrid::SIDE;
constexpr Index TILE = 4;
constexpr Index PARTS = TILE * TILE / LANES; // registers to a tile, whose voxels go along x first

XR_LANES __m128 yzx(__m128 v) { return _mm_shuffle_ps(v, v, _MM_SHUFFLE(3, 0, 2, 1)); }
XR_LANES __m128 zxy(__m128 v) { return _mm_shuffle_ps(v, v, _MM_SHUFFLE(3, 1, 0, 2)); }
XR_LANES __m128 magnitude(__m128 v) { return _mm_andnot_ps(_mm_set1_ps(-0.f), v); }
XR_LANES float magnitude(float v) { return _mm_cvtss_f32(magnitude(_mm_set_ss(v))); }
XR_LANES __m128i ceiling(__m128 v)
{
    const __m128i whole = _mm_cvttps_epi32(v);
    return _mm_sub_epi32(whole, _mm_castps_si128(_mm_cmplt_ps(_mm_cvtepi32_ps(whole), v)));
}
XR_LANES __m128i flooring(__m128 v)
{
    const __m128i whole = _mm_cvttps_epi32(v);
    return _mm_add_epi32(whole, _mm_castps_si128(_mm_cmplt_ps(v, _mm_cvtepi32_ps(whole))));
}
XR_LANES Index lesser(Index a, Index b) { return a < b ? a : b; }
XR_LANES Index greater(Index a, Index b) { return a < b ? b : a; }

// The three edges in the projection along an axis: `u * (the coordinate after it) + v * (the one after that) + rest` is the
// side of an edge a point is on, less what the box reaches.
struct Edges
{
    float u[4], v[4], rest[4];
};

struct Triangle
{
    Edges edges[3]; // by the axis they are seen along
    float corner[4];
    float slope_u, slope_v; // of its plane over the two axes after the one it is seen along best
    float reach; // of the box from its middle to the plane
    Index first[4], last[4]; // the voxels round it
};

// Four places along an axis, a bit for each that is on the inner side of all three edges.
struct Four
{
    __m128 along[3], across[3], rest[3];
};
XR_LANES void prepare(Four& four, __m128 centres, const float* along, const float* across, const float* rest)
{
    for (int edge = 0; edge < 3; ++edge)
    {
        four.along[edge] = _mm_mul_ps(_mm_set1_ps(along[edge]), centres);
        four.across[edge] = _mm_set1_ps(across[edge]);
        four.rest[edge] = _mm_set1_ps(rest[edge]);
    }
}
XR_LANES std::uint32_t look(const Four& four, __m128 across)
{
    __m128 least = _mm_add_ps(_mm_add_ps(four.along[0], _mm_mul_ps(four.across[0], across)), four.rest[0]);
    for (int edge = 1; edge < 3; ++edge)
        least = _mm_min_ps(least, _mm_add_ps(_mm_add_ps(four.along[edge], _mm_mul_ps(four.across[edge], across)), four.rest[edge]));
    return std::uint32_t(_mm_movemask_ps(_mm_cmpge_ps(least, _mm_setzero_ps())));
}

// A bit of four to the whole row of a tile.
constexpr std::uint16_t ROWS[16]{ 0x0000, 0x000f, 0x00f0, 0x00ff, 0x0f00, 0x0f0f, 0x0ff0, 0x0fff, 0xf000, 0xf00f, 0xf0f0, 0xf0ff,
    0xff00, 0xff0f, 0xfff0, 0xffff };

XR_LANES std::uint32_t between(const F (&low)[PARTS], const F (&high)[PARTS], const F (&at)[PARTS])
{
    std::uint32_t met = 0;
    for (Index part = 0; part < PARTS; ++part)
        met |= bits(m_and(less_equal(low[part], at[part]), less_equal(at[part], high[part]))) << part * LANES;
    return met;
}

// The bits from `first` to `last` of four that begin at `at`.
XR_LANES std::uint32_t clip(Index first, Index last, Index at)
{
    return (15u << greater(first - at, 0)) & (15u >> greater(at + TILE - 1 - last, 0));
}

template <int DEPTH>
XR_LANES void fill(const Triangle& t, std::uint64_t* rows)
{
    constexpr int U = (DEPTH + 1) % 3, V = (DEPTH + 2) % 3;
    const __m128 half = _mm_set1_ps(.5f), steps = _mm_setr_ps(0.f, 1.f, 2.f, 3.f);
    const F slope_u = all(t.slope_u), slope_v = all(t.slope_v), reach = all(t.reach), to_middle = all(.5f);
    alignas(64) static constexpr float ALONG_X[16]{ 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3 };
    alignas(64) static constexpr float ALONG_Z[16]{ 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3 };

    for (Index tile_z = t.first[2]; tile_z <= t.last[2]; tile_z += TILE)
        for (Index tile_x = t.first[0]; tile_x <= t.last[0]; tile_x += TILE)
        {
            const Index left = lesser(tile_x, SIDE - TILE), near_row = lesser(tile_z, SIDE - TILE);
            F at[3][PARTS], centre[3][PARTS];
            std::uint32_t seen = 0;
            for (Index part = 0; part < PARTS; ++part)
            {
                at[0][part] = all(float(left)) + load(ALONG_X + part * LANES);
                at[2][part] = all(float(near_row)) + load(ALONG_Z + part * LANES);
                centre[0][part] = at[0][part] + to_middle;
                centre[2][part] = at[2][part] + to_middle;
                const auto side = [&](int edge) {
                    return all(t.edges[1].u[edge]) * centre[2][part] + all(t.edges[1].v[edge]) * centre[0][part] +
                        all(t.edges[1].rest[edge]);
                };
                seen |= bits(less_equal(all(0.f), smaller(smaller(side(0), side(1)), side(2)))) << part * LANES;
            }
            seen &= clip(t.first[0], t.last[0], left) * 0x1111 & ROWS[clip(t.first[2], t.last[2], near_row)];
            if (!seen)
                continue;

            const __m128 row_x = _mm_add_ps(_mm_add_ps(_mm_set1_ps(float(left)), steps), half);
            const __m128 row_z = _mm_add_ps(_mm_add_ps(_mm_set1_ps(float(near_row)), steps), half);
            Four before, beside;
            prepare(before, row_x, t.edges[2].u, t.edges[2].v, t.edges[2].rest);
            prepare(beside, row_z, t.edges[0].v, t.edges[0].u, t.edges[0].rest);

            // How far the plane is along its axis, less half a voxel: what is the same on every floor.
            Index bottom = t.first[1], top = t.last[1];
            F low[PARTS], high[PARTS], over_u[PARTS], over_v[PARTS];
            for (Index part = 0; part < PARTS; ++part)
            {
                if constexpr (U != 1)
                    over_u[part] = slope_u * (centre[U][part] - all(t.corner[U]));
                if constexpr (V != 1)
                    over_v[part] = slope_v * (centre[V][part] - all(t.corner[V]));
            }
            const auto lay = [&] {
                for (Index part = 0; part < PARTS; ++part)
                {
                    const F middle = all(t.corner[DEPTH]) + over_u[part] + over_v[part] - to_middle;
                    low[part] = middle - reach;
                    high[part] = middle + reach;
                }
            };
            if constexpr (DEPTH == 1)
            {
                lay();
                if (top - bottom >= TILE)
                {
                    alignas(64) float lows[16], highs[16];
                    for (Index part = 0; part < PARTS; ++part)
                    {
                        store(lows + part * LANES, low[part]);
                        store(highs + part * LANES, high[part]);
                    }
                    // The plane is at its lowest and its highest in a corner.
                    const __m128 lowest = _mm_setr_ps(lows[0], lows[3], lows[12], lows[15]);
                    const __m128 highest = _mm_setr_ps(highs[0], highs[3], highs[12], highs[15]);
                    const __m128 least = _mm_min_ps(lowest, _mm_movehl_ps(lowest, lowest));
                    const __m128 most = _mm_max_ps(highest, _mm_movehl_ps(highest, highest));
                    bottom = greater(bottom, _mm_cvtsi128_si32(ceiling(_mm_min_ss(least, _mm_shuffle_ps(least, least, 1)))));
                    top = lesser(top, _mm_cvtsi128_si32(flooring(_mm_max_ss(most, _mm_shuffle_ps(most, most, 1)))));
                }
            }
            for (Index y = bottom; y <= top; ++y)
            {
                const float centre_y = float(y) + .5f;
                const __m128 across = _mm_set1_ps(centre_y);
                std::uint32_t met = seen & look(before, across) * 0x1111 & ROWS[look(beside, across)];
                if constexpr (DEPTH == 1)
                {
                    F floor[PARTS];
                    for (F& part : floor)
                        part = all(float(y));
                    met &= between(low, high, floor);
                }
                else
                {
                    const F over = all((DEPTH == 2 ? t.slope_v : t.slope_u) * (centre_y - t.corner[1]));
                    for (Index part = 0; part < PARTS; ++part)
                        (DEPTH == 2 ? over_v : over_u)[part] = over;
                    lay();
                    met &= between(low, high, at[DEPTH]);
                }
                std::uint64_t* const row = rows + std::size_t(y) * SIDE + near_row;
                for (Index z = 0; z < TILE; ++z)
                    row[z] |= std::uint64_t(met >> z * TILE & 15) << left;
            }
        }
}

XR_LANES void cast(const float* triangle, const AirCastGrid& grid, __m128 corner, __m128 half, __m128i top, std::uint64_t* rows)
{
    const __m128 voxel = _mm_set1_ps(grid.voxel), end = _mm_loadu_ps(triangle + 5);
    const __m128 c0 = _mm_div_ps(_mm_sub_ps(_mm_loadu_ps(triangle), corner), voxel);
    const __m128 c1 = _mm_div_ps(_mm_sub_ps(_mm_loadu_ps(triangle + 3), corner), voxel);
    const __m128 c2 = _mm_div_ps(_mm_sub_ps(_mm_shuffle_ps(end, end, _MM_SHUFFLE(3, 3, 2, 1)), corner), voxel);

    const __m128 low = _mm_min_ps(_mm_min_ps(c0, c1), c2), high = _mm_max_ps(_mm_max_ps(c0, c1), c2), to_middle = _mm_set1_ps(.5f);
    __m128i from = ceiling(_mm_sub_ps(_mm_sub_ps(low, to_middle), half));
    from = _mm_andnot_si128(_mm_srai_epi32(from, 31), from);
    __m128i to = flooring(_mm_add_ps(_mm_sub_ps(high, to_middle), half));
    const __m128i over = _mm_cmpgt_epi32(to, top);
    to = _mm_or_si128(_mm_and_si128(over, top), _mm_andnot_si128(over, to));
    if (_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(from, to))) & 7)
        return;

    const __m128 e0 = _mm_sub_ps(c1, c0), e1 = _mm_sub_ps(c2, c1);
    const __m128 across = _mm_sub_ps(_mm_mul_ps(yzx(e0), zxy(e1)), _mm_mul_ps(zxy(e0), yzx(e1)));
    alignas(16) float normal[4], reach_of[4];
    _mm_store_ps(normal, across);
    const float nx = magnitude(normal[0]), ny = magnitude(normal[1]), nz = magnitude(normal[2]);
    const int depth = nx > ny ? (nx > nz ? 0 : 2) : (ny > nz ? 1 : 2);
    // One without an area adds nothing to its neighbours.
    if (magnitude(normal[depth]) < 1e-9f)
        return;

    Triangle t;
    _mm_storeu_ps(t.corner, c0);
    _mm_store_ps(reach_of, half);
    _mm_storeu_si128(reinterpret_cast<__m128i*>(t.first), from);
    _mm_storeu_si128(reinterpret_cast<__m128i*>(t.last), to);

    // By the axis the numbers of the three corners, and of the edges that begin at them.
    __m128 place[4]{ c0, c1, c2, _mm_setzero_ps() }, edge[3];
    _MM_TRANSPOSE4_PS(place[0], place[1], place[2], place[3]);
    for (int axis = 0; axis < 3; ++axis)
        edge[axis] = _mm_sub_ps(yzx(place[axis]), place[axis]);
    const __m128 sign = _mm_set1_ps(-0.f);
    for (int axis = 0; axis < 3; ++axis)
    {
        const int u = (axis + 1) % 3, v = (axis + 2) % 3;
        const __m128 turn = _mm_and_ps(_mm_cmplt_ps(_mm_set1_ps(normal[axis]), _mm_setzero_ps()), sign);
        const __m128 by_u = _mm_xor_ps(edge[v], _mm_xor_ps(turn, sign)), by_v = _mm_xor_ps(edge[u], turn);
        const __m128 reach = _mm_add_ps(
            _mm_mul_ps(magnitude(by_u), _mm_set1_ps(reach_of[u])), _mm_mul_ps(magnitude(by_v), _mm_set1_ps(reach_of[v])));
        _mm_storeu_ps(t.edges[axis].u, by_u);
        _mm_storeu_ps(t.edges[axis].v, by_v);
        _mm_storeu_ps(t.edges[axis].rest, _mm_sub_ps(_mm_sub_ps(reach, _mm_mul_ps(by_u, place[u])), _mm_mul_ps(by_v, place[v])));
    }

    const int u = (depth + 1) % 3, v = (depth + 2) % 3;
    t.slope_u = -normal[u] / normal[depth];
    t.slope_v = -normal[v] / normal[depth];
    t.reach = magnitude(t.slope_u) * reach_of[u] + magnitude(t.slope_v) * reach_of[v] + reach_of[depth];
    if (depth == 1)
        fill<1>(t, rows);
    else if (depth == 0)
        fill<0>(t, rows);
    else
        fill<2>(t, rows);
}

static void add(const float* triangles, std::size_t count, const AirCastGrid& grid, std::uint64_t* rows)
{
    const __m128 corner = _mm_setr_ps(grid.corner[0], grid.corner[1], grid.corner[2], 0.f);
    const __m128 half = _mm_setr_ps(grid.half[0], grid.half[1], grid.half[2], 0.f);
    const __m128i top = _mm_setr_epi32(SIDE - 1, grid.height - 1, SIDE - 1, 0);
    for (const float* const end = triangles + count * 9; triangles != end; triangles += 9)
        cast(triangles, grid, corner, half, top, rows);
}

const AirCastKernels air_cast{ add };
} // namespace simd::XR_LEVEL

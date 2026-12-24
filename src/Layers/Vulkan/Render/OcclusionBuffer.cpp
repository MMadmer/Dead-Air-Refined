// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "OcclusionBuffer.h"

#include "xrCore/Threading/ParallelFor.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <emmintrin.h>

namespace xray::render
{
namespace
{
constexpr u32 NOBODY = u32(-1);
// Pixels. What the floats of an edge may be wrong by lies far within it.
constexpr float EDGE_SLACK = 1.f / 512.f;
// What a question's own transform may be wrong by: pixels and depth.
constexpr float ASKED_SLACK = 1.f / 32.f;
constexpr float DEPTH_SLACK = 0x1p-20f;
// A triangle so steep has its farthest depth all over.
constexpr double STEEPEST = 1. / 16.;
// More triangles than this round one pixel are not gone over.
constexpr u32 MOST_TOGETHER = 32;
// How many triangles a job takes.
constexpr u32 TRIANGLES_A_JOB = 256;

struct Run
{
    int from, to;
};

// The pixels of a row that lie at least `depth` inside every edge.
Run run_inside(const __m128 row, const __m128 per_across, const float depth, const float last)
{
    const __m128 bound = _mm_mul_ps(_mm_sub_ps(_mm_set1_ps(depth), row), per_across);
    const __m128 opens = _mm_cmpgt_ps(per_across, _mm_setzero_ps());
    __m128 from = _mm_and_ps(opens, bound);
    __m128 to = _mm_or_ps(_mm_andnot_ps(opens, bound), _mm_and_ps(opens, _mm_set1_ps(last)));
    from = _mm_max_ps(from, _mm_movehl_ps(from, from));
    from = _mm_max_ss(from, _mm_shuffle_ps(from, from, _MM_SHUFFLE(1, 1, 1, 1)));
    to = _mm_min_ps(to, _mm_movehl_ps(to, to));
    to = _mm_min_ss(to, _mm_shuffle_ps(to, to, _MM_SHUFFLE(1, 1, 1, 1)));

    // Neither is below zero, and the first may lie behind the last.
    const float first = std::clamp(_mm_cvtss_f32(from), 0.f, last + 1.f);
    const float end = std::min(_mm_cvtss_f32(to), last);
    if (!(first <= end))
        return {1, 0};
    const int whole = int(first);
    return {whole + (float(whole) < first), int(end)};
}

int pixel_of(const float at, const int count) { return at > 0.f ? (at < float(count - 1) ? int(at) : count - 1) : 0; }
} // namespace

OcclusionMesh::OcclusionMesh(xr_vector<Fvector> points, xr_vector<Triangle> triangles)
    : m_points(std::move(points)), m_triangles(std::move(triangles))
{
    struct Edge
    {
        u64 between;
        u32 id;
    };
    xr_vector<Edge> edges;
    edges.reserve(m_triangles.size() * 3);
    m_planes.reserve(m_triangles.size());
    for (const Triangle& triangle : m_triangles)
    {
        const auto& [a, b, c] = triangle.corner;
        m_planes.emplace_back().build(m_points[a], m_points[b], m_points[c]);
        for (const auto& [from, to] : {std::minmax(a, b), std::minmax(b, c), std::minmax(c, a)})
            edges.push_back({u64(from) << 32 | to, u32(edges.size())});
    }
    std::sort(edges.begin(), edges.end(),
        [](const Edge& a, const Edge& b) { return a.between != b.between ? a.between < b.between : a.id < b.id; });

    m_along.resize(edges.size());
    for (size_t begin = 0, end = 0; begin != edges.size(); begin = end)
    {
        while (end != edges.size() && edges[end].between == edges[begin].between)
            ++end;
        for (size_t i = begin; i != end; ++i)
            m_along[edges[i].id] = edges[i + 1 == end ? begin : i + 1].id;
    }
}

OcclusionBuffer::OcclusionBuffer()
{
    std::fill_n(&m_depth[0][0], WIDTH * HEIGHT, 1.f);
    std::fill_n(&m_tiles[0][0], COLUMNS * ROWS, 1.f);
}

void OcclusionBuffer::draw(const OcclusionMesh& mesh, const Fmatrix& to_screen, const Fvector& eye)
{
    const u32 count = u32(mesh.m_triangles.size());
    m_drawn.resize(count);
    m_sides.resize(count);
    xr_parallel_for("occlusion: place", TaskRange<u32>(0, count, TRIANGLES_A_JOB), [&](const TaskRange<u32>& part) {
        for (u32 i = part.begin(); i != part.end(); ++i)
            m_sides[i] = place(mesh, i, to_screen, eye);
    });

    // The nearest first: what they hide costs those behind them one comparison a pixel.
    m_order.clear();
    for (u32 i = 0; i != count; ++i)
        if (m_sides[i] != Side::None)
            m_order.push_back(u64(std::bit_cast<u32>(m_drawn[i].nearest)) << 32 | i);
    std::sort(m_order.begin(), m_order.end());
    const u32 shown = triangles_drawn();
    xr_parallel_for("occlusion: join", TaskRange<u32>(0, shown, TRIANGLES_A_JOB), [&](const TaskRange<u32>& part) {
        for (u32 i = part.begin(); i != part.end(); ++i)
            join(mesh, u32(m_order[i]));
    });

    u32 next[ROWS]{};
    const auto for_rows = [this](const u64 key, const auto& function) {
        const Drawn& drawn = m_drawn[u32(key)];
        for (int row = drawn.top / TILE; row <= drawn.bottom / TILE; ++row)
            function(row);
    };
    for (const u64 key : m_order)
        for_rows(key, [&](const int row) { ++next[row]; });
    for (int row = 0; row != ROWS; ++row)
    {
        m_row_begin[row + 1] = m_row_begin[row] + next[row];
        next[row] = m_row_begin[row];
    }
    m_in_rows.resize(m_row_begin[ROWS]);
    for (const u64 key : m_order)
        for_rows(key, [&](const int row) { m_in_rows[next[row]++] = u32(key); });

    // A row of tiles is a job, unless there is next to nothing to draw.
    xr_parallel_for("occlusion: draw", TaskRange<int>(0, ROWS, shown < 16 ? ROWS : 1), [&](const TaskRange<int>& part) {
        for (int row = part.begin(); row != part.end(); ++row)
            draw_tiles(row);
    });
}

// Everything that has to be exact is counted in doubles: a triangle that passes the eye reaches thousands of screens far.
OcclusionBuffer::Side OcclusionBuffer::place(
    const OcclusionMesh& mesh, const u32 triangle, const Fmatrix& to_screen, const Fvector& eye)
{
    const OcclusionMesh::Triangle& source = mesh.m_triangles[triangle];
    if (!source.two_sided && !(mesh.m_planes[triangle].classify(eye) > 0.f))
        return Side::None;

    struct Corner
    {
        double x, y, z, w;
    };
    Corner corners[3];
    for (u32 i = 0; i != 3; ++i)
    {
        const Fvector& p = mesh.m_points[source.corner[i]];
        const Fmatrix& m = to_screen;
        corners[i] = {double(p.x) * m.i.x + double(p.y) * m.j.x + double(p.z) * m.k.x + m.c.x,
            double(p.x) * m.i.y + double(p.y) * m.j.y + double(p.z) * m.k.y + m.c.y,
            double(p.x) * m.i.z + double(p.y) * m.j.z + double(p.z) * m.k.z + m.c.z,
            double(p.x) * m._14_ + double(p.y) * m._24_ + double(p.z) * m._34_ + m._44_};
    }

    // What the near plane leaves, every corner with the edge that begins there.
    Corner cut[4];
    u32 edge[4];
    u32 count = 0;
    for (u32 i = 0; i != 3; ++i)
    {
        const Corner& at = corners[i];
        const Corner& next = corners[(i + 1) % 3];
        const bool in = at.z >= 0.;
        if (in)
        {
            cut[count] = at;
            edge[count++] = triangle * 3 + i;
        }
        if (in != (next.z >= 0.))
        {
            // From the side that is seen, whichever way the edge runs: its other triangle is cut at the same place.
            const Corner& seen = in ? at : next;
            const Corner& behind = in ? next : at;
            const double share = seen.z / (seen.z - behind.z);
            cut[count] = {seen.x + (behind.x - seen.x) * share, seen.y + (behind.y - seen.y) * share, 0.,
                seen.w + (behind.w - seen.w) * share};
            edge[count++] = in ? NOBODY : triangle * 3 + i;
        }
    }
    if (count < 3)
        return Side::None;

    double x[4], y[4], z[4];
    for (u32 i = 0; i != count; ++i)
    {
        if (!(cut[i].w > 0.))
            return Side::None;
        const double by = 1. / cut[i].w;
        x[i] = cut[i].x * by * WIDTH;
        y[i] = cut[i].y * by * HEIGHT;
        z[i] = cut[i].z * by;
    }
    const auto [low_x, high_x] = std::minmax_element(x, x + count);
    const auto [low_y, high_y] = std::minmax_element(y, y + count);
    const auto [low_z, high_z] = std::minmax_element(z, z + count);
    // One that ends at the border still fills the pixels there together with its neighbour.
    if (*high_x < -1. || *high_y < -1. || *low_x > WIDTH + 1. || *low_y > HEIGHT + 1. || *low_z >= 1.)
        return Side::None;

    // The normal over the screen and the depth; its third part is twice the area.
    double normal_x = 0., normal_y = 0., area = 0.;
    for (u32 i = 1; i + 1 < count; ++i)
    {
        const double ax = x[i] - x[0], ay = y[i] - y[0], az = z[i] - z[0];
        const double bx = x[i + 1] - x[0], by = y[i + 1] - y[0], bz = z[i + 1] - z[0];
        normal_x += ay * bz - az * by;
        normal_y += az * bx - ax * bz;
        area += ax * by - ay * bx;
    }
    const double reach = std::max(*high_x - *low_x, *high_y - *low_y);
    if (!(std::abs(area) > 1e-7 + reach * reach * 1e-10))
        return Side::None;
    const double turn = area > 0. ? 1. : -1.;

    Drawn& drawn = m_drawn[triangle];
    drawn.left = s16(std::clamp(*low_x, 0., WIDTH - 1.));
    drawn.right = s16(std::clamp(*high_x, 0., WIDTH - 1.));
    drawn.top = s16(std::clamp(*low_y, 0., HEIGHT - 1.));
    drawn.bottom = s16(std::clamp(*high_y, 0., HEIGHT - 1.));
    const double middle_x = drawn.left + 0.5, middle_y = drawn.top + 0.5;

    constexpr float UP = 0x1p-22f; // four steps of a float below one
    drawn.nearest = std::max(float(*low_z), 0.f);
    drawn.farthest = float(*high_z) + UP;
    const double depth_across = -normal_x / area, depth_down = -normal_y / area;
    const double slope = std::abs(depth_across) + std::abs(depth_down);
    if (slope < STEEPEST)
    {
        u32 closest = 0;
        for (u32 i = 1; i != count; ++i)
            if (std::abs(x[i] - middle_x) + std::abs(y[i] - middle_y) <
                std::abs(x[closest] - middle_x) + std::abs(y[closest] - middle_y))
                closest = i;
        drawn.depth = float(z[closest] + depth_across * (middle_x - x[closest]) + depth_down * (middle_y - y[closest]) +
            slope * 0.5 + UP * (1. + slope * WIDTH));
        drawn.depth_across = float(depth_across);
        drawn.depth_down = float(depth_down);
    }
    else
    {
        drawn.depth = drawn.farthest;
        drawn.depth_across = drawn.depth_down = 0.f;
    }

    // An edge that lies along the rows leans by nothing that shows, so that every edge bounds a row.
    constexpr double LEAST_ACROSS = 1e-6;
    for (u32 i = 0; i != 4; ++i)
    {
        // An edge that is not there has everything inside.
        double across = LEAST_ACROSS, down = 0., inside = 1e9;
        drawn.beyond[i] = NOBODY;
        if (i < count)
        {
            const u32 next = (i + 1) % count;
            const double run_x = x[next] - x[i], run_y = y[next] - y[i];
            const double length = std::abs(run_x) + std::abs(run_y);
            if (length > 1e-9)
            {
                across = -run_y * turn / length;
                down = run_x * turn / length;
                inside = across * (middle_x - x[i]) + down * (middle_y - y[i]);
                if (std::abs(across) < LEAST_ACROSS)
                    across = LEAST_ACROSS;
                drawn.beyond[i] = edge[i];
            }
            drawn.low_x[i] = float(std::min(x[i], x[next]));
            drawn.low_y[i] = float(std::min(y[i], y[next]));
            drawn.high_x[i] = float(std::max(x[i], x[next]));
            drawn.high_y[i] = float(std::max(y[i], y[next]));
        }
        else
            drawn.low_x[i] = drawn.low_y[i] = drawn.high_x[i] = drawn.high_y[i] = 0.f;
        drawn.across[i] = float(across);
        drawn.down[i] = float(down);
        drawn.inside[i] = float(inside);
        drawn.per_across[i] = float(1. / across);
    }
    return turn > 0. ? Side::Left : Side::Right;
}

// Names behind every edge a drawn triangle that lies on its other side: of a fold both lie on the same one.
void OcclusionBuffer::join(const OcclusionMesh& mesh, const u32 triangle)
{
    const auto begins = [&](const u32 edge) { return mesh.m_triangles[edge / 3].corner[edge % 3]; };
    for (u32& beyond : m_drawn[triangle].beyond)
    {
        const u32 edge = beyond;
        beyond = NOBODY;
        if (edge == NOBODY)
            continue;
        for (u32 other = mesh.m_along[edge]; other != edge; other = mesh.m_along[other])
        {
            const Side side = m_sides[other / 3];
            const bool against = begins(other) != begins(edge);
            if (side != Side::None && (side == m_sides[triangle]) == against)
            {
                beyond = other / 3;
                break;
            }
        }
    }
}

void OcclusionBuffer::draw_tiles(const int row)
{
    const int top = row * TILE;
    std::fill_n(m_depth[top], WIDTH * TILE, 1.f);
    for (u32 i = m_row_begin[row]; i != m_row_begin[row + 1]; ++i)
        draw_rows(m_in_rows[i], top, top + TILE - 1);

    for (int column = 0; column != COLUMNS; ++column)
    {
        __m128 farthest = _mm_setzero_ps();
        for (int y = top; y != top + TILE; ++y)
        {
            const float* const pixels = m_depth[y] + column * TILE;
            farthest = _mm_max_ps(farthest, _mm_max_ps(_mm_loadu_ps(pixels), _mm_loadu_ps(pixels + 4)));
        }
        farthest = _mm_max_ps(farthest, _mm_movehl_ps(farthest, farthest));
        farthest = _mm_max_ss(farthest, _mm_shuffle_ps(farthest, farthest, _MM_SHUFFLE(1, 1, 1, 1)));
        m_tiles[row][column] = _mm_cvtss_f32(farthest);
    }
}

void OcclusionBuffer::draw_rows(const u32 triangle, const int from, const int to)
{
    const Drawn& drawn = m_drawn[triangle];
    const __m128 down = _mm_loadu_ps(drawn.down);
    const __m128 inside = _mm_loadu_ps(drawn.inside);
    const __m128 per_across = _mm_loadu_ps(drawn.per_across);
    const float last = float(drawn.right - drawn.left);
    const int end = std::min<int>(to, drawn.bottom);
    for (int y = std::max<int>(from, drawn.top); y <= end; ++y)
    {
        const float below = float(y - drawn.top);
        const __m128 row = _mm_add_ps(_mm_mul_ps(down, _mm_set1_ps(below)), inside);
        // The pixels whose middle it has: of a full one somebody has it. Those it fills alone are among them.
        const Run middles = run_inside(row, per_across, -EDGE_SLACK, last);
        if (middles.from > middles.to)
            continue;
        Run alone = run_inside(row, per_across, 0.5f + EDGE_SLACK, last);
        if (alone.from > alone.to)
            alone = {middles.to + 1, middles.to};

        float* const pixels = m_depth[y] + drawn.left;
        const float depth = drawn.depth + drawn.depth_down * below;
        const auto together = [&](const int x) {
            const float own = std::min(depth + drawn.depth_across * float(x), drawn.farthest);
            if (own < pixels[x])
                pixels[x] = fill_together(triangle, drawn.left + x, y, pixels[x]);
        };
        for (int x = middles.from; x < alone.from; ++x)
            together(x);

        int x = alone.from;
        const __m128 depths = _mm_set1_ps(depth);
        const __m128 across = _mm_set1_ps(drawn.depth_across);
        const __m128 farthest = _mm_set1_ps(drawn.farthest);
        __m128 at = _mm_add_ps(_mm_set1_ps(float(x)), _mm_setr_ps(0.f, 1.f, 2.f, 3.f));
        for (; x + 3 <= alone.to; x += 4)
        {
            const __m128 own = _mm_min_ps(_mm_add_ps(depths, _mm_mul_ps(across, at)), farthest);
            _mm_storeu_ps(pixels + x, _mm_min_ps(_mm_loadu_ps(pixels + x), own));
            at = _mm_add_ps(at, _mm_set1_ps(4.f));
        }
        for (; x <= alone.to; ++x)
            pixels[x] = std::min(pixels[x], std::min(depth + drawn.depth_across * float(x), drawn.farthest));

        for (x = alone.to + 1; x <= middles.to; ++x)
            together(x);
    }
}

// The depth of a pixel that several triangles fill, or what it has. From the one that has the middle of the pixel over every
// edge within the pixel to whoever lies behind it: when there is somebody each time, no way through the pixel leads out of
// them, and the farthest of them is as far as it can be seen.
float OcclusionBuffer::fill_together(const u32 triangle, const int x, const int y, const float than) const
{
    const __m128 reach = _mm_set1_ps(0.5f + EDGE_SLACK);
    const __m128 magnitude = _mm_castsi128_ps(_mm_set1_epi32(0x7fffffff));
    const __m128 low_x = _mm_set1_ps(float(x) - EDGE_SLACK), high_x = _mm_set1_ps(float(x + 1) + EDGE_SLACK);
    const __m128 low_y = _mm_set1_ps(float(y) - EDGE_SLACK), high_y = _mm_set1_ps(float(y + 1) + EDGE_SLACK);

    u32 met[MOST_TOGETHER];
    met[0] = triangle;
    u32 count = 1;
    float farthest = 0.f;
    for (u32 i = 0; i != count; ++i)
    {
        const Drawn& drawn = m_drawn[met[i]];
        const float across = float(x - drawn.left), down = float(y - drawn.top);
        farthest = std::max(
            farthest, std::min(drawn.depth + drawn.depth_across * across + drawn.depth_down * down, drawn.farthest));
        if (!(farthest < than))
            return than;

        const __m128 inside = _mm_add_ps(_mm_add_ps(_mm_mul_ps(_mm_loadu_ps(drawn.across), _mm_set1_ps(across)),
            _mm_mul_ps(_mm_loadu_ps(drawn.down), _mm_set1_ps(down))), _mm_loadu_ps(drawn.inside));
        __m128 touched = _mm_cmplt_ps(_mm_and_ps(inside, magnitude), reach);
        touched = _mm_and_ps(touched, _mm_cmplt_ps(_mm_loadu_ps(drawn.low_x), high_x));
        touched = _mm_and_ps(touched, _mm_cmpgt_ps(_mm_loadu_ps(drawn.high_x), low_x));
        touched = _mm_and_ps(touched, _mm_cmplt_ps(_mm_loadu_ps(drawn.low_y), high_y));
        touched = _mm_and_ps(touched, _mm_cmpgt_ps(_mm_loadu_ps(drawn.high_y), low_y));
        for (u32 edges = u32(_mm_movemask_ps(touched)); edges; edges &= edges - 1)
        {
            const u32 beyond = drawn.beyond[std::countr_zero(edges)];
            if (beyond == NOBODY)
                return than;
            if (std::find(met, met + count, beyond) != met + count)
                continue;
            if (count == MOST_TOGETHER)
                return than;
            met[count++] = beyond;
        }
    }
    return farthest;
}

bool OcclusionBuffer::hidden(const float left, const float top, const float right, const float bottom, const float depth) const
{
    if (!(left <= right && top <= bottom))
        return false;

    const int from_x = pixel_of(left * WIDTH - ASKED_SLACK, WIDTH), to_x = pixel_of(right * WIDTH + ASKED_SLACK, WIDTH);
    const int from_y = pixel_of(top * HEIGHT - ASKED_SLACK, HEIGHT), to_y = pixel_of(bottom * HEIGHT + ASKED_SLACK, HEIGHT);
    const float nearest = depth - DEPTH_SLACK;
    const __m128 asked = _mm_set1_ps(nearest);

    for (int row = from_y / TILE; row <= to_y / TILE; ++row)
    {
        const int first_y = std::max(from_y, row * TILE), last_y = std::min(to_y, row * TILE + TILE - 1);
        for (int column = from_x / TILE; column <= to_x / TILE; ++column)
        {
            if (m_tiles[row][column] < nearest)
                continue;
            const int tile_x = column * TILE;
            const int first_x = std::max(from_x, tile_x), last_x = std::min(to_x, tile_x + TILE - 1);
            const u32 wanted = (0xffu >> (TILE - 1 - (last_x - first_x))) << (first_x - tile_x);
            for (int y = first_y; y <= last_y; ++y)
            {
                const float* const pixels = m_depth[y] + tile_x;
                const u32 open = u32(_mm_movemask_ps(_mm_cmpnlt_ps(_mm_loadu_ps(pixels), asked))) |
                    u32(_mm_movemask_ps(_mm_cmpnlt_ps(_mm_loadu_ps(pixels + 4), asked))) << 4;
                if (open & wanted)
                    return false;
            }
        }
    }
    return true;
}
} // namespace xray::render

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "da_mesh_deviation.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <numeric>

#include <parallel_hashmap/phmap.h>

namespace da_mesh
{
namespace
{
using u32 = uint32_t;
constexpr u32 kLeaf = 4;
// Two faces look the same way up to a little over a right angle: the side of a bump laid flat still has its plane, the
// back of a sheet does not stand for its front.
constexpr float kSameWay = -0.2f;
// A picture moved by a metre is as bad as a surface moved by this much of one; a normal turned by a radian, as a surface
// moved by this share of the size of the triangle it is wrong on.
constexpr float kPicture = 0.5f, kTurn = 0.1f;

struct PlaceHash
{
    size_t operator()(const std::array<float, 3>& p) const
    {
        return (size_t(std::bit_cast<u32>(p[0])) * 73856093u) ^ (size_t(std::bit_cast<u32>(p[1])) * 19349663u) ^
            (size_t(std::bit_cast<u32>(p[2])) * 83492791u);
    }
};

float dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// The distance from p to the triangle and the place of its closest point (Ericson, "Real-Time Collision Detection",
// 5.1.5): u toward the second corner, v toward the third.
float closest(const float* p, const float (&corner)[3][3], float& u, float& v)
{
    float ab[3], ac[3], ap[3], bp[3], cp[3];
    for (u32 k = 0; k < 3; ++k)
    {
        ab[k] = corner[1][k] - corner[0][k];
        ac[k] = corner[2][k] - corner[0][k];
        ap[k] = p[k] - corner[0][k];
        bp[k] = p[k] - corner[1][k];
        cp[k] = p[k] - corner[2][k];
    }
    const float d1 = dot(ab, ap), d2 = dot(ac, ap), d3 = dot(ab, bp), d4 = dot(ac, bp), d5 = dot(ab, cp), d6 = dot(ac, cp);
    const float va = d3 * d6 - d5 * d4, vb = d5 * d2 - d1 * d6, vc = d1 * d4 - d3 * d2;
    if (d1 <= 0.f && d2 <= 0.f)
        u = v = 0.f;
    else if (d3 >= 0.f && d4 <= d3)
        u = 1.f, v = 0.f;
    else if (d6 >= 0.f && d5 <= d6)
        u = 0.f, v = 1.f;
    else if (vc <= 0.f && d1 >= 0.f && d3 <= 0.f)
        u = d1 / (d1 - d3), v = 0.f;
    else if (vb <= 0.f && d2 >= 0.f && d6 <= 0.f)
        u = 0.f, v = d2 / (d2 - d6);
    else if (va <= 0.f && d4 - d3 >= 0.f && d5 - d6 >= 0.f)
    {
        v = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        u = 1.f - v;
    }
    else
    {
        const float whole = 1.f / (va + vb + vc);
        u = vb * whole;
        v = vc * whole;
    }
    float d[3];
    for (u32 k = 0; k < 3; ++k)
        d[k] = ap[k] - ab[k] * u - ac[k] * v;
    return std::sqrt(dot(d, d));
}
} // namespace

Surface::Surface(const SurfaceInput& input) : in(input)
{
    for (u32 i = 0; i < in.attr_count; ++i)
    {
        if (in.attr_kinds[i] == akNormal && normal < 0 && i + 2 < in.attr_count)
            normal = int32_t(i);
        else if (in.attr_kinds[i] == akUV && i + 1 < in.attr_count && in.attr_kinds[i + 1] == akUV)
        {
            if (sets < kMaxSets)
                set_at[sets++] = i;
            ++i;
        }
    }
    triangles.resize(in.tri_count);
    for (u32 t = 0; t < in.tri_count; ++t)
    {
        Triangle& T = triangles[t];
        for (u32 c = 0; c < 3; ++c)
        {
            T.vertex[c] = in.indices[t * 3 + c];
            std::memcpy(T.corner[c], in.positions + size_t(T.vertex[c]) * 3, sizeof(T.corner[c]));
        }
        float a[3], b[3];
        for (u32 k = 0; k < 3; ++k)
        {
            a[k] = T.corner[1][k] - T.corner[0][k];
            b[k] = T.corner[2][k] - T.corner[0][k];
        }
        const float n[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
        const float length = std::sqrt(dot(n, n));
        for (u32 k = 0; k < 3; ++k)
            T.facing[k] = length > 0.f ? n[k] / length : 0.f;
        T.size = std::sqrt(0.5f * length);
    }
    ids.resize(in.tri_count);
    std::iota(ids.begin(), ids.end(), 0u);
    nodes.reserve(in.tri_count);
    if (in.tri_count)
        build(0, in.tri_count);
    std::vector<Triangle> ordered(triangles.size());
    for (u32 i = 0; i < ids.size(); ++i)
        ordered[i] = triangles[ids[i]];
    triangles = std::move(ordered);
}

// Halves by the middle of the widest side (the triangles are still in the order of the input, `ids` is what is sorted).
u32 Surface::build(u32 first, u32 count)
{
    const u32 self = u32(nodes.size());
    Node node;
    std::fill_n(node.low, 3, std::numeric_limits<float>::max());
    std::fill_n(node.high, 3, std::numeric_limits<float>::lowest());
    for (u32 i = first; i < first + count; ++i)
        for (const auto& corner : triangles[ids[i]].corner)
            for (u32 k = 0; k < 3; ++k)
            {
                node.low[k] = std::min(node.low[k], corner[k]);
                node.high[k] = std::max(node.high[k], corner[k]);
            }
    node.first = first;
    node.count = count;
    nodes.push_back(node);
    if (count <= kLeaf)
        return self;
    u32 side = 0;
    for (u32 k = 1; k < 3; ++k)
        if (node.high[k] - node.low[k] > node.high[side] - node.low[side])
            side = k;
    const auto middle = [&](u32 t) {
        const auto& corner = triangles[t].corner;
        return corner[0][side] + corner[1][side] + corner[2][side];
    };
    const auto begin = ids.begin() + first;
    std::nth_element(begin, begin + count / 2, begin + count, [&](u32 a, u32 b) {
        const float ma = middle(a), mb = middle(b);
        return ma < mb || (ma == mb && a < b);
    });
    build(first, count / 2);
    const u32 second = build(first + count / 2, count - count / 2);
    nodes[self].first = second;
    nodes[self].count = 0;
    return self;
}

// Every triangle that may be nearer than `reach`, the nearer box first; the caller draws the reach in.
template <typename Visit>
void Surface::visit(const float* point, float& reach, Visit&& triangle) const
{
    if (nodes.empty())
        return;
    const auto apart = [&](const Node& node) {
        float d2 = 0.f;
        for (u32 k = 0; k < 3; ++k)
        {
            const float d = std::max({node.low[k] - point[k], point[k] - node.high[k], 0.f});
            d2 += d * d;
        }
        return std::sqrt(d2);
    };
    struct Waiting
    {
        u32 node;
        float apart;
    } stack[64];
    u32 top = 0;
    stack[top++] = {0, apart(nodes[0])};
    while (top)
    {
        const Waiting next = stack[--top];
        if (next.apart > reach)
            continue;
        const Node& node = nodes[next.node];
        if (node.count)
        {
            for (u32 i = node.first; i < node.first + node.count; ++i)
                triangle(i);
            continue;
        }
        Waiting near{next.node + 1, apart(nodes[next.node + 1])}, far{node.first, apart(nodes[node.first])};
        if (far.apart < near.apart)
            std::swap(near, far);
        stack[top++] = far;
        stack[top++] = near;
    }
}

// The second of the three sides of a piece, by how its surface lies round its middle.
float Surface::Spread::width() const
{
    if (!(area > 0.0))
        return 0.f;
    double c[6];
    for (u32 i = 0, k = 0; i < 3; ++i)
        for (u32 j = i; j < 3; ++j, ++k)
            c[k] = second[k] / area - first[i] * first[j] / (area * area);
    // The eigenvalues of a symmetric matrix by the angle.
    const double mean = (c[0] + c[3] + c[5]) / 3.0;
    const double a = c[0] - mean, b = c[3] - mean, d = c[5] - mean;
    const double off = c[1] * c[1] + c[2] * c[2] + c[4] * c[4];
    const double p = std::sqrt((a * a + b * b + d * d + 2.0 * off) / 6.0);
    if (!(p > 0.0))
        return float(std::sqrt(12.0 * std::max(mean, 0.0)));
    const double half_det = (a * (b * d - c[4] * c[4]) - c[1] * (c[1] * d - c[4] * c[2]) + c[2] * (c[1] * c[4] - b * c[2])) / (2.0 * p * p * p);
    const double angle = std::acos(std::clamp(half_det, -1.0, 1.0)) / 3.0;
    const double largest = mean + 2.0 * p * std::cos(angle), least = mean + 2.0 * p * std::cos(angle + 2.0943951023931953);
    // (Of an even spread over a length the variance is a twelfth of its square.)
    return float(std::sqrt(12.0 * std::max(3.0 * mean - largest - least, 0.0)));
}

void Surface::sample(std::vector<SurfacePoint>& points, std::vector<u32>& of) const
{
    // The pieces: what hangs together by place.
    phmap::flat_hash_map<std::array<float, 3>, u32, PlaceHash> places;
    places.reserve(triangles.size());
    std::vector<u32> piece;
    const auto root = [&](u32 i) {
        while (piece[i] != i)
            i = piece[i] = piece[piece[i]];
        return i;
    };
    std::vector<u32> place(triangles.size());
    for (size_t t = 0; t < triangles.size(); ++t)
    {
        for (u32 c = 0; c < 3; ++c)
        {
            const float(&p)[3] = triangles[t].corner[c];
            // (Minus zero is zero.)
            const auto [it, fresh] = places.emplace(std::array{p[0] + 0.f, p[1] + 0.f, p[2] + 0.f}, u32(piece.size()));
            if (fresh)
                piece.push_back(it->second);
            if (c)
                piece[root(it->second)] = root(place[t]);
            else
                place[t] = it->second;
        }
    }
    std::vector<Spread> spread(piece.size());
    for (size_t t = 0; t < triangles.size(); ++t)
    {
        const Triangle& T = triangles[t];
        Spread& s = spread[root(place[t])];
        const double third = double(T.size) * T.size / 3.0;
        s.area += third * 3.0;
        // The middles of the sides carry a triangle's second moments exactly.
        for (u32 c = 0; c < 3; ++c)
        {
            double m[3];
            for (u32 k = 0; k < 3; ++k)
                m[k] = 0.5 * (double(T.corner[c][k]) + T.corner[(c + 1) % 3][k]);
            for (u32 i = 0, k = 0; i < 3; ++i)
            {
                s.first[i] += third * m[i];
                for (u32 j = i; j < 3; ++j, ++k)
                    s.second[k] += third * m[i] * m[j];
            }
        }
    }
    std::vector<float> width(piece.size());
    for (size_t i = 0; i < piece.size(); ++i)
        if (piece[i] == i)
            width[i] = spread[i].width();

    phmap::flat_hash_set<u32> taken;
    taken.reserve(triangles.size());
    for (size_t t = 0; t < triangles.size(); ++t)
    {
        const Triangle& T = triangles[t];
        if (!(T.size > 0.f))
            continue;
        SurfacePoint point{{}, {T.facing[0], T.facing[1], T.facing[2]}, width[root(place[t])]};
        for (u32 c = 0; c < 3; ++c)
            for (u32 k = 0; k < 3; ++k)
                point.at[k] += T.corner[c][k] / 3.f;
        points.push_back(point);
        of.push_back(ids[t]);
        for (u32 c = 0; c < 3; ++c)
        {
            if (!taken.insert(T.vertex[c]).second)
                continue;
            std::memcpy(point.at, T.corner[c], sizeof(point.at));
            points.push_back(point);
            of.push_back(ids[t]);
        }
    }
}

float Surface::distance(const SurfacePoint& point, float enough, u32* nearest) const
{
    float best = std::numeric_limits<float>::max(), reach = best;
    u32 found = ~0u;
    visit(point.at, reach, [&](u32 i) {
        const Triangle& T = triangles[i];
        if (best <= enough || !(dot(T.facing, point.facing) > kSameWay))
            return;
        float u, v;
        const float d = closest(point.at, T.corner, u, v);
        if (d >= best)
            return;
        best = d;
        found = i;
        // (Nothing is looked for any more once it is near enough.)
        reach = d <= enough ? -1.f : d;
    });
    if (nearest)
        *nearest = found == ~0u ? found : ids[found];
    return std::min(best, point.width);
}

Surface::Look Surface::look(const Triangle& T, float u, float v) const
{
    const float share[3] = {1.f - u - v, u, v};
    Look out{};
    for (u32 c = 0; c < 3; ++c)
    {
        const float* a = in.attributes + size_t(T.vertex[c]) * in.attr_count;
        if (normal >= 0)
            for (u32 k = 0; k < 3; ++k)
                out.normal[k] += share[c] * a[normal + k];
        for (u32 s = 0; s < sets; ++s)
            for (u32 k = 0; k < 2; ++k)
                out.set[s][k] += share[c] * a[set_at[s] + k];
    }
    const float length = std::sqrt(dot(out.normal, out.normal));
    for (float& n : out.normal)
        n = length > 0.f ? n / length : 0.f;
    return out;
}

// What is drawn at a point of another surface (on a triangle of that size) against what is drawn here. Neither is worse
// than the whole triangle being wrong.
float Surface::difference(const Look& other, float size, const Triangle& T, float u, float v) const
{
    const Look own = look(T, u, v);
    float worst = 0.f;
    if (normal >= 0)
    {
        const float d[3] = {own.normal[0] - other.normal[0], own.normal[1] - other.normal[1], own.normal[2] - other.normal[2]};
        worst = kTurn * std::sqrt(dot(d, d)) * size;
    }
    for (u32 s = 0; s < sets; ++s)
    {
        // How much of the surface a unit of the picture covers.
        const auto at = [&](u32 c) { return in.attributes + size_t(T.vertex[c]) * in.attr_count + set_at[s]; };
        const float *a = at(0), *b = at(1), *c = at(2);
        const float area = 0.5f * std::abs((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]));
        if (!(area > 0.f))
            continue;
        const float moved = std::hypot(own.set[s][0] - other.set[s][0], own.set[s][1] - other.set[s][1]) * T.size / std::sqrt(area);
        worst = std::max(worst, kPicture * std::min(moved, size));
    }
    return worst;
}

float Surface::strays_from(const Surface& original, float most) const
{
    // The middle, the middles of the edges, the inside.
    constexpr float places[][2] = {{1.f / 3.f, 1.f / 3.f}, {0.5f, 0.f}, {0.f, 0.5f}, {0.5f, 0.5f}, {0.2f, 0.2f}, {0.6f, 0.2f}, {0.2f, 0.6f}};
    for (const Triangle& T : triangles)
    {
        if (!(T.size > 0.f))
            continue;
        for (const auto& [u, v] : places)
        {
            float p[3];
            for (u32 k = 0; k < 3; ++k)
                p[k] = T.corner[0][k] * (1.f - u - v) + T.corner[1][k] * u + T.corner[2][k] * v;
            float best = std::numeric_limits<float>::max(), reach = best, bu = 0.f, bv = 0.f;
            u32 found = ~0u;
            original.visit(p, reach, [&](u32 i) {
                const Triangle& O = original.triangles[i];
                if (!(dot(O.facing, T.facing) > kSameWay))
                    return;
                float ou, ov;
                const float d = closest(p, O.corner, ou, ov);
                if (d < best)
                {
                    best = reach = d;
                    found = i;
                    bu = ou;
                    bv = ov;
                }
            });
            if (found == ~0u)
                continue;
            most = std::max(most, best);
            const Look mine = look(T, u, v);
            float different = original.difference(mine, T.size, original.triangles[found], bu, bv);
            if (different <= most)
                continue;
            // Where pieces of the original meet or lie on each other, the one that is most alike is the one it stands for.
            reach = best * 1.01f + T.size * 1e-3f;
            original.visit(p, reach, [&](u32 i) {
                const Triangle& O = original.triangles[i];
                if (!(dot(O.facing, T.facing) > kSameWay))
                    return;
                float ou, ov;
                if (closest(p, O.corner, ou, ov) <= reach)
                    different = std::min(different, original.difference(mine, T.size, O, ou, ov));
            });
            most = std::max(most, different);
        }
    }
    return most;
}

float deviation(const Surface& original, const Surface& made)
{
    std::vector<SurfacePoint> points;
    std::vector<u32> of;
    original.sample(points, of);
    float most = 0.f;
    for (const SurfacePoint& point : points)
        most = std::max(most, made.distance(point, most));
    return made.strays_from(original, most);
}
} // namespace da_mesh

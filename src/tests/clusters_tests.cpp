// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The cluster hierarchy of a mesh (docs/dead-air/CLUSTERS.md): every cluster holds its bounds, the error and the sphere of
// a parent cover its children's, and a cut chosen by the error on the screen has no crack from wherever it is looked at.
#include "xrCore/stdafx.h"

#include "Layers/Vulkan/Render/da_cluster_dag.h"
#include "Layers/Vulkan/Render/da_mesh_deviation.h"
#include "Layers/Vulkan/Render/da_mesh_simplify.h"

#include "check.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <execution>
#include <numbers>
#include <numeric>
#include <vector>

namespace
{
using namespace da_mesh;

constexpr float pi = std::numbers::pi_v<float>;

struct Mesh
{
    std::vector<float> positions, attributes;
    std::vector<uint8_t> kinds;
    std::vector<uint32_t> indices;

    void vertex(std::initializer_list<float> position, std::initializer_list<float> attribute)
    {
        positions.insert(positions.end(), position);
        attributes.insert(attributes.end(), attribute);
    }
    void triangles(std::initializer_list<uint32_t> vertices) { indices.insert(indices.end(), vertices); }
};

// Closed by position: the column of vertices at the texture's seam is there twice, each pole once a column.
Mesh sphere(int columns)
{
    Mesh m;
    m.kinds = {akNormal, akNormal, akNormal, akUV, akUV};
    const int rows = columns / 2;
    for (int r = 0; r <= rows; ++r)
    {
        for (int c = 0; c <= columns; ++c)
        {
            const float theta = pi * r / rows, phi = 2.f * pi * (c % columns) / columns;
            // (The poles exact: a pole of positions a tenth of a micron apart is a hole.)
            const bool pole = r == 0 || r == rows;
            const float s = pole ? 0.f : std::sin(theta);
            const float x = s * std::cos(phi), y = pole ? (r ? -1.f : 1.f) : std::cos(theta), z = s * std::sin(phi);
            const float bump = pole ? 1.f : 1.f + 0.05f * std::sin(7.f * phi) * std::sin(5.f * theta);
            m.vertex({x * bump, y * bump, z * bump}, {x, y, z, float(c) / columns, float(r) / rows});
        }
    }
    const auto id = [&](int r, int c) { return uint32_t(r * (columns + 1) + c); };
    for (int r = 0; r < rows; ++r)
    {
        for (int c = 0; c < columns; ++c)
        {
            if (r > 0)
                m.triangles({id(r, c), id(r, c + 1), id(r + 1, c)});
            if (r < rows - 1)
                m.triangles({id(r, c + 1), id(r + 1, c + 1), id(r + 1, c)});
        }
    }
    return m;
}

// Six gridded faces, each with vertices of its own: a hard edge all along, closed by position (n a power of two: both
// faces of an edge have the same floats).
Mesh box(int n)
{
    Mesh m;
    m.kinds = {akNormal, akNormal, akNormal, akUV, akUV};
    constexpr float axes[6][3][3] = {
        {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}}, {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}}, {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}},
        {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}}, {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}}, {{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}}};
    for (const auto& [normal, across, up] : axes)
    {
        const uint32_t base = uint32_t(m.positions.size() / 3);
        for (int j = 0; j <= n; ++j)
        {
            for (int i = 0; i <= n; ++i)
            {
                const float u = -1.f + 2.f * i / n, v = -1.f + 2.f * j / n;
                const float bump = 1.f + 0.04f * std::sin(9.f * u) * std::sin(7.f * v) * (1.f - u * u) * (1.f - v * v);
                const auto at = [&](int k) { return normal[k] * bump + across[k] * u + up[k] * v; };
                m.vertex({at(0), at(1), at(2)}, {normal[0], normal[1], normal[2], u, v});
            }
        }
        for (int j = 0; j < n; ++j)
        {
            for (int i = 0; i < n; ++i)
            {
                const uint32_t a = base + j * (n + 1) + i, b = a + 1, c = a + (n + 1), d = c + 1;
                m.triangles({a, b, c, b, d, c});
            }
        }
    }
    return m;
}

Mesh terrain(int n)
{
    Mesh m;
    m.kinds = {akNormal, akNormal, akNormal, akColor, akUV, akUV};
    tests::Random random{7};
    for (int z = 0; z <= n; ++z)
    {
        for (int x = 0; x <= n; ++x)
        {
            const float height = 3.f * std::sin(x * 0.07f) * std::cos(z * 0.05f) + 0.4f * std::sin(x * 0.9f + z * 0.7f);
            m.vertex({float(x), height + random(0.f, 0.05f), float(z)}, {0.f, 1.f, 0.f, random(0.f, 1.f), x / 8.f, z / 8.f});
        }
    }
    for (int z = 0; z < n; ++z)
    {
        for (int x = 0; x < n; ++x)
        {
            const uint32_t a = z * (n + 1) + x, b = a + 1, c = a + (n + 1), d = c + 1;
            m.triangles({a, c, b, b, c, d});
        }
    }
    return m;
}

Mesh loose_triangles(int count)
{
    Mesh m;
    m.kinds = {akNormal, akNormal, akNormal};
    tests::Random random{3};
    for (int i = 0; i < count; ++i)
    {
        const float x = random(-20.f, 20.f), y = random(-2.f, 2.f), z = random(-20.f, 20.f);
        for (int k = 0; k < 3; ++k)
        {
            m.vertex({x + random(-0.3f, 0.3f), y + random(-0.3f, 0.3f), z + random(-0.3f, 0.3f)}, {0.f, 1.f, 0.f});
            m.triangles({uint32_t(m.positions.size() / 3 - 1)});
        }
    }
    return m;
}

// The edges of a surface by position. Open: an edge that an odd number of triangles has. (Where a surface is drawn together
// to a line, more than two of them meet at one.)
struct Edges
{
    using Point = std::array<long long, 3>;
    std::vector<std::array<Point, 2>> all;

    void add(const Mesh& m, uint32_t a, uint32_t b)
    {
        const auto at = [&](uint32_t vertex) {
            const float* p = &m.positions[vertex * 3];
            return Point{std::llround(p[0] * 1e5), std::llround(p[1] * 1e5), std::llround(p[2] * 1e5)};
        };
        std::array<Point, 2> edge{at(a), at(b)};
        std::ranges::sort(edge);
        if (edge[0] != edge[1])
            all.push_back(edge);
    }
    size_t open()
    {
        std::ranges::sort(all);
        size_t count = 0;
        for (auto i = all.begin(); i != all.end();)
        {
            const auto end = std::ranges::find_if(i, all.end(), [&](const auto& edge) { return edge != *i; });
            count += (end - i) % 2;
            i = end;
        }
        return count;
    }
};

struct Bounds
{
    float centre[3], size;
};

Bounds bounds(const Mesh& m)
{
    Bounds b{{}, 0.f};
    for (int k = 0; k < 3; ++k)
    {
        float low = m.positions[k], high = low;
        for (size_t i = k; i < m.positions.size(); i += 3)
        {
            low = std::min(low, m.positions[i]);
            high = std::max(high, m.positions[i]);
        }
        b.centre[k] = (low + high) / 2;
        b.size = std::max(b.size, high - low);
    }
    return b;
}

// How much an error of one unit is on the screen for a sphere: the least of depth times the cosine off the axis over it,
// bounded below as the shader's test bounds it (da_cluster_cull.cs).
float edge_scale(const float* s, const float* eye, const float* forward)
{
    const float d[3] = {s[0] - eye[0], s[1] - eye[1], s[2] - eye[2]};
    const float depth = d[0] * forward[0] + d[1] * forward[1] + d[2] * forward[2];
    const float nearest = std::max(depth - s[3], 0.05f);
    return nearest * nearest / (std::hypot(d[0], d[1], d[2]) + s[3]);
}

DagOutput hierarchy(const Mesh& m)
{
    DagInput in;
    in.positions = m.positions.data();
    in.vertex_count = uint32_t(m.positions.size() / 3);
    in.attributes = m.attributes.data();
    in.attr_count = uint32_t(m.kinds.size());
    in.attr_kinds = m.kinds.data();
    in.indices = m.indices.data();
    in.tri_count = uint32_t(m.indices.size() / 3);
    in.parallel = [](uint32_t count, const std::function<void(uint32_t)>& work) {
        std::vector<uint32_t> items(count);
        std::iota(items.begin(), items.end(), 0u);
        std::for_each(std::execution::par, items.begin(), items.end(), work);
    };
    DagOutput out;
    build_dag(in, out);
    return out;
}

void check_hierarchy(const Mesh& m, bool closed)
{
    const DagOutput out = hierarchy(m);
    const uint32_t whole = uint32_t(m.indices.size() / 3);
    uint32_t finest = 0, roots = 0;
    for (const DagCluster& c : out.clusters)
    {
        finest += c.level ? 0 : c.tri_count;
        roots += c.parent_error >= kRootError;
        CHECK(c.tri_count && c.tri_count <= kClusterTris && c.vert_count <= kClusterVerts, "%u triangles, %u vertices", c.tri_count,
            c.vert_count);
        CHECK(c.parent_error >= c.lod_error, "level %u: %g over %g", c.level, c.parent_error, c.lod_error);
        const float apart = std::hypot(c.parent_sphere[0] - c.lod_sphere[0], c.parent_sphere[1] - c.lod_sphere[1],
            c.parent_sphere[2] - c.lod_sphere[2]);
        CHECK(apart + c.lod_sphere[3] <= c.parent_sphere[3] * 1.0002f + 1e-5f, "level %u: a parent's sphere holds its child's", c.level);
    }
    CHECK(finest == whole, "the finest level is the mesh: %u of %u triangles", finest, whole);
    CHECK(roots, "there is a coarsest level");

    const Bounds b = bounds(m);
    for (const float distance : {0.2f, 1.f, 4.f, 16.f})
    {
        for (const float pixels : {1.f, 4.f})
        {
            const float eye[3] = {b.centre[0] + b.size * distance, b.centre[1] + b.size * 0.3f * distance, b.centre[2] + b.size * 0.2f};
            float forward[3] = {b.centre[0] - eye[0], b.centre[1] - eye[1], b.centre[2] - eye[2]};
            const float length = std::hypot(forward[0], forward[1], forward[2]);
            for (float& f : forward)
                f /= length;
            // (1080 lines over 67 degrees.)
            const float scale = 0.5f * 1080.f / std::tan(0.5f * 67.f * pi / 180.f);
            Edges edges;
            size_t triangles = 0;
            for (const DagCluster& c : out.clusters)
            {
                const float own = c.lod_error * scale / edge_scale(c.lod_sphere, eye, forward);
                const float parent = c.parent_error >= kRootError ? 1e30f : c.parent_error * scale / edge_scale(c.parent_sphere, eye, forward);
                if (own > pixels || parent <= pixels)
                    continue;
                triangles += c.tri_count;
                for (uint32_t t = 0; closed && t < c.tri_count; ++t)
                {
                    const auto vertex = [&](int k) { return out.verts[c.vert_first + out.tris[(c.tri_first + t) * 3 + k % 3]]; };
                    for (int k = 0; k < 3; ++k)
                        edges.add(m, vertex(k), vertex(k + 1));
                }
            }
            CHECK(triangles && triangles <= whole, "%zu triangles from %g sizes away", triangles, distance);
            const size_t open = edges.open();
            CHECK(!open, "%zu open edges from %g sizes away at %g pixels", open, distance, pixels);
        }
    }
}
} // namespace

namespace
{
// A flat sheet of n x n squares that faces the eye (-z) or away from it, its picture a unit over four metres and moved.
void add_sheet(Mesh& m, int n, float x, float y, float z, float width, float height, float moved = 0.f, bool away = false)
{
    const uint32_t base = uint32_t(m.positions.size() / 3);
    for (int j = 0; j <= n; ++j)
    {
        for (int i = 0; i <= n; ++i)
        {
            const float px = x + width * i / n, py = y + height * j / n;
            m.vertex({px, py, z}, {0.f, 0.f, away ? 1.f : -1.f, (px + moved) / 4.f, py / 4.f});
        }
    }
    for (int j = 0; j < n; ++j)
    {
        for (int i = 0; i < n; ++i)
        {
            const uint32_t a = base + j * (n + 1) + i, b = a + 1, c = a + (n + 1), d = c + 1;
            if (away)
                m.triangles({a, b, c, b, d, c});
            else
                m.triangles({a, c, b, b, c, d});
        }
    }
}

Mesh sheets()
{
    Mesh m;
    m.kinds = {akNormal, akNormal, akNormal, akUV, akUV};
    return m;
}

SurfaceInput surface(const Mesh& m)
{
    return {m.positions.data(), m.attributes.data(), uint32_t(m.kinds.size()), m.kinds.data(), m.indices.data(), uint32_t(m.indices.size() / 3)};
}

float apart(const Mesh& original, const Mesh& made) { return deviation(Surface(surface(original)), Surface(surface(made))); }

// A fence of planks a hand apart, each with a front, a back and a picture of its own, on two rails.
Mesh fence(int planks)
{
    Mesh m = sheets();
    for (int i = 0; i < planks; ++i)
    {
        const float x = 0.2f * i, lean = 0.01f * float(i % 5);
        add_sheet(m, 3, x, lean, 0.f, 0.12f, 2.f, 0.7f * float(i % 7));
        add_sheet(m, 3, x, lean, 0.03f, 0.12f, 2.f, 0.3f * float(i % 7), true);
    }
    for (const float y : {0.4f, 1.6f})
        for (int i = 0; i < planks; i += 4)
            add_sheet(m, 2, 0.2f * i, y, 0.06f, 0.8f, 0.08f, 0.f, true);
    return m;
}

float to_triangle(const float* p, const float* a, const float* b, const float* c)
{
    // The nearest of a grid of its places: an independent, slightly long measure.
    constexpr int steps = 24;
    float best = 1e9f;
    for (int i = 0; i <= steps; ++i)
    {
        for (int j = 0; i + j <= steps; ++j)
        {
            const float u = float(i) / steps, v = float(j) / steps, w = 1.f - u - v;
            best = std::min(best, std::hypot(a[0] * w + b[0] * u + c[0] * v - p[0], a[1] * w + b[1] * u + c[1] * v - p[1],
                a[2] * w + b[2] * u + c[2] * v - p[2]));
        }
    }
    return best;
}
} // namespace

TEST(clusters, the_error_of_a_surface_is_how_far_it_is_and_how_far_its_picture_has_moved)
{
    Mesh wall = sheets();
    add_sheet(wall, 8, 0.f, 0.f, 0.f, 4.f, 4.f);
    Mesh coarse = sheets();
    add_sheet(coarse, 1, 0.f, 0.f, 0.f, 4.f, 4.f);
    CHECK_NEAR(apart(wall, coarse), 0.f, 1e-4f, "a flat wall of two triangles is the wall");

    Mesh off = sheets();
    add_sheet(off, 2, 0.f, 0.f, 0.3f, 4.f, 4.f);
    CHECK_NEAR(apart(wall, off), 0.3f, 0.01f, "a wall a third of a metre off");

    // The picture half a metre along the wall counts for half of that.
    Mesh slid = sheets();
    add_sheet(slid, 2, 0.f, 0.f, 0.f, 4.f, 4.f, 0.5f);
    CHECK_NEAR(apart(wall, slid), 0.25f, 0.02f, "a picture that has slid");

    // A plank before the wall has gone: the error is the plank's own width, however far the wall behind it is.
    Mesh planked = wall;
    add_sheet(planked, 2, 1.f, 1.f, -1.f, 0.1f, 2.f);
    CHECK_NEAR(apart(planked, wall), 0.1f, 0.01f, "a plank that is missing");

    // The other side of a sheet is not what stands for it.
    Mesh both = wall;
    add_sheet(both, 8, 0.f, 0.f, 0.02f, 4.f, 4.f, 0.f, true);
    CHECK(apart(both, wall) > 1.f, "a roof without its underside: %g m", apart(both, wall));

    // A triangle over a hole.
    Mesh gate = sheets();
    add_sheet(gate, 4, 0.f, 0.f, 0.f, 1.5f, 4.f);
    add_sheet(gate, 4, 2.5f, 0.f, 0.f, 1.5f, 4.f);
    CHECK(apart(gate, coarse) > 0.2f, "a doorway grown over: %g m", apart(gate, coarse));
}

TEST(clusters, a_fence_is_never_farther_off_than_its_error)
{
    const Mesh m = fence(240);
    const DagOutput out = hierarchy(m);
    const auto at = [&](uint32_t vertex) { return &m.positions[size_t(vertex) * 3]; };
    const auto facing = [&](const float* a, const float* b, const float* c) {
        return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
    };
    uint32_t coarser = 0;
    for (const DagCluster& c : out.clusters)
    {
        if (!c.level)
            continue;
        ++coarser;
        float worst = 0.f;
        for (uint32_t t = 0; t < c.tri_count; t += 3)
        {
            const float* v[3];
            for (int k = 0; k < 3; ++k)
                v[k] = at(out.verts[c.vert_first + out.tris[(c.tri_first + t) * 3 + k]]);
            const float way = facing(v[0], v[1], v[2]);
            // (Three places of one line: nothing is drawn.)
            if (std::abs(way) < 1e-6f)
                continue;
            const float middle[3] = {(v[0][0] + v[1][0] + v[2][0]) / 3.f, (v[0][1] + v[1][1] + v[2][1]) / 3.f, (v[0][2] + v[1][2] + v[2][2]) / 3.f};
            float best = 1e9f;
            for (size_t i = 0; i < m.indices.size(); i += 3)
            {
                const float *a = at(m.indices[i]), *b = at(m.indices[i + 1]), *e = at(m.indices[i + 2]);
                if (std::abs(a[0] - middle[0]) < 2.f && facing(a, b, e) * way > 0.f)
                    best = std::min(best, to_triangle(middle, a, b, e));
            }
            worst = std::max(worst, best);
        }
        CHECK(worst <= c.lod_error + 0.03f, "level %u: %g m off, %g m told", c.level, worst, c.lod_error);
    }
    CHECK(coarser, "the fence has coarser levels");
}

TEST(clusters, a_closed_surface_stays_closed_when_it_is_simplified)
{
    for (const Mesh& m : {sphere(128), box(64)})
    {
        std::vector<float> weights;
        for (const uint8_t kind : m.kinds)
            weights.push_back(kind == akNormal ? 1.f : 0.01f);
        SimplifyInput in;
        in.positions = m.positions.data();
        in.attributes = m.attributes.data();
        in.vertex_count = uint32_t(m.positions.size() / 3);
        in.attr_count = uint32_t(m.kinds.size());
        in.attr_weights = weights.data();
        for (const uint32_t target : {6000u, 600u, 120u})
        {
            std::vector<uint32_t> indices = m.indices;
            SimplifyOptions options;
            options.target_tris = target;
            const uint32_t left = simplify(in, indices, options);
            CHECK(left == indices.size() / 3 && left <= target, "%u triangles of %u", left, target);
            Edges edges;
            for (size_t i = 0; i < indices.size(); ++i)
                edges.add(m, indices[i], indices[i % 3 == 2 ? i - 2 : i + 1]);
            const size_t open = edges.open();
            CHECK(!open, "%zu open edges at %u triangles", open, target);
        }
    }
}

TEST(clusters, a_sphere_with_a_seam_of_its_texture) { check_hierarchy(sphere(256), true); }
TEST(clusters, a_box_with_hard_edges) { check_hierarchy(box(64), true); }
TEST(clusters, a_terrain_with_a_border) { check_hierarchy(terrain(200), false); }
TEST(clusters, triangles_that_share_nothing) { check_hierarchy(loose_triangles(3000), false); }

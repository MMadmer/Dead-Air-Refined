// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The impostors of the far models (docs/dead-air/CLUSTERS.md "Impostors"): a box gets a shell and nothing else does, the
// parts of a model make one shape, no two models share a place of the atlas, and a direction finds the picture that was
// taken along it.
#include "xrCore/stdafx.h"

#include "Layers/Vulkan/Render/da_impostor_shape.h"

#include "check.h"

#include <array>
#include <random>
#include <vector>

namespace
{
using namespace xray::render;

struct Mesh
{
    std::vector<float> points;
    std::vector<uint16_t> corners;

    // A flat four-cornered face, clockwise as seen from where it looks.
    void face(const std::array<float, 3>& a, const std::array<float, 3>& b, const std::array<float, 3>& c, const std::array<float, 3>& d)
    {
        const auto first = uint16_t(points.size() / 3);
        for (const auto* p : {&a, &b, &c, &d})
            points.insert(points.end(), p->begin(), p->end());
        for (const int k : {0, 1, 2, 0, 2, 3})
            corners.push_back(uint16_t(first + k));
    }
    // A box without the faces of `open`, a bit each, as da_impostor_wall counts them.
    void box(const std::array<float, 3>& low, const std::array<float, 3>& high, unsigned open = 0)
    {
        const auto [x, y, z] = low;
        const auto [X, Y, Z] = high;
        if (!(open & 1))
            face({X, y, z}, {X, Y, z}, {X, Y, Z}, {X, y, Z});
        if (!(open & 2))
            face({x, y, Z}, {x, Y, Z}, {x, Y, z}, {x, y, z});
        if (!(open & 4))
            face({x, Y, z}, {x, Y, Z}, {X, Y, Z}, {X, Y, z});
        if (!(open & 8))
            face({x, y, Z}, {x, y, z}, {X, y, z}, {X, y, Z});
        if (!(open & 16))
            face({X, y, Z}, {X, Y, Z}, {x, Y, Z}, {x, y, Z});
        if (!(open & 32))
            face({x, y, z}, {x, Y, z}, {X, Y, z}, {X, y, z});
    }
    // A body of revolution round y, of `sides` flat walls.
    void drum(float radius, float height, int sides)
    {
        for (int k = 0; k < sides; ++k)
        {
            const float a = 6.2831853f * float(k) / float(sides), b = 6.2831853f * float(k + 1) / float(sides);
            const std::array<float, 3> p{radius * std::cos(a), 0.f, radius * std::sin(a)}, q{radius * std::cos(b), 0.f, radius * std::sin(b)};
            face(p, {p[0], height, p[2]}, {q[0], height, q[2]}, q);
            face({0.f, height, 0.f}, {q[0], height, q[2]}, {p[0], height, p[2]}, {0.f, height, 0.f});
        }
    }
    [[nodiscard]] ImpostorHull hull() const
    {
        return impostor_hull(points.data(), uint32_t(points.size() / 3), corners.data(), uint32_t(corners.size()));
    }
};

float dot(const std::array<float, 3>& a, const std::array<float, 3>& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

std::array<float, 3> way_of(int x, int y)
{
    std::array<float, 3> way;
    da_impostor_way(x, y, way[0], way[1], way[2]);
    return way;
}
} // namespace

TEST(impostor, a_box_gets_a_shell_and_nothing_else_does)
{
    Mesh box;
    box.box({-1.f, 0.f, -2.f}, {1.f, 1.5f, 2.f});
    const ImpostorHull whole = box.hull();
    for (int wall = 0; wall < DA_IMPOSTOR_WALLS; ++wall)
    {
        const float area[]{1.5f * 4.f, 2.f * 4.f, 2.f * 1.5f};
        CHECK_NEAR(whole.faces[wall], area[wall / 2], 1e-3f);
    }
    const ImpostorShape shell = impostor_shape(whole);
    CHECK(shell.shell);
    CHECK_NEAR(shell.middle[1], 0.75f, 1e-5f);
    CHECK_NEAR(shell.half[2], 2.f, 1e-5f);
    CHECK_NEAR(shell.extent(), 2.f, 1e-5f);

    // A crate stands on its bottom, which nobody made; its boards lie under the frame.
    Mesh crate;
    crate.box({-1.f, 0.f, -1.f}, {1.f, 2.f, 1.f}, 8 | 1);
    crate.face({1.f, 0.f, -1.f}, {1.f, 0.1f, -1.f}, {1.f, 0.1f, 1.f}, {1.f, 0.f, 1.f});
    crate.box({0.f, 0.1f, -1.f}, {0.95f, 2.f, 1.f}, ~1u);
    CHECK(impostor_shape(crate.hull()).shell);

    Mesh shed;
    shed.box({-1.f, 0.f, -1.f}, {1.f, 2.f, 1.f}, 32);
    CHECK(!impostor_shape(shed.hull()).shell);

    Mesh corner;
    corner.box({0.f, 0.f, 0.f}, {4.f, 2.f, 1.f});
    corner.box({0.f, 0.f, 0.f}, {1.f, 2.f, 4.f});
    CHECK(!impostor_shape(corner.hull()).shell);

    Mesh barrel;
    barrel.drum(0.5f, 1.2f, 24);
    const ImpostorShape views = impostor_shape(barrel.hull());
    CHECK(!views.shell);
    CHECK_NEAR(views.radius, std::hypot(0.5f, 0.6f), 1e-3f);
    CHECK_NEAR(views.extent(), views.radius, 1e-6f);

    // The edges of a sheet are nobody's walls.
    Mesh door;
    door.box({0.f, 0.f, 0.f}, {1.f, 2.f, 0.03f}, 1 | 2 | 4 | 8);
    const ImpostorShape sheet = impostor_shape(door.hull());
    CHECK(sheet.shell);
    CHECK(sheet.half[2] > 0.f);
}

TEST(impostor, parts_make_one_shape)
{
    // A container of two halves; the walls inside it are the parts' own and nobody's of the whole.
    Mesh halves[2], whole;
    halves[0].box({-3.f, 0.f, -1.f}, {0.f, 2.f, 1.f});
    halves[1].box({0.f, 0.f, -1.f}, {3.f, 2.f, 1.f});
    whole.box({-3.f, 0.f, -1.f}, {3.f, 2.f, 1.f});
    const ImpostorHull parts[]{halves[0].hull(), halves[1].hull(), ImpostorHull{}};
    const ImpostorHull joined = impostor_join(parts), one = whole.hull();
    CHECK(impostor_shape(joined).shell);
    for (int wall = 0; wall < DA_IMPOSTOR_WALLS; ++wall)
        CHECK_NEAR(joined.faces[wall], one.faces[wall], 1e-3f);
    CHECK_NEAR(joined.reach, one.reach, 1e-3f);

    // What stands out of the box spoils it, and is inside the pictures all the same.
    Mesh mast;
    mast.box({2.9f, 0.f, 0.9f}, {3.f, 6.f, 1.f});
    const ImpostorHull with_mast[]{parts[0], parts[1], mast.hull()};
    const ImpostorShape shape = impostor_shape(impostor_join(with_mast));
    CHECK(!shape.shell);
    for (const Mesh* mesh : {&halves[0], &halves[1], &mast})
    {
        for (size_t i = 0; i < mesh->points.size(); i += 3)
        {
            const float* p = &mesh->points[i];
            const float away = std::hypot(p[0] - shape.middle[0], p[1] - shape.middle[1], p[2] - shape.middle[2]);
            CHECK(away <= shape.radius * 1.0001f);
        }
    }
    CHECK(impostor_join({}).empty());
}

TEST(impostor, no_two_models_share_a_place)
{
    ImpostorPlaces places;
    std::mt19937 random(7);
    struct Held
    {
        int place;
        bool pair;
    };
    std::vector<Held> held;
    for (int step = 0; step < 4000; ++step)
    {
        const bool pair = random() % 2 != 0;
        if (const int place = places.take(pair); place >= 0)
        {
            CHECK(!pair || !(place & 1));
            CHECK(place + int(pair) < DA_IMPOSTOR_PLACES);
            held.push_back({place, pair});
        }
        if (!held.empty() && random() % 5 < (step / 500 % 2 ? 4u : 1u))
        {
            const size_t gone = random() % held.size();
            places.give(held[gone].place, held[gone].pair);
            held.erase(held.begin() + ptrdiff_t(gone));
        }
        std::array<bool, DA_IMPOSTOR_PLACES> used{};
        int count = 0;
        for (const Held& h : held)
        {
            for (int k = h.place; k <= h.place + int(h.pair); ++k)
            {
                CHECK(!used[k]);
                used[k] = true;
                ++count;
            }
        }
        CHECK(places.taken() == count);
    }

    // The places tile the atlas, and the two of a pair lie one under the other.
    std::array<bool, DA_IMPOSTOR_PLACES> met{};
    for (int place = 0; place < DA_IMPOSTOR_PLACES; ++place)
    {
        const int column = da_impostor_column(place), row = da_impostor_row(place);
        CHECK(column < DA_IMPOSTOR_COLUMNS && (row + 1) * DA_IMPOSTOR_PLACE_H <= DA_IMPOSTOR_SIDE);
        CHECK(!met[row * DA_IMPOSTOR_COLUMNS + column]);
        met[row * DA_IMPOSTOR_COLUMNS + column] = true;
        if (place & 1)
            CHECK(column == da_impostor_column(place - 1) && row == da_impostor_row(place - 1) + 1);
    }
}

TEST(impostor, a_direction_finds_its_picture)
{
    for (int y = 0; y < DA_IMPOSTOR_GRID; ++y)
    {
        for (int x = 0; x < DA_IMPOSTOR_GRID; ++x)
        {
            const std::array<float, 3> way = way_of(x, y);
            CHECK_NEAR(dot(way, way), 1.f, 1e-5f);
            float across, down;
            da_impostor_grid(way[0], way[1], way[2], across, down);
            CHECK_NEAR(across, float(x), 1e-3f);
            CHECK_NEAR(down, float(y), 1e-3f);
        }
    }

    // Any of the views round a direction is one near it, over the edges of the map too.
    std::mt19937 random(3);
    std::normal_distribution<float> any;
    for (int k = 0; k < 4000; ++k)
    {
        std::array<float, 3> eye{any(random), any(random), any(random)};
        const float length = std::sqrt(dot(eye, eye));
        for (float& v : eye)
            v /= length;
        float across, down;
        da_impostor_grid(eye[0], eye[1], eye[2], across, down);
        for (int corner = 0; corner < 4; ++corner)
        {
            int x = int(std::floor(across)) + (corner & 1), y = int(std::floor(down)) + corner / 2;
            da_impostor_wrap(x, y);
            CHECK(x >= 0 && x < DA_IMPOSTOR_GRID && y >= 0 && y < DA_IMPOSTOR_GRID);
            CHECK(dot(eye, way_of(x, y)) > 0.55f);
        }
        int x = int(std::floor(across + 0.5f)), y = int(std::floor(down + 0.5f));
        da_impostor_wrap(x, y);
        CHECK(dot(eye, way_of(x, y)) > 0.85f);
    }
}

TEST(impostor, a_picture_stands_upright)
{
    std::vector<std::array<float, 3>> ways;
    for (int k = 0; k < DA_IMPOSTOR_GRID * DA_IMPOSTOR_GRID; ++k)
        ways.push_back(way_of(k % DA_IMPOSTOR_GRID, k / DA_IMPOSTOR_GRID));
    for (int wall = 0; wall < DA_IMPOSTOR_WALLS; ++wall)
    {
        std::array<float, 3>& way = ways.emplace_back();
        da_impostor_wall(wall, way[0], way[1], way[2]);
    }
    for (const std::array<float, 3>& way : ways)
    {
        std::array<float, 3> right;
        da_impostor_right(way[0], way[1], way[2], right[0], right[1], right[2]);
        CHECK_NEAR(dot(right, right), 1.f, 1e-5f);
        CHECK_NEAR(dot(right, way), 0.f, 1e-5f);
        // The top of a picture, right x way, points up the model unless the picture looks straight down or up it.
        const float up = right[2] * way[0] - right[0] * way[2];
        CHECK(std::abs(way[1]) > 0.99f || up > 0.f);
    }
}

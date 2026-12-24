// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The picture of the occluders (docs/dead-air/VULKAN_RENDERER.md, "Occluders") against rays through every triangle: nothing
// that can be seen is called hidden, and a wall hides what stands behind it. The bench draws a town and asks about boxes in
// it.
#include "xrCore/xrCore.h"

#include "Layers/Vulkan/Render/OcclusionBuffer.h"

#include "xrCore/Threading/TaskManager.hpp"

#include "check.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <vector>

namespace
{
struct Occluders
{
    struct Triangle
    {
        std::array<u32, 3> corner;
        bool two_sided;
    };
    std::vector<Fvector> points;
    std::vector<Triangle> triangles;

    void quad(const u32 a, const u32 b, const u32 c, const u32 d, const bool two_sided = false)
    {
        triangles.push_back({{a, b, c}, two_sided});
        triangles.push_back({{a, c, d}, two_sided});
    }

    // A box that stands turned about the vertical, seen from without.
    void box(const Fvector& middle, const Fvector& half, const float turn)
    {
        const u32 first = u32(points.size());
        const float c = std::cos(turn), s = std::sin(turn);
        for (u32 i = 0; i != 8; ++i)
        {
            const float x = i & 1 ? half.x : -half.x, y = i & 2 ? half.y : -half.y, z = i & 4 ? half.z : -half.z;
            points.push_back({middle.x + x * c - z * s, middle.y + y, middle.z + x * s + z * c});
        }
        constexpr u32 FACES[6][4] = {{0, 2, 3, 1}, {5, 7, 6, 4}, {4, 6, 2, 0}, {1, 3, 7, 5}, {2, 6, 7, 3}, {4, 0, 1, 5}};
        for (const auto& [i, j, k, l] : FACES)
            quad(first + i, first + j, first + k, first + l);
    }
};

struct View
{
    Fvector eye;
    Fmatrix transform;

    View(const Fvector& from, const Fvector& direction) : eye(from)
    {
        Fmatrix camera, projection;
        camera.build_camera_dir(from, direction, {0.f, 1.f, 0.f});
        projection.build_projection(deg2rad(66.f), 9.f / 16.f, 0.2f, 400.f);
        transform.mul(projection, camera);
    }
};

// Streets of houses on hilly ground.
Occluders town(const u32 houses_a_side)
{
    tests::Random random{5};
    Occluders result;
    constexpr u32 GROUND = 48;
    for (u32 i = 0; i <= GROUND; ++i)
        for (u32 j = 0; j <= GROUND; ++j)
            result.points.push_back({(float(j) - GROUND / 2) * 8.f, random(-1.f, 0.f), (float(i) - GROUND / 2) * 8.f});
    for (u32 i = 0; i != GROUND; ++i)
        for (u32 j = 0; j != GROUND; ++j)
        {
            const u32 at = i * (GROUND + 1) + j;
            result.quad(at, at + GROUND + 1, at + GROUND + 2, at + 1);
        }
    const float border = float(houses_a_side) * 10.f;
    for (u32 i = 0; i != houses_a_side; ++i)
        for (u32 j = 0; j != houses_a_side; ++j)
        {
            const Fvector half{random(4.f, 7.f), random(2.f, 8.f), random(4.f, 7.f)};
            result.box({float(i) * 20.f - border, half.y - 1.f, float(j) * 20.f - border}, half, random(-0.2f, 0.2f));
        }
    return result;
}
} // namespace

using xray::render::OcclusionBuffer;
using xray::render::OcclusionMesh;
using xray::render::screen_of;

namespace
{
constexpr int WIDTH = OcclusionBuffer::WIDTH, HEIGHT = OcclusionBuffer::HEIGHT;

OcclusionMesh mesh_of(const Occluders& occluders)
{
    xr_vector<OcclusionMesh::Triangle> triangles;
    for (const Occluders::Triangle& triangle : occluders.triangles)
        triangles.push_back({{triangle.corner[0], triangle.corner[1], triangle.corner[2]}, triangle.two_sided});
    return {xr_vector<Fvector>(occluders.points.begin(), occluders.points.end()), std::move(triangles)};
}

struct Picture
{
    OcclusionMesh mesh;
    std::unique_ptr<OcclusionBuffer> buffer{std::make_unique<OcclusionBuffer>()};

    explicit Picture(const Occluders& occluders) : mesh(mesh_of(occluders)) {}

    void draw(const View& view) { buffer->draw(mesh, screen_of(view.transform), view.eye); }
    bool hidden(const float left, const float top, const float right, const float bottom, const float depth) const
    {
        return buffer->hidden(left, top, right, bottom, depth);
    }
    int open() const
    {
        int count = 0;
        for (int y = 0; y != HEIGHT; ++y)
            for (int x = 0; x != WIDTH; ++x)
                count += buffer->depth(x, y) >= 1.f;
        return count;
    }
};

// What a ray through a place of the screen meets first: every triangle is asked, in doubles.
class Rays
{
    struct Face
    {
        // A corner's share of the point and the depth, each over the point's distance: a x + b y + c.
        double share[3][3], depth[3];
    };
    std::vector<Face> m_faces;

public:
    Rays(const Occluders& occluders, const View& view)
    {
        const Fmatrix m = screen_of(view.transform);
        for (const auto& [corner, two_sided] : occluders.triangles)
        {
            Fplane plane;
            plane.build(occluders.points[corner[0]], occluders.points[corner[1]], occluders.points[corner[2]]);
            // One that is looked at along its face may be drawn or not.
            if (!two_sided && !(plane.classify(view.eye) > -1e-4f))
                continue;
            double q[3][3], z[3];
            for (int i = 0; i != 3; ++i)
            {
                const Fvector& p = occluders.points[corner[i]];
                q[i][0] = double(p.x) * m.i.x + double(p.y) * m.j.x + double(p.z) * m.k.x + m.c.x;
                q[i][1] = double(p.x) * m.i.y + double(p.y) * m.j.y + double(p.z) * m.k.y + m.c.y;
                q[i][2] = double(p.x) * m._14_ + double(p.y) * m._24_ + double(p.z) * m._34_ + m._44_;
                z[i] = double(p.x) * m.i.z + double(p.y) * m.j.z + double(p.z) * m.k.z + m.c.z;
            }
            Face face{};
            for (int i = 0; i != 3; ++i)
            {
                const auto& a = q[(i + 1) % 3];
                const auto& b = q[(i + 2) % 3];
                for (int j = 0; j != 3; ++j)
                    face.share[i][j] = a[(j + 1) % 3] * b[(j + 2) % 3] - a[(j + 2) % 3] * b[(j + 1) % 3];
            }
            const double volume = q[0][0] * face.share[0][0] + q[0][1] * face.share[0][1] + q[0][2] * face.share[0][2];
            if (std::abs(volume) < 1e-14)
                continue;
            for (int i = 0; i != 3; ++i)
                for (int j = 0; j != 3; ++j)
                {
                    face.share[i][j] /= volume;
                    face.depth[j] += face.share[i][j] * z[i];
                }
            m_faces.push_back(face);
        }
    }

    // Of the screen of 0 to 1; without anything there it is 2.
    double depth(const double x, const double y) const
    {
        const auto at = [&](const double (&f)[3]) { return f[0] * x + f[1] * y + f[2]; };
        double nearest = 2.;
        for (const Face& face : m_faces)
        {
            const double a = at(face.share[0]), b = at(face.share[1]), c = at(face.share[2]), z = at(face.depth);
            if (a >= -1e-12 && b >= -1e-12 && c >= -1e-12 && a + b + c > 0. && z >= -1e-12)
                nearest = std::min(nearest, z);
        }
        return nearest;
    }
};

// Loose triangles, houses, or crumpled sheets with holes, whose faces look here and there.
Occluders random_occluders(tests::Random& random, const u32 kind)
{
    Occluders result;
    const auto anywhere = [&](const float reach) {
        return Fvector{random(-reach, reach), random(-reach, reach) * 0.4f, random(-reach, reach)};
    };
    if (kind == 0)
        for (u32 i = 0; i != 25; ++i)
        {
            const Fvector middle = anywhere(15.f);
            const float size = random(0.3f, 9.f);
            for (int corner = 0; corner != 3; ++corner)
            {
                Fvector p{random(-size, size), random(-size, size), random(-size, size)};
                result.points.push_back(p.add(middle));
            }
            result.triangles.push_back({{i * 3, i * 3 + 1, i * 3 + 2}, random.below(2) != 0});
        }
    else if (kind == 1)
        for (u32 i = 0; i != 12; ++i)
            result.box(anywhere(20.f), {random(0.2f, 5.f), random(0.2f, 5.f), random(0.2f, 5.f)}, random(0.f, PI_MUL_2));
    else
        for (u32 sheet = 0; sheet != 3; ++sheet)
        {
            constexpr u32 SIDE = 9;
            const u32 first = u32(result.points.size());
            const Fvector middle = anywhere(8.f);
            const float step = random(0.3f, 2.5f);
            Fmatrix turn;
            turn.setXYZ(random(0.f, PI_MUL_2), random(0.f, PI_MUL_2), random(0.f, PI_MUL_2));
            for (u32 i = 0; i != SIDE; ++i)
                for (u32 j = 0; j != SIDE; ++j)
                {
                    Fvector p{(float(j) - 4.f + random(-0.4f, 0.4f)) * step, (float(i) - 4.f + random(-0.4f, 0.4f)) * step,
                        random(-0.6f, 0.6f) * step};
                    turn.transform_dir(p);
                    result.points.push_back(p.add(middle));
                }
            for (u32 i = 0; i + 1 != SIDE; ++i)
                for (u32 j = 0; j + 1 != SIDE; ++j)
                {
                    const u32 at = first + i * SIDE + j;
                    if (random.below(30))
                        result.quad(at, at + SIDE, at + SIDE + 1, at + 1, true);
                    if (random.below(3) == 0 && !result.triangles.empty())
                        std::swap(result.triangles.back().corner[0], result.triangles.back().corner[1]);
                }
        }
    return result;
}

View random_view(tests::Random& random)
{
    const Fvector from{random(-9.f, 9.f), random(-1.5f, 1.5f), random(-9.f, 9.f)};
    const float turn = random(0.f, PI_MUL_2);
    Fvector direction{std::sin(turn), random(-0.4f, 0.4f), std::cos(turn)};
    return {from, direction.normalize()};
}

const View ahead{{0.f, 0.f, 0.f}, {0.f, 0.f, 1.f}};

// Depth of the view at a distance.
float depth_at(const float distance) { return (distance * ahead.transform.k.z + ahead.transform.c.z) / distance; }

// An upright rectangle at a distance that looks at the eye.
Occluders wall(const float left, const float bottom, const float right, const float top, const float distance)
{
    Occluders result;
    result.points = {{left, top, distance}, {right, top, distance}, {right, bottom, distance}, {left, bottom, distance}};
    result.quad(0, 1, 2, 3);
    return result;
}
} // namespace

TEST(occlusion, what_a_ray_reaches_is_never_called_hidden)
{
    tests::Random random{31};
    int drawn = 0, filled = 0, hidden = 0;
    for (u32 scene = 0; scene != 24; ++scene)
    {
        const Occluders occluders = random_occluders(random, scene % 3);
        const View view = random_view(random);
        const Rays rays(occluders, view);
        Picture picture(occluders);
        picture.draw(view);
        drawn += int(picture.buffer->triangles_drawn());

        for (int y = 0; y != HEIGHT; ++y)
            for (int x = 0; x != WIDTH; ++x)
            {
                const float depth = picture.buffer->depth(x, y);
                if (depth >= 1.f)
                    continue;
                ++filled;
                // At the corners a gap shows first.
                const double u = random.below(2) ? random(0.f, 1.f) : random.below(2) ? 1e-4 : 1. - 1e-4;
                const double v = random.below(2) ? random(0.f, 1.f) : random.below(2) ? 1e-4 : 1. - 1e-4;
                const double seen = rays.depth((x + u) / WIDTH, (y + v) / HEIGHT);
                CHECK(seen <= depth, "scene %u, pixel %d %d: %.8f is seen through %.8f", scene, x, y, seen, depth);
            }

        for (int i = 0; i != 2000; ++i)
        {
            const float width = random(0.f, random.below(5) ? 0.05f : 0.5f), height = width * random(0.3f, 2.f);
            const float left = random(-0.1f, 1.f), top = random(-0.1f, 1.f);
            const float depth = depth_at(random(1.f, 60.f));
            if (!picture.hidden(left, top, left + width, top + height, depth))
                continue;
            ++hidden;
            const double x = std::clamp(left + width * random(0.f, 1.f), 0.f, 1.f);
            const double y = std::clamp(top + height * random(0.f, 1.f), 0.f, 1.f);
            const double seen = rays.depth(x, y);
            CHECK(seen <= depth, "scene %u, question %d: %.8f is seen, %.8f is called hidden", scene, i, seen, depth);
        }
    }
    CHECK(drawn > 100 && filled > 30000 && hidden > 100, "%d triangles, %d pixels, %d hidden", drawn, filled, hidden);
}

TEST(occlusion, a_wall_hides_what_stands_behind_it)
{
    Picture picture(wall(-30.f, -20.f, 30.f, 20.f, 10.f));
    picture.draw(ahead);
    CHECK(picture.open() == 0, "%d pixels are open", picture.open());
    CHECK_NEAR(picture.buffer->depth(5, 7), depth_at(10.f), 1e-6f);
    CHECK(picture.hidden(0.f, 0.f, 1.f, 1.f, depth_at(10.1f)));
    CHECK(picture.hidden(0.4f, 0.4f, 0.41f, 0.42f, depth_at(10.1f)));
    CHECK(!picture.hidden(0.4f, 0.4f, 0.41f, 0.42f, depth_at(9.9f)));

    // From behind it hides nothing.
    picture.draw({{0.f, 0.f, 20.f}, {0.f, 0.f, -1.f}});
    CHECK(picture.open() == WIDTH * HEIGHT && picture.buffer->triangles_drawn() == 0);
}

TEST(occlusion, the_seams_of_a_sheet_are_closed)
{
    for (u32 seed = 0; seed != 8; ++seed)
    {
        tests::Random random{seed + 1};
        constexpr u32 SIDE = 13;
        Occluders sheet;
        for (u32 i = 0; i != SIDE; ++i)
            for (u32 j = 0; j != SIDE; ++j)
            {
                const float x = (float(j) - 6.f) * 2.2f, y = (6.f - float(i)) * 1.5f;
                sheet.points.push_back({x + random(-0.6f, 0.6f), y + random(-0.4f, 0.4f), 10.f + random(-0.15f, 0.15f)});
            }
        for (u32 i = 0; i + 1 != SIDE; ++i)
            for (u32 j = 0; j + 1 != SIDE; ++j)
            {
                const u32 a = i * SIDE + j, b = a + 1, c = b + SIDE, d = a + SIDE;
                random.below(2) ? sheet.quad(a, b, c, d) : sheet.quad(b, c, d, a);
            }
        Picture picture(sheet);
        picture.draw(ahead);
        CHECK(picture.open() == 0, "sheet %u: %d pixels are open", seed, picture.open());
        CHECK(picture.hidden(0.f, 0.f, 1.f, 1.f, depth_at(10.3f)), "sheet %u", seed);
    }
}

TEST(occlusion, a_gap_narrower_than_a_pixel_is_seen_through)
{
    // At ten metres a pixel is some nine centimetres wide.
    Occluders halves = wall(-30.f, -20.f, 1.f, 20.f, 10.f);
    const Occluders right = wall(1.02f, -20.f, 30.f, 20.f, 10.f);
    halves.points.insert(halves.points.end(), right.points.begin(), right.points.end());
    halves.quad(4, 5, 6, 7);
    Picture picture(halves);
    picture.draw(ahead);
    CHECK(picture.open() >= HEIGHT && picture.open() <= 2 * HEIGHT, "%d pixels are open", picture.open());

    Fvector4 gap;
    screen_of(ahead.transform).transform(gap, Fvector{1.01f, 0.f, 10.f});
    const float x = gap.x;
    CHECK(!picture.hidden(x - 0.001f, 0.2f, x + 0.001f, 0.3f, depth_at(20.f)));
    CHECK(picture.hidden(x + 0.02f, 0.2f, x + 0.03f, 0.3f, depth_at(20.f)));
}

TEST(occlusion, the_top_of_the_screen_is_its_beginning)
{
    Picture picture(wall(-30.f, 0.5f, 30.f, 20.f, 10.f));
    picture.draw(ahead);
    CHECK(picture.hidden(0.2f, 0.f, 0.8f, 0.4f, depth_at(20.f)));
    CHECK(!picture.hidden(0.2f, 0.6f, 0.8f, 1.f, depth_at(20.f)));
}

TEST(occlusion, off_the_screen_the_border_answers)
{
    Picture picture(wall(-30.f, -20.f, 0.f, 20.f, 10.f));
    picture.draw(ahead);
    const float behind = depth_at(20.f);
    CHECK(picture.hidden(-3.f, 0.2f, -2.f, 0.3f, behind));
    CHECK(!picture.hidden(2.f, 0.2f, 3.f, 0.3f, behind));
    CHECK(!picture.hidden(-1e9f, -1e9f, 1e9f, 1e9f, behind));

    // What is no rectangle, or has no depth, is not hidden.
    const float nan = std::nanf("");
    CHECK(!picture.hidden(0.3f, 0.2f, 0.2f, 0.3f, behind));
    CHECK(!picture.hidden(nan, 0.2f, 0.3f, 0.3f, behind));
    CHECK(!picture.hidden(0.1f, 0.2f, 0.3f, nan, behind));
    CHECK(!picture.hidden(0.1f, 0.2f, 0.3f, 0.3f, nan));
}

TEST(occlusion, many_threads_ask_at_once)
{
    Picture picture(town(12));
    picture.draw({{3.f, 1.5f, -90.f}, {0.f, 0.f, 1.f}});
    CHECK(TaskScheduler, "the test is of many threads");

    const auto ask = [&](const size_t part) {
        tests::Random random{u32(part) + 1};
        u32 hidden = 0;
        for (int i = 0; i != 4000; ++i)
        {
            const float left = random(0.f, 1.f), top = random(0.f, 1.f), size = random(0.f, 0.1f);
            hidden = hidden * 31 + picture.hidden(left, top, left + size, top + size, depth_at(random(1.f, 200.f)));
        }
        return hidden;
    };
    std::array<u32, 32> alone, together;
    for (size_t i = 0; i != alone.size(); ++i)
        alone[i] = ask(i);
    TaskScheduler->ForEachIndex("occlusion: ask", together.size(), [&](const size_t i) { together[i] = ask(i); });
    CHECK(alone == together);
}

// How long a picture of a town takes and a question about a box in it, and how many of the boxes are hidden.
TEST(occlusion_bench, a_town)
{
    for (const u32 houses : {6u, 18u})
    {
        const Occluders occluders = town(houses);
        Picture picture(occluders);
        tests::Random random{17};
        double drawing = 0., asking = 0.;
        size_t hidden = 0, asked = 0;
        constexpr int VIEWS = 64;
        for (int i = 0; i != VIEWS; ++i)
        {
            const float turn = random(0.f, PI_MUL_2);
            const View view({random(-60.f, 60.f), 1.7f, random(-60.f, 60.f)}, {std::sin(turn), 0.f, std::cos(turn)});
            double best = 1e9;
            for (int pass = 0; pass != 5; ++pass)
            {
                const tests::Stopwatch watch;
                picture.draw(view);
                best = std::min(best, watch.ms());
            }
            drawing += best;

            struct Question
            {
                float left, top, right, bottom, depth;
            };
            std::vector<Question> questions;
            const Fmatrix& m = view.transform;
            while (questions.size() != 4096)
            {
                const Fvector p{random(-150.f, 150.f), random(0.f, 4.f), random(-150.f, 150.f)};
                const float w = p.x * m._14_ + p.y * m._24_ + p.z * m._34_ + m._44_;
                if (w < 2.f)
                    continue;
                const float x = (p.x * m.i.x + p.y * m.j.x + p.z * m.k.x + m.c.x) / w * 0.5f + 0.5f;
                const float y = (p.x * m.i.y + p.y * m.j.y + p.z * m.k.y + m.c.y) / w * -0.5f + 0.5f;
                if (x < 0.f || x > 1.f || y < 0.f || y > 1.f)
                    continue;
                // About a metre.
                const float wide = 0.4f / w, high = wide * 16.f / 9.f;
                const float depth = (p.x * m.i.z + p.y * m.j.z + p.z * m.k.z + m.c.z) / w;
                questions.push_back({x - wide, y - high, x + wide, y + high, depth});
            }
            const tests::Stopwatch watch;
            for (const Question& question : questions)
                hidden += picture.hidden(question.left, question.top, question.right, question.bottom, question.depth);
            asking += watch.ms();
            asked += questions.size();
        }
        printf("    %5zu triangles: %.3f ms a picture, %.0f ns a question, %.1f%% hidden\n", occluders.triangles.size(),
            drawing / VIEWS, asking * 1e6 / double(asked), 100. * double(hidden) / double(asked));
    }
}

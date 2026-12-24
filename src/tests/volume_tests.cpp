// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The volume of a trigger, an anomaly or a restrictor against slow answers: its surface sampled, a ray walked, and the six
// planes of a box as release 1.6.8 built them.
#include "xrCore/xrCore.h"
#include "xrCore/_plane.h"

#include "Common/math/Volume.h"

#include "check.h"

namespace
{
Fmatrix box_matrix(float heading, float pitch, const Fvector& size, const Fvector& centre)
{
    Fmatrix turn, size_matrix, box;
    turn.setHPB(heading, pitch, 0.3f);
    size_matrix.scale(size);
    box.mul_43(turn, size_matrix);
    box.c = centre;
    return box;
}

// Stretched along the world after it was turned, as some boxes of the levels are.
Fmatrix slanted_matrix()
{
    Fmatrix stretch, box;
    stretch.scale(2.f, 1.f, 0.5f);
    box.mul_43(stretch, box_matrix(0.7f, 0.4f, { 1.f, 2.f, 1.5f }, { 0.5f, -1.f, 2.f }));
    return box;
}

float sampled_distance(const Fmatrix& box, const Fvector& point)
{
    constexpr int STEPS = 80;
    float nearest = FLT_MAX;
    for (int axis = 0; axis < 3; ++axis)
        for (float side : { -.5f, .5f })
            for (int a = 0; a <= STEPS; ++a)
                for (int b = 0; b <= STEPS; ++b)
                {
                    Fvector place;
                    place[axis] = side;
                    place[(axis + 1) % 3] = float(a) / STEPS - .5f;
                    place[(axis + 2) % 3] = float(b) / STEPS - .5f;
                    box.transform_tiny(place);
                    nearest = std::min(nearest, place.distance_to(point));
                }
    return nearest;
}

bool within(const Fmatrix& box, const Fvector& point)
{
    Fmatrix back;
    back.invert_b(box);
    Fvector place;
    back.transform_tiny(place, point);
    return std::abs(place.x) < .5f && std::abs(place.y) < .5f && std::abs(place.z) < .5f;
}

bool released_touches(const Fmatrix& box, const Fsphere& sphere)
{
    const Fvector corners[] = { { -.5f, -.5f, -.5f }, { -.5f, -.5f, .5f }, { -.5f, .5f, .5f }, { -.5f, .5f, -.5f },
        { .5f, .5f, .5f }, { .5f, .5f, -.5f }, { .5f, -.5f, .5f }, { .5f, -.5f, -.5f } };
    constexpr int planes[][3] = { { 0, 3, 5 }, { 1, 2, 3 }, { 6, 5, 4 }, { 4, 2, 1 }, { 3, 2, 4 }, { 1, 0, 6 } };
    Fvector placed[8];
    for (int i = 0; i < 8; ++i)
        box.transform_tiny(placed[i], corners[i]);
    for (const auto& [a, b, c] : planes)
    {
        Fplane plane;
        plane.build(placed[a], placed[b], placed[c]);
        if (plane.classify(sphere.P) > sphere.R)
            return false;
    }
    return true;
}

Fvector somewhere(tests::Random& random, float reach)
{
    return { random(-reach, reach), random(-reach, reach), random(-reach, reach) };
}
} // namespace

TEST(volume, distance_is_to_the_surface)
{
    tests::Random random;
    const Fmatrix boxes[] = { box_matrix(0.f, 0.f, { 2.f, 4.f, 2.f }, { 0.f, -3.f, 0.f }),
        box_matrix(1.1f, -0.6f, { 0.4f, 3.f, 5.f }, { 1.f, 0.f, -2.f }), slanted_matrix() };
    for (const Fmatrix& box : boxes)
    {
        const Volume::Part part(box);
        for (int i = 0; i < 60; ++i)
        {
            const Fvector point = somewhere(random, 6.f);
            const float sampled = sampled_distance(box, point) * (within(box, point) ? -1.f : 1.f);
            CHECK_NEAR(part.distance(point), sampled, 0.06f, "at %.2f %.2f %.2f", point.x, point.y, point.z);
        }
    }

    const Volume::Part ball(Fsphere{ { 1.f, 2.f, 3.f }, 1.5f });
    CHECK_NEAR(ball.distance({ 1.f, 2.f, 3.f }), -1.5f, 1e-6f);
    CHECK_NEAR(ball.distance({ 1.f, 2.f, 7.f }), 2.5f, 1e-6f);
}

TEST(volume, a_box_is_touched_as_released_but_past_its_edges)
{
    tests::Random random;
    const Fmatrix boxes[] = { box_matrix(0.4f, 0.2f, { 3.f, 2.f, 6.f }, { 0.f, 1.f, 0.f }), slanted_matrix() };
    for (const Fmatrix& box : boxes)
    {
        const Volume::Part part(box);
        for (int i = 0; i < 2000; ++i)
        {
            // What asks for a navigation node or a point.
            const Fsphere small{ somewhere(random, 5.f), EPS_L };
            CHECK(part.touches(small) == released_touches(box, small), "at %.3f %.3f %.3f", VPUSH(small.P));

            const Fsphere body{ somewhere(random, 5.f), random(0.1f, 1.f) };
            CHECK(!part.touches(body) || released_touches(box, body), "at %.3f %.3f %.3f", VPUSH(body.P));
        }
    }
}

TEST(volume, a_ray_meets_what_a_walk_along_it_meets)
{
    tests::Random random;
    const Volume::Part parts[] = { Volume::Part(Fsphere{ { 0.5f, 0.f, 1.f }, 1.2f }),
        Volume::Part(box_matrix(0.8f, 0.5f, { 1.f, 2.f, 3.f }, { 0.f, 0.f, 0.f })), Volume::Part(slanted_matrix()) };
    for (const Volume::Part& part : parts)
        for (int i = 0; i < 400; ++i)
        {
            const Fvector start = somewhere(random, 5.f);
            Fvector direction = somewhere(random, 1.f);
            if (direction.magnitude() < 0.1f)
                continue;
            direction.normalize();
            const bool inside = part.distance(start) < 0.f;

            float walked = 0.f, passed = FLT_MAX;
            for (; walked < 8.f; walked += 0.01f)
            {
                const float away = part.distance(Fvector(start).mad(direction, walked));
                passed = std::min(passed, inside ? -away : away);
                if (inside != (away < 0.f))
                    break;
            }

            float range = 8.f;
            bool from_within;
            const bool met = part.meets(start, direction, range, from_within);
            if (walked < 7.9f)
            {
                CHECK(met && from_within == inside, "ray %d", i);
                CHECK_NEAR(range, inside && !part.ball() ? 0.f : walked, 0.011f, "ray %d", i);
            }
            else if (passed > 0.02f && !inside)
                CHECK(!met, "ray %d, passed by at %.3f", i, passed);
        }
}

TEST(volume, bounds_hold_every_part)
{
    Volume volume;
    volume.add(Volume::Part(Fsphere{ { 0.f, 0.f, 0.f }, 1.56f }));
    CHECK_NEAR(volume.ball().R, 1.56f, 1e-6f);

    const Fmatrix box = box_matrix(0.3f, 0.f, { 2.f, 4.f, 2.f }, { 0.f, -3.04f, 0.f });
    volume.add(Volume::Part(box));
    Fbox bounds;
    bounds.invalidate();
    bounds.modify(-1.56f, -1.56f, -1.56f);
    bounds.modify(1.56f, 1.56f, 1.56f);
    Fbox corners;
    corners.identity();
    corners.xform(box);
    bounds.merge(corners);
    CHECK(volume.box().vMin.similar(bounds.vMin, 1e-4f) && volume.box().vMax.similar(bounds.vMax, 1e-4f));

    float distance;
    const Volume::Part* part = volume.nearest({ 0.f, -4.f, 0.f }, distance);
    CHECK(part == &volume.parts()[1]);
    CHECK(distance < 0.f);
    CHECK(volume.nearest({ 0.f, 1.f, 0.f }, distance) == &volume.parts()[0]);
    CHECK(volume.touches({ { 0.f, 2.f, 0.f }, 0.5f }));
    CHECK(!volume.touches({ { 0.f, 2.f, 0.f }, 0.4f }));
    CHECK(!Volume().touches({ {}, 100.f }));
}

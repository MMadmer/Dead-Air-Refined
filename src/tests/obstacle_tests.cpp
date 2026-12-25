// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The box a creature walks round a body by (src/xrGame/base/min_obb.cpp, asked by ai_obstacle.cpp).
#include "xrCore/xrCore.h"
#include "xrCore/_fbox.h"

#include "xrGame/base/magic_box3.h"

#include "check.h"

#include <algorithm>
#include <vector>

namespace
{
// The corners of a few boxes of one body, turned and set down somewhere on a level.
std::vector<Fvector> body(tests::Random& random, int bones)
{
    Fmatrix place;
    place.setHPB(random(-3.f, 3.f), random(-0.4f, 0.4f), random(-0.4f, 0.4f));
    place.c.set(random(-300.f, 300.f), random(-20.f, 40.f), random(-300.f, 300.f));
    std::vector<Fvector> points;
    for (int bone = 0; bone < bones; ++bone)
    {
        const Fvector middle{random(-0.8f, 0.8f), random(-0.8f, 0.8f), random(-0.8f, 0.8f)};
        const Fvector half{random(0.05f, 0.6f), random(0.05f, 0.6f), random(0.05f, 0.6f)};
        for (int corner = 0; corner < 8; ++corner)
        {
            Fvector at{corner & 1 ? half.x : -half.x, corner & 2 ? half.y : -half.y, corner & 4 ? half.z : -half.z};
            place.transform_tiny(points.emplace_back(), at.add(middle));
        }
    }
    return points;
}
} // namespace

// Whichever way the search turned it, the box stands where the body stands and touches it on all six sides.
TEST(obstacle, the_least_box_holds_its_body)
{
    tests::Random random{20261224};
    for (int round = 0; round < 200; ++round)
    {
        const std::vector<Fvector> points = body(random, 1 + round % 9);
        const MagicBox3 box = MagicMinBox(int(points.size()), points.data());

        float volume = 8.f;
        for (int axis = 0; axis < 3; ++axis)
        {
            float from = flt_max, to = -flt_max;
            for (const Fvector& point : points)
            {
                const float at = Fvector().sub(point, box.Center()).dotproduct(box.Axis(axis));
                from = std::min(from, at);
                to = std::max(to, at);
            }
            CHECK_NEAR(box.Axis(axis).magnitude(), 1.f, 1e-4f);
            CHECK_NEAR(from, -box.Extent(axis), 2e-3f);
            CHECK_NEAR(to, box.Extent(axis), 2e-3f);
            volume *= box.Extent(axis);
        }
        CHECK_NEAR(box.Axis(0).dotproduct(box.Axis(1)), 0.f, 1e-4f);
        CHECK_NEAR(box.Axis(1).dotproduct(box.Axis(2)), 0.f, 1e-4f);

        // The box along the axes of the world is the first one the search looks at.
        Fbox straight;
        straight.invalidate();
        for (const Fvector& point : points)
            straight.modify(point);
        Fvector size;
        straight.getsize(size);
        CHECK(volume <= size.x * size.y * size.z * 1.01f, "round %d: %f of %f", round, volume, size.x * size.y * size.z);
    }
}

// The points go in fours: how many are left over changes nothing.
TEST(obstacle, a_point_told_twice_changes_no_box)
{
    tests::Random random{7};
    for (int more = 1; more < 5; ++more)
    {
        std::vector<Fvector> points = body(random, 2);
        const MagicBox3 box = MagicMinBox(int(points.size()), points.data());
        points.insert(points.end(), size_t(more), points[size_t(more)]);
        const MagicBox3 again = MagicMinBox(int(points.size()), points.data());
        CHECK_NEAR(box.Center().distance_to(again.Center()), 0.f, 1e-6f);
        for (int axis = 0; axis < 3; ++axis)
            CHECK_NEAR(box.Extent(axis), again.Extent(axis), 1e-6f);
    }
}

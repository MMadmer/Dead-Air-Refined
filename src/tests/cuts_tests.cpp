// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The exact cut of a level's triangles by a region (xrCore/XMS/xms_cut_clip.h, XMS_ARCHITECTURE.md 8.4). Another
// implementation of the algorithm is held to the same cases and numbers.
#include "xrCore/stdafx.h"

#include "xrCore/XMS/xms_cut_clip.h"

#include "check.h"

namespace
{
// A ground region at the origin: 20 x 8 m turned a quarter about +Y, so it spans |x| <= 4, |z| <= 10 in the
// world; the old ground is flat at 0 and the band is half a metre.
const float flat[4] = {0.f, 0.f, 0.f, 0.f};
const XMS::Cut::Region ground{1, {0.f, 0.f, 0.f}, {10.f, 5.f, 4.f}, 1.5707964f, 0.5f, 2, 2, flat};

struct Tri
{
    float a[3], b[3], c[3];
};

// The point of a result in the world, from its weights.
void place(const Tri& t, const float w[3], float out[3])
{
    for (int k = 0; k < 3; ++k)
        out[k] = t.a[k] * w[0] + t.b[k] * w[1] + t.c[k] * w[2];
}

float area_y(const float p[3], const float q[3], const float r[3])
{
    return 0.5f * ((q[2] - p[2]) * (r[0] - p[0]) - (q[0] - p[0]) * (r[2] - p[2]));
}
} // namespace

TEST(cuts, a_triangle_over_the_edge_keeps_what_is_beyond_it)
{
    // Straddling the rectangle's edge x = 4: the part beyond it stays, one triangle of 16/3 m2 with the winding.
    XMS::Cut::Result out;
    const Tri t{{2.f, 0.f, -2.f}, {8.f, 0.f, 0.f}, {2.f, 0.f, 2.f}};
    const bool replaced = XMS::Cut::ClipTriangle(ground, t.a, t.b, t.c, out);
    CHECK(replaced && out.triangles == 1, "straddling: replaced by one triangle");
    if (replaced && out.triangles == 1)
    {
        float p[3][3];
        bool beyond = true;
        for (int k = 0; k < 3; ++k)
        {
            place(t, out.weights[out.indices[0][k]], p[k]);
            beyond = beyond && p[k][0] >= 4.f - 1e-5f;
        }
        const float area = area_y(p[0], p[1], p[2]);
        const float original = area_y(t.a, t.b, t.c);
        CHECK(beyond, "straddling: every point at x >= 4");
        CHECK(std::abs(std::abs(area) - 16.f / 3.f) < 1e-4f, "straddling: area 16/3");
        CHECK((area > 0.f) == (original > 0.f), "straddling: winding kept");
    }
}

TEST(cuts, a_triangle_on_the_old_ground_is_gone)
{
    // Inside and on the old ground (0.2 m above it): gone.
    XMS::Cut::Result out;
    const Tri t{{-1.f, 0.2f, -1.f}, {1.f, 0.2f, -1.f}, {-1.f, 0.2f, 1.f}};
    const bool replaced = XMS::Cut::ClipTriangle(ground, t.a, t.b, t.c, out);
    CHECK(replaced && out.triangles == 0, "inside: removed");
}

TEST(cuts, a_triangle_outside_stays_whole)
{
    // Outside the rectangle: kept whole.
    XMS::Cut::Result out;
    const Tri t{{20.f, 0.f, 20.f}, {22.f, 0.f, 20.f}, {20.f, 0.f, 22.f}};
    CHECK(!XMS::Cut::ClipTriangle(ground, t.a, t.b, t.c, out), "outside: kept whole");
}

TEST(cuts, a_triangle_off_the_old_ground_stays_whole)
{
    // Inside but 2 m above the old ground, off its band: kept whole.
    XMS::Cut::Result out;
    const Tri t{{-1.f, 2.f, -1.f}, {1.f, 2.f, -1.f}, {-1.f, 2.f, 1.f}};
    CHECK(!XMS::Cut::ClipTriangle(ground, t.a, t.b, t.c, out), "off the band: kept whole");
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The kernels (src/xrCore/Simd/Kernels.h): what every level of instructions answers is what the plain code answers.
#include "xrCore/xrCore.h"
#include "xrCore/Cpu.h"
#include "xrCore/Simd/Kernels.h"
#include "xrCDB/Frustum.h"

#include "check.h"

#include <bit>
#include <random>
#include <vector>

namespace
{
// The levels this processor has.
std::vector<simd::Level> levels()
{
    std::vector<simd::Level> have{ simd::Level::Base };
    if (CPU::Has().avx2)
        have.push_back(simd::Level::Avx2);
    if (CPU::Has().avx512)
        have.push_back(simd::Level::Avx512);
    return have;
}

CFrustum view_of(std::mt19937& dice)
{
    std::uniform_real_distribution<float> turn(-PI, PI), tilt(-1.2f, 1.2f), place(-50.f, 50.f);
    Fmatrix view, projection, full;
    view.setHPB(turn(dice), tilt(dice), 0.f);
    view.c.set(place(dice), place(dice), place(dice));
    view.invert();
    projection.build_projection(deg2rad(75.f), 9.f / 16.f, 0.1f, 200.f);
    full.mul(projection, view);
    CFrustum frustum;
    frustum.CreateFromMatrix(full, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);
    return frustum;
}
} // namespace

TEST(simd, boxes_are_culled_as_one_by_one)
{
    std::mt19937 dice(1);
    std::uniform_real_distribution<float> place(-150.f, 150.f), size(0.f, 12.f);
    u32 seen = 0, hidden = 0;
    for (u32 round = 0; round < 2000; ++round)
    {
        const CFrustum frustum = view_of(dice);
        CullBoxes boxes;
        u32 wanted = 0;
        for (u32 i = 0; i < CullBoxes::COUNT; ++i)
        {
            Fbox box;
            box.vMin.set(place(dice), place(dice), place(dice));
            box.vMax.set(box.vMin.x + size(dice), box.vMin.y + size(dice), box.vMin.z + size(dice));
            set_box(boxes, i, box);
            u32 mask = frustum.getMask();
            wanted |= u32(frustum.testAABB(box.data(), mask) != fcvNone) << i;
        }
        seen += std::popcount(wanted);
        hidden += CullBoxes::COUNT - std::popcount(wanted);
        for (const simd::Level level : levels())
        {
            const u32 got = simd::cull.at(level).boxes(&frustum.planes[0].n.x, u32(frustum.p_count), boxes);
            CHECK(got == wanted, "%s: %x where %x is seen", simd::name(level), got, wanted);
        }
    }
    CHECK(seen > 1000 && hidden > 1000, "%u seen, %u hidden: the boxes say little", seen, hidden);
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Simd/Lanes.h"
#include "Cull.h"

namespace simd::XR_LEVEL
{
static std::uint32_t boxes(const float* planes, const std::uint32_t count, const CullBoxes& boxes)
{
    constexpr std::uint32_t ALL = (1u << CullBoxes::COUNT) - 1;
    std::uint32_t behind = 0;
    for (const float* plane = planes; plane != planes + count * 4; plane += 4)
    {
        // Of each box the corner that lies farthest against the normal: behind the plane with it is the whole box.
        const float* corner[3];
        for (int axis = 0; axis < 3; ++axis)
            corner[axis] = plane[axis] < 0.f ? boxes.high[axis] : boxes.low[axis];
        const F x = all(plane[0]), y = all(plane[1]), z = all(plane[2]), d = all(plane[3]);
        for (std::uint32_t i = 0; i < CullBoxes::COUNT; i += LANES)
        {
            const F distance = load(corner[0] + i) * x + load(corner[1] + i) * y + load(corner[2] + i) * z + d;
            behind |= bits(less(all(0.f), distance)) << i;
        }
        if (behind == ALL)
            break;
    }
    return ~behind & ALL;
}

static std::uint32_t spheres(const float* planes, const std::uint32_t count, const CullSpheres& spheres)
{
    constexpr std::uint32_t ALL = (1u << CullSpheres::COUNT) - 1;
    std::uint32_t behind = 0;
    for (const float* plane = planes; plane != planes + count * 4 && behind != ALL; plane += 4)
    {
        const F x = all(plane[0]), y = all(plane[1]), z = all(plane[2]), d = all(plane[3]);
        for (std::uint32_t i = 0; i < CullSpheres::COUNT; i += LANES)
        {
            const F distance = load(spheres.centre[0] + i) * x + load(spheres.centre[1] + i) * y + load(spheres.centre[2] + i) * z + d;
            behind |= bits(less(load(spheres.radius + i), distance)) << i;
        }
    }
    return ~behind & ALL;
}

const CullKernels cull{ boxes, spheres };
} // namespace simd::XR_LEVEL

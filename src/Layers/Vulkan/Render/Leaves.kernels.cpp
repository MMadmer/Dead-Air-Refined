// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Simd/Lanes.h"
#include "LeafLanes.h"

namespace simd::XR_LEVEL
{
using namespace xray::render;

// The arrays lie at multiples of 16 bytes, which saves the base level a load of its own for each.
XR_LANES F lane(const float* at)
{
#if XR_AVX2
    return load(at);
#else
    return _mm_load_ps(at);
#endif
}

XR_LANES F dot(const F (&a)[3], F x, F y, F z) { return a[0] * x + a[1] * y + a[2] * z; }

static std::uint64_t seen(const LeafLanes& group, const LeafSide* const* sides, const std::uint32_t count,
    std::uint64_t wanted)
{
    for (std::uint32_t i = 0; i < count && wanted; ++i)
    {
        const LeafSide& side = *sides[i];
        const F normal[3]{ all(side.normal[0]), all(side.normal[1]), all(side.normal[2]) };
        const F size[3]{ all(side.size[0]), all(side.size[1]), all(side.size[2]) };
        const F distance = all(side.distance);
        std::uint64_t outside = 0;
        for (std::uint32_t at = 0; at < LeafLanes::Size; at += LANES)
        {
            const F sphere = dot(normal, lane(group.x + at), lane(group.y + at), lane(group.z + at)) + distance;
            const F middle = dot(normal, lane(group.box_centre[0] + at), lane(group.box_centre[1] + at),
                lane(group.box_centre[2] + at)) + distance;
            const F half = dot(size, lane(group.box_half[0] + at), lane(group.box_half[1] + at),
                lane(group.box_half[2] + at));
            outside |= std::uint64_t(bits(m_or(less(lane(group.radius + at), sphere), less(half, middle)))) << at;
        }
        wanted &= ~outside;
    }
    return wanted;
}

static std::uint64_t measure(const LeafLanes& group, const LeafMeasure& by, const std::uint64_t drawn)
{
    const F camera[3]{ all(by.camera[0]), all(by.camera[1]), all(by.camera[2]) };
    const F nothing = all(by.nothing), zoom = all(by.zoom), least = all(by.least);
    const F one = all(1.f), further = all(by.band);
#if !XR_AVX2
    const F longer = _mm_xor_ps(one, further);
#endif
#if !XR_AVX512
    static constexpr std::int32_t LANE_BITS[]{ 1, 2, 4, 8, 16, 32, 64, 128 };
    const I lanes = load(LANE_BITS);
#endif
    std::uint64_t verdict = 0;
    for (std::uint32_t at = 0; at < LeafLanes::Size; at += LANES)
    {
        const F dx = lane(group.x + at) - camera[0], dy = lane(group.y + at) - camera[1],
                dz = lane(group.z + at) - camera[2];
        const F away = dx * dx + dy * dy + dz * dz + nothing;
#if XR_AVX512
        const M before = M(drawn >> at);
#else
        const M before = equal(both(all(std::int32_t(drawn >> at)), lanes), lanes);
#endif
#if XR_AVX2
        const F band = choose(before, further, one);
#else
        const F band = _mm_xor_ps(one, _mm_and_ps(before, longer));
#endif
        const M worth = less_equal(away * zoom, lane(group.reach + at) * band);
        const M large = less(away * least, lane(group.bulk + at) * band);
        verdict |= std::uint64_t(bits(m_and(worth, large))) << at;
    }
    return verdict;
}

const LeafKernels leaves{ seen, measure };
} // namespace simd::XR_LEVEL

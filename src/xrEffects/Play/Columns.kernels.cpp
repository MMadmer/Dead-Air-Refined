// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrEffects/Play/Columns.h"

#include "xrCore/Simd/Lanes.h"

namespace simd::XR_LEVEL
{
namespace
{
XR_LANES M used(const std::size_t from, const std::size_t lanes)
{
    return less(plus(count_up(), all(std::int32_t(from))), all(std::int32_t(lanes)));
}

XR_LANES float least_of(const F v)
{
    alignas(64) float numbers[LANES];
    store(numbers, v);
    float least = numbers[0];
    for (int i = 1; i < LANES; ++i)
        least = numbers[i] < least ? numbers[i] : least;
    return least;
}
XR_LANES float greatest_of(const F v)
{
    alignas(64) float numbers[LANES];
    store(numbers, v);
    float greatest = numbers[0];
    for (int i = 1; i < LANES; ++i)
        greatest = numbers[i] > greatest ? numbers[i] : greatest;
    return greatest;
}

void widen(const float* const x, const float* const y, const float* const z, const std::size_t lanes, float* const box)
{
    const float* const columns[]{x, y, z};
    for (int axis = 0; axis < 3; ++axis)
    {
        const F begin_least = all(box[axis]), begin_greatest = all(box[axis + 3]);
        F low = begin_least, high = begin_greatest;
        for (std::size_t i = 0; i < lanes; i += LANES)
        {
            const M in_use = used(i, lanes);
            const F v = load(columns[axis] + i);
            // A number that is none leaves the box as it is.
            low = smaller(choose(in_use, v, low), low);
            high = larger(choose(in_use, v, high), high);
        }
        box[axis] = least_of(low);
        box[axis + 3] = greatest_of(high);
    }
}

float greatest(const float* const column, const std::size_t lanes, const float than)
{
    F high = all(than);
    const I magnitude = all(0x7fffffff);
    for (std::size_t i = 0; i < lanes; i += LANES)
        high = larger(choose(used(i, lanes), float_of(both(load(reinterpret_cast<const std::int32_t*>(column + i)), magnitude)), high), high);
    return greatest_of(high);
}

void ramp(float* const to, const float first, const float every, const std::size_t lanes)
{
    for (std::size_t i = 0; i < lanes; i += LANES)
        store(to + i, all(first) + all(every) * to_float(plus(count_up(), all(std::int32_t(i)))));
}
} // namespace

const effects::ColumnKernels effects_columns{widen, greatest, ramp};
} // namespace simd::XR_LEVEL

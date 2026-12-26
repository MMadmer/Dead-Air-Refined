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

std::uint64_t within(const float* const x, const float* const y, const float* const z, const std::size_t lanes, const float* const box)
{
    const float* const columns[]{x, y, z};
    std::uint64_t all_of_them = 0;
    for (std::size_t i = 0; i < lanes; i += LANES)
    {
        M in = used(i, lanes);
        for (int axis = 0; axis < 3; ++axis)
        {
            const F v = load(columns[axis] + i);
            in = m_and(in, m_and(less_equal(all(box[axis]), v), less_equal(v, all(box[axis + 3]))));
        }
        all_of_them |= std::uint64_t(bits(in)) << i;
    }
    return all_of_them;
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

// To the nearest number of sixteen bits, of two that are as near to the even one.
XR_LANES I half(const F given)
{
    const F most = all(65504.f);
    const F v = larger(smaller(given, most), all(-65504.f));
#if XR_AVX2 && !XR_AVX512
    return _mm256_cvtepu16_epi32(_mm256_cvtps_ph(v, _MM_FROUND_TO_NEAREST_INT));
#elif XR_AVX512
    return _mm512_cvtepu16_epi32(_mm512_cvtps_ph(v, _MM_FROUND_TO_NEAREST_INT));
#else
    const I sign = both(bits_of(v), all(0x80000000u));
    const I size = differ(bits_of(v), sign);
    const I smallest = all((127 - 14) << 23);
    // A number too small for an exponent of its own: the addition rounds it.
    const F magic = float_of(all((127 - 15 + 23 - 10 + 1) << 23));
    const I tiny = minus(bits_of(float_of(size) + magic), bits_of(magic));
    const I odd = right_signed(left(size, 31 - 13), 31);
    const I usual = right(minus(plus(size, all(0xfff - ((127 - 15) << 23))), odd), 13);
    return either(choose(less(size, smallest), tiny, usual), right(sign, 16));
#endif
}

void pack(const float* const columns, const std::size_t stride, const std::size_t lanes, const effects::Cell* const cells,
    const std::uint32_t given, std::uint32_t* const records)
{
    using effects::Cell;
    for (std::size_t from = 0; from < lanes; from += LANES)
    {
        alignas(64) std::uint32_t rows[effects::cells_in_record][LANES];
        for (std::size_t cell = 0; cell < effects::cells_in_record; ++cell)
        {
            const Cell& c = cells[cell];
            const auto column = [&](const unsigned char which) { return load(columns + which * stride + from); };
            I made = all(0);
            if (c.what == Cell::Whole)
                made = bits_of(column(c.first));
            else if (c.what == Cell::Given)
                made = all(given);
            else if (c.what == Cell::Halves)
            {
                made = half(column(c.first));
                if (c.second != Cell::none)
                    made = either(made, left(half(column(c.second)), 16));
            }
            store(rows[cell], made);
        }
        for (int part = 0; part < LANES; part += 4)
            for (std::size_t cell = 0; cell < effects::cells_in_record; cell += 4)
            {
                const auto row = [&](const std::size_t which) { return _mm_load_ps(reinterpret_cast<const float*>(rows[cell + which] + part)); };
                __m128 a = row(0), b = row(1), c = row(2), d = row(3);
                _MM_TRANSPOSE4_PS(a, b, c, d);
                float* const to = reinterpret_cast<float*>(records + (from + part) * effects::cells_in_record + cell);
                _mm_storeu_ps(to, a);
                _mm_storeu_ps(to + effects::cells_in_record, b);
                _mm_storeu_ps(to + effects::cells_in_record * 2, c);
                _mm_storeu_ps(to + effects::cells_in_record * 3, d);
            }
    }
}

void depths(const float* const x, const float* const y, const float* const z, const std::size_t lanes, const float* const way, std::uint32_t* const keys)
{
    for (std::size_t i = 0; i < lanes; i += LANES)
    {
        const F depth = load(x + i) * all(way[0]) + load(y + i) * all(way[1]) + load(z + i) * all(way[2]) + all(way[3]);
        store(keys + i, minus(all(0x7fffffff), bits_of(larger(depth, all(0.f)))));
    }
}
} // namespace

const effects::ColumnKernels effects_columns{widen, within, greatest, ramp, pack, depths};
} // namespace simd::XR_LEVEL

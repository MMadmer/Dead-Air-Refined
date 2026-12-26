// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrEffects/Program/CellKernels.h"

#include "xrCore/Simd/Lanes.h"

namespace simd::XR_LEVEL
{
namespace
{
using effects::CellsAt;

// Along one axis: the cell before the place and the one behind it, and what part each of them has in the answer.
struct Pair
{
    I where[2];
    F shares[2];
    F there[2]; // nothing for a cell beyond the edge
};

XR_LANES I number_of(const CellsAt::Axis& axis, const I at)
{
    const I brick = right(at, axis.brick_shift);
    return plus(times(brick, all(axis.brick)), left(minus(at, left(brick, axis.brick_shift)), axis.lane_shift));
}

XR_LANES Pair pair_of(const CellsAt::Axis& axis, const CellsAt::Edge edge, const F place)
{
    // A place that is nowhere is far away.
    const F at = smaller(larger(place - all(0.5f), all(-1e6f)), all(1e6f));
    const F below = down(at);
    const F share = at - below;
    const I count = all(axis.cells), last = all(axis.cells - 1), none = all(0);
    Pair made{{to_int(below), plus(to_int(below), all(1))}, {all(1.f) - share, share}, {all(1.f), all(1.f)}};
    switch (edge)
    {
    case CellsAt::Edge::Clamp:
        for (I& cell : made.where)
            cell = larger(smaller(cell, last), none);
        break;
    case CellsAt::Edge::Wrap:
        for (I& cell : made.where)
        {
            cell = minus(cell, times(to_int(down(to_float(cell) / to_float(count))), count));
            cell = choose(less(cell, none), plus(cell, count), cell);
            cell = choose(less(last, cell), minus(cell, count), cell);
        }
        break;
    case CellsAt::Edge::Nothing:
        for (int i = 0; i < 2; ++i)
        {
            const I inside = larger(smaller(made.where[i], last), none);
            made.there[i] = choose(equal(inside, made.where[i]), all(1.f), all(0.f));
            made.shares[i] = made.shares[i] * made.there[i];
            made.where[i] = inside;
        }
        break;
    }
    for (I& cell : made.where)
        cell = number_of(axis, cell);
    return made;
}

// Those of the corners that there are: along an axis of a single cell there is but one.
struct Corners
{
    I where[effects::cells_around];
    F shares[effects::cells_around];
    F there[effects::cells_around];
    int count = 0;
};

XR_LANES Corners corners_of(const CellsAt& at, const float* const* const place, const std::size_t lane)
{
    Corners made;
    made.where[0] = all(0);
    made.shares[0] = all(1.f);
    made.there[0] = all(1.f);
    made.count = 1;
    for (int axis = 2; axis >= 0; --axis)
    {
        if (at.axes[axis].cells < 2)
            continue;
        const Pair pair = pair_of(at.axes[axis], at.edge, load(place[axis] + lane));
        for (int i = made.count - 1; i >= 0; --i)
            for (int side = 1; side >= 0; --side)
            {
                made.where[i * 2 + side] = plus(made.where[i], pair.where[side]);
                made.shares[i * 2 + side] = made.shares[i] * pair.shares[side];
                made.there[i * 2 + side] = made.there[i] * pair.there[side];
            }
        made.count *= 2;
    }
    return made;
}

void sample(const CellsAt& at, const float* const* const place, const float* const* const from, const float* const* const held, float* const* const to,
    const std::size_t width, const std::size_t lanes)
{
    for (std::size_t lane = 0; lane < lanes; lane += LANES)
    {
        const Corners corners = corners_of(at, place, lane);
        for (std::size_t i = 0; i < width; ++i)
        {
            if (!to[i])
                continue;
            if (held)
            {
                F least = gather(from[i], corners.where[0]) * corners.there[0], most = least;
                for (int corner = 1; corner < corners.count; ++corner)
                {
                    const F one = gather(from[i], corners.where[corner]) * corners.there[corner];
                    least = smaller(least, one);
                    most = larger(most, one);
                }
                store(to[i] + lane, smaller(larger(load(held[i] + lane), least), most));
                continue;
            }
            F sum = gather(from[i], corners.where[0]) * corners.shares[0];
            for (int corner = 1; corner < corners.count; ++corner)
                sum = sum + gather(from[i], corners.where[corner]) * corners.shares[corner];
            store(to[i] + lane, sum);
        }
    }
}

void around(const CellsAt& at, const float* const* const place, std::int32_t* const where, float* const shares, const std::size_t lanes)
{
    for (std::size_t lane = 0; lane < lanes; lane += LANES)
    {
        const Corners corners = corners_of(at, place, lane);
        for (int corner = 0; corner < int(effects::cells_around); ++corner)
        {
            const bool is_there = corner < corners.count;
            store(where + corner * effects::lanes_of_around + lane, is_there ? corners.where[corner] : all(0));
            store(shares + corner * effects::lanes_of_around + lane, is_there ? corners.shares[corner] : all(0.f));
        }
    }
}
} // namespace

const effects::CellKernels effects_cells{sample, around};
} // namespace simd::XR_LEVEL

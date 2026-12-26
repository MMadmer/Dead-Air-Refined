// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Functions.h"
#include "Grid.h"

#include <atomic>
#include <cmath>

namespace effects
{
namespace
{
// Whose cells are asked and what of them; none of a grid that has not begun or is not there at this quality.
struct Asked
{
    const Cells* of;
    u32 slot, width;

    explicit Asked(const Question& question)
        : of(question.grids ? question.grids + whole(question, cells_grid) : nullptr), slot(whole(question, cells_slot)), width(whole(question, cells_width))
    {
        if (of && !of->pages)
            of = nullptr;
    }
    static u32 whole(const Question& question, const u32 argument) { return reinterpret_cast<const u32*>(question.arguments[argument])[0]; }
};

struct Where
{
    u32 page, lane;
    bool inside = true;
};

// The part of one coordinate of a cell's number.
Where part_of(const Grid& grid, const u32 axis, s32 at)
{
    const s32 count = s32(grid.cells[axis]);
    const bool inside = grid.edge != Grid::Edge::Nothing || (at >= 0 && at < count);
    if (grid.edge == Grid::Edge::Wrap)
        at = (at % count + count) % count;
    else
        at = std::clamp(at, 0, count - 1);
    return {grid.page_part(axis, u32(at)), grid.lane_part(axis, u32(at)), inside};
}

// The cells round a place, each axis by itself: the one before it, the one behind it and how far it is on its way there.
struct Round
{
    Where parts[3][2];
    float shares[3][2];
};

// Of a place that is nowhere the cells are those of the corner.
Round round_of(const Grid& grid, const Question& question, const u32 lane)
{
    Round made;
    for (u32 axis = 0; axis < 3; ++axis)
    {
        const float at = question.arguments[cells_place + axis][lane] - 0.5f;
        const float below = std::floor(at >= -1e6f && at <= 1e6f ? at : -1e6f);
        const float share = grid.cells[axis] > 1 && at >= -1e6f && at <= 1e6f ? at - below : 0;
        made.parts[axis][0] = part_of(grid, axis, grid.cells[axis] > 1 ? s32(below) : 0);
        made.parts[axis][1] = part_of(grid, axis, grid.cells[axis] > 1 ? s32(below) + 1 : 0);
        made.shares[axis][0] = 1 - share;
        made.shares[axis][1] = share;
    }
    return made;
}

template <typename Act>
void each_corner(const Grid& grid, const Round& round, Act&& act)
{
    for (u32 z = 0; z < 2; ++z)
        for (u32 y = 0; y < (grid.is_flat() ? 1u : 2u); ++y)
            for (u32 x = 0; x < 2; ++x)
            {
                const Where &a = round.parts[0][x], &b = round.parts[1][y], &c = round.parts[2][z];
                const float share = round.shares[0][x] * round.shares[1][y] * round.shares[2][z];
                act(Where{a.page + b.page + c.page, a.lane + b.lane + c.lane, a.inside && b.inside && c.inside}, share);
            }
}

void leave_at_zero(const Question& question)
{
    for (u32 i = 0; i < question.answer_count; ++i)
        if (question.answers[i])
            std::fill_n(question.answers[i], question.lanes, 0.f);
}
} // namespace

// Of the cell at three whole coordinates.
void read_cells(const Question& question)
{
    const Asked asked(question);
    if (!asked.of)
        return leave_at_zero(question);
    const Grid& grid = *asked.of->grid;
    const auto at = [&](const u32 axis, const u32 lane) { return reinterpret_cast<const s32*>(question.arguments[cells_place + axis])[lane]; };
    for (u32 lane = 0; lane < question.lanes; ++lane)
    {
        const Where x = part_of(grid, 0, at(0, lane)), y = part_of(grid, 1, at(1, lane)), z = part_of(grid, 2, at(2, lane));
        const float* const page = asked.of->pages[x.page + y.page + z.page];
        const bool inside = x.inside && y.inside && z.inside;
        for (u32 i = 0; i < asked.width; ++i)
            if (question.answers[i])
                question.answers[i][lane] = inside ? page[asked.of->columns[asked.slot + i] * page_lanes + x.lane + y.lane + z.lane] : 0;
    }
}

// Between the cells round a place, which is told in cells from the corner of the grid.
void sample_cells(const Question& question)
{
    const Asked asked(question);
    leave_at_zero(question);
    if (!asked.of)
        return;
    const Grid& grid = *asked.of->grid;
    for (u32 lane = 0; lane < question.lanes; ++lane)
        each_corner(grid, round_of(grid, question, lane), [&](const Where& cell, const float share) {
            if (!cell.inside)
                return;
            const float* const page = asked.of->pages[cell.page];
            for (u32 i = 0; i < asked.width; ++i)
                if (question.answers[i])
                    question.answers[i][lane] += page[asked.of->columns[asked.slot + i] * page_lanes + cell.lane] * share;
        });
}

// What is poured at a place is divided among the cells round it. Many pour at once, and whole numbers come to the same in
// any order.
void pour_cells(const Question& question)
{
    const Asked asked(question);
    if (!asked.of)
        return;
    const Grid& grid = *asked.of->grid;
    for (u32 lane = 0; lane < question.lanes; ++lane)
        if (question.asked[lane])
            each_corner(grid, round_of(grid, question, lane), [&](const Where& cell, const float share) {
                if (!cell.inside)
                    return;
                s32* const page = reinterpret_cast<s32*>(asked.of->pages[cell.page]);
                for (u32 i = 0; i < asked.width; ++i)
                {
                    const float amount = question.arguments[cells_poured + i][lane] * share * grid.precision;
                    const s32 whole = s32(std::floor(std::clamp(amount, -1e9f, 1e9f) + 0.5f));
                    if (whole)
                        std::atomic_ref(page[(asked.slot + i) * page_lanes + cell.lane]).fetch_add(whole, std::memory_order_relaxed);
                }
            });
}
} // namespace effects

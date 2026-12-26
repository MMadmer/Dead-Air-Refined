// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Functions.h"
#include "Grid.h"

#include <atomic>
#include <cmath>
#include <cstring>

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

// Of the cells that lie so many further along one axis than those of a page. Rows of cells lie together: most of them in the
// page itself, the rest in the next one.
template <u32 Stride, u32 Side, s32 Away>
void copy_beside(float* to, const float* own, const float* next)
{
    constexpr u32 inside = (Side - 1) * Stride, all = Side * Stride;
    for (u32 row = 0; row < page_lanes; row += all)
        if constexpr (Away > 0)
        {
            std::memcpy(to + row, own + row + Stride, inside * sizeof(float));
            std::memcpy(to + row + inside, next + row, Stride * sizeof(float));
        }
        else
        {
            std::memcpy(to + row, next + row + inside, Stride * sizeof(float));
            std::memcpy(to + row + Stride, own + row, inside * sizeof(float));
        }
}

void read_cells_beside(const Question& question)
{
    const Asked asked(question);
    if (!asked.of)
        return leave_at_zero(question);
    const Grid& grid = *asked.of->grid;
    const u32 number = Asked::whole(question, cells_first) / page_lanes, axis = Asked::whole(question, cells_axis);
    const s32 away = s32(Asked::whole(question, cells_away)), step = away > 0 ? 1 : -1;
    const u32 side = 1u << grid.shift[axis], bricks = grid.bricks[axis];
    const s32 to_next = s32(grid.page_part(axis, side));
    const s32 brick = s32(number / u32(to_next) % bricks), next_brick = brick + step;
    const bool at_edge = next_brick < 0 || next_brick >= s32(bricks);
    const float* const own = asked.of->pages[number];
    const float* const next = !at_edge ? asked.of->pages[s32(number) + step * to_next]
        : grid.edge == Grid::Edge::Wrap ? asked.of->pages[s32(number) - step * s32(bricks - 1) * to_next]
                                        : nullptr;
    const auto copy = std::array{
        std::array{&copy_beside<1, 4, -1>, &copy_beside<1, 4, 1>},
        std::array{&copy_beside<4, 4, -1>, &copy_beside<4, 4, 1>},
        std::array{&copy_beside<16, 4, -1>, &copy_beside<16, 4, 1>},
        std::array{&copy_beside<1, 8, -1>, &copy_beside<1, 8, 1>},
        std::array{&copy_beside<8, 8, -1>, &copy_beside<8, 8, 1>},
    }[grid.is_flat() ? (axis ? 4 : 3) : axis][away > 0];
    for (u32 i = 0; i < asked.width; ++i)
    {
        float* const to = question.answers[i];
        if (!to)
            continue;
        const u32 column = asked.of->columns[asked.slot + i] * page_lanes;
        if (next)
            copy(to, own + column, next + column);
        else
            for (u32 lane = 0; lane < question.lanes; ++lane)
            {
                const u32 stride = grid.lane_part(axis, 1);
                const s32 at = s32(lane / stride % side), then = std::clamp(at + away, 0, s32(side) - 1);
                to[lane] = then != at + away && grid.edge == Grid::Edge::Nothing ? 0 : own[column + lane + u32(then - at) * stride];
            }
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

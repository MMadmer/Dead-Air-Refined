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
    Grid::Edge edge;

    explicit Asked(const Question& question)
        : of(question.grids ? question.grids + whole(question, cells_grid) : nullptr), slot(whole(question, cells_slot)), width(whole(question, cells_width)),
          edge(Grid::Edge(whole(question, cells_edge)))
    {
        if (of && !of->ground)
            of = nullptr;
    }
    CellsAt at() const
    {
        CellsAt made = of->at;
        made.edge = edge;
        return made;
    }
    static u32 whole(const Question& question, const u32 argument) { return reinterpret_cast<const u32*>(question.arguments[argument])[0]; }
};

struct Where
{
    u32 page, lane;
    bool inside = true;
};

// The part of one coordinate of a cell's number.
Where part_of(const Grid& grid, const Grid::Edge edge, const u32 axis, s32 at)
{
    const s32 count = s32(grid.cells[axis]);
    const bool inside = edge != Grid::Edge::Nothing || (at >= 0 && at < count);
    if (edge == Grid::Edge::Wrap)
        at = (at % count + count) % count;
    else
        at = std::clamp(at, 0, count - 1);
    return {grid.page_part(axis, u32(at)), grid.lane_part(axis, u32(at)), inside};
}

// To the nearest one.
s32 to_whole(const float amount) { return _mm_cvtss_si32(_mm_set_ss(std::clamp(amount, -1e9f, 1e9f))); }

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
        const Where x = part_of(grid, asked.edge, 0, at(0, lane)), y = part_of(grid, asked.edge, 1, at(1, lane)), z = part_of(grid, asked.edge, 2, at(2, lane));
        const float* const page = asked.of->page_of(x.page + y.page + z.page);
        const bool inside = x.inside && y.inside && z.inside;
        for (u32 i = 0; i < asked.width; ++i)
            if (question.answers[i])
                question.answers[i][lane] = inside ? page[asked.of->columns[asked.slot + i] * page_lanes + x.lane + y.lane + z.lane] : 0;
    }
}

// Of the cells that lie one further along an axis than those of a page. Rows of cells lie together: most of them in the page
// itself, the rest in the next one.
template <u32 Stride, u32 Side, s32 Away>
void copy_next(float* to, const float* own, const float* next)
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
    const u32 number = Asked::whole(question, cells_first) / page_lanes;
    std::array<s32, 3> away;
    std::array<u32, 3> brick;
    u32 moves = 0, axis = 0;
    for (u32 i = 0; i < 3; ++i)
    {
        away[i] = s32(Asked::whole(question, cells_away + i));
        brick[i] = number / grid.page_part(i, 1u << grid.shift[i]) % grid.bricks[i];
        moves += u32(std::abs(away[i]));
        if (away[i])
            axis = i;
    }
    // The commonest of them, inside the grid.
    if (const u32 next = brick[axis] + u32(away[axis]); moves == 1 && grid.shift[axis] && next < grid.bricks[axis])
    {
        constexpr std::array copies{
            std::array{&copy_next<1, 4, -1>, &copy_next<1, 4, 1>},
            std::array{&copy_next<4, 4, -1>, &copy_next<4, 4, 1>},
            std::array{&copy_next<16, 4, -1>, &copy_next<16, 4, 1>},
            std::array{&copy_next<1, 8, -1>, &copy_next<1, 8, 1>},
            std::array{&copy_next<8, 8, -1>, &copy_next<8, 8, 1>},
        };
        const auto copy = copies[grid.is_flat() ? (axis ? 4 : 3) : axis][away[axis] > 0];
        const float* const own = asked.of->page_of(number);
        const float* const other = asked.of->page_of(number + u32(away[axis]) * grid.page_part(axis, 1u << grid.shift[axis]));
        for (u32 i = 0; i < asked.width; ++i)
            if (question.answers[i])
            {
                const u32 column = asked.of->columns[asked.slot + i] * page_lanes;
                copy(question.answers[i], own + column, other + column);
            }
        return;
    }
    Where parts[3][8];
    for (u32 i = 0; i < 3; ++i)
        for (u32 at = 0; at < 1u << grid.shift[i]; ++at)
            parts[i][at] = part_of(grid, asked.edge, i, s32(brick[i] << grid.shift[i] | at) + away[i]);
    // Rows of cells along x: all of one brick but for one at the end.
    const u32 side = 1u << grid.shift[0];
    const bool is_row = std::abs(away[0]) <= 1;
    const u32 first = away[0] < 0 ? 1 : 0, together = away[0] ? side - 1 : side;
    u32 lane = 0;
    for (u32 z = 0; z < 1u << grid.shift[2]; ++z)
        for (u32 y = 0; y < 1u << grid.shift[1]; ++y, lane += side)
        {
            const Where &b = parts[1][y], &c = parts[2][z];
            const auto cell = [&](const u32 column, const u32 x) {
                const Where& a = parts[0][x];
                return a.inside && b.inside && c.inside ? asked.of->page_of(a.page + b.page + c.page)[column + a.lane + b.lane + c.lane] : 0;
            };
            for (u32 i = 0; i < asked.width; ++i)
            {
                if (!question.answers[i])
                    continue;
                const u32 column = asked.of->columns[asked.slot + i] * page_lanes;
                float* const to = question.answers[i] + lane;
                if (is_row && b.inside && c.inside)
                {
                    const Where& a = parts[0][first];
                    std::memcpy(to + first, asked.of->page_of(a.page + b.page + c.page) + column + a.lane + b.lane + c.lane, together * sizeof(float));
                    if (away[0])
                        to[first ? 0 : side - 1] = cell(column, first ? 0 : side - 1);
                }
                else
                    for (u32 x = 0; x < side; ++x)
                        to[x] = cell(column, x);
            }
        }
}

// Between the cells round a place, which is told in cells from the corner of the grid; numbers that come after it are held
// between the least and the greatest of those cells instead.
void sample_cells(const Question& question)
{
    const Asked asked(question);
    if (!asked.of)
        return leave_at_zero(question);
    std::array<const float*, 4> from;
    for (u32 i = 0; i < asked.width; ++i)
        from[i] = asked.of->ground + asked.of->columns[asked.slot + i] * page_lanes;
    simd::effects_cells->sample(asked.at(), question.arguments + cells_place, from.data(),
        question.argument_count > cells_held ? question.arguments + cells_held : nullptr, question.answers, asked.width, question.lanes);
}

// What is poured at a place is divided among the cells round it. Many pour at once, and whole numbers come to the same in
// any order.
void pour_cells(const Question& question)
{
    const Asked asked(question);
    if (!asked.of)
        return;
    static_assert(lanes_of_around == page_lanes);
    alignas(64) std::array<s32, cells_around * lanes_of_around> where;
    alignas(64) std::array<float, cells_around * lanes_of_around> shares;
    simd::effects_cells->around(asked.at(), question.arguments + cells_place, where.data(), shares.data(), question.lanes);
    const float precision = asked.of->grid->precision;
    for (u32 lane = 0; lane < question.lanes; ++lane)
    {
        if (!question.asked[lane])
            continue;
        for (u32 at = lane; at < where.size(); at += page_lanes)
        {
            const float share = shares[at] * precision;
            if (share <= 0)
                continue;
            s32* const cell = reinterpret_cast<s32*>(asked.of->ground + where[at]);
            for (u32 i = 0; i < asked.width; ++i)
                if (const s32 whole = to_whole(question.arguments[cells_poured + i][lane] * share))
                    std::atomic_ref(cell[(asked.slot + i) * page_lanes]).fetch_add(whole, std::memory_order_relaxed);
        }
    }
}
} // namespace effects

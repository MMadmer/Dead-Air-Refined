// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Space cut into cells that keep numbers as particles do. Cells that are near one another lie together: a page holds a
// brick of four by four by four, or of eight by eight of a flat grid, which lies on the plane of x and z.
#pragma once

#include "CellKernels.h"
#include "Program.h"

#include <array>
#include <vector>

namespace effects
{
struct Grid
{
    // What there is past the last cell: the last one goes on, the first one follows, or zeros.
    using Edge = CellsAt::Edge;

    std::array<u32, 3> cells{1, 1, 1};
    std::array<u32, 3> shift{2, 2, 2}; // the powers of two of a brick's sides
    std::array<u32, 3> bricks{1, 1, 1};
    std::array<float, 3> extent{};     // metres
    std::array<float, 3> size{};       // of a cell
    std::array<float, 3> middle{};     // metres from the effect
    Edge edge = Edge::Clamp;
    float precision = 1;    // steps of 1 in what is poured, which is added up in whole numbers
    // The slots of a cell that have a second column behind all others: a pass that changes what it reads of other cells
    // leaves what was there alone.
    std::vector<u32> doubled;
    std::vector<u32> halves; // the slots of which the video card keeps two in a word

    u32 count() const { return cells[0] * cells[1] * cells[2]; }
    u32 pages() const { return bricks[0] * bricks[1] * bricks[2]; }
    // The number of a cell is the sum of what each of its coordinates gives.
    u32 page_part(const u32 axis, const u32 at) const
    {
        return (at >> shift[axis]) * (axis == 0 ? 1 : axis == 1 ? bricks[0] : bricks[0] * bricks[1]);
    }
    u32 lane_part(const u32 axis, const u32 at) const
    {
        return (at & ((1u << shift[axis]) - 1)) << (axis == 0 ? 0 : axis == 1 ? shift[0] : shift[0] + shift[1]);
    }
    bool is_flat() const { return !shift[1]; }
};

// Where the cells of a grid lie in the world.
struct GridBox
{
    Fvector corner, x, y, z; // the edges go from the corner
};

// The cells of a grid of an instance as those see them who ask.
struct Cells
{
    const Grid* grid = nullptr;
    float* ground = nullptr;      // its pages, one behind the other; none while it has not begun
    u32 page = 0;                 // the numbers of one
    const u32* columns = nullptr; // where each slot of a cell is read
    CellsAt at{};

    float* page_of(const u32 number) const { return ground + size_t(number) * page; }
};

struct Question;
void read_cells(const Question& question);
void sample_cells(const Question& question);
void pour_cells(const Question& question);
void read_cells_beside(const Question& question);
// The arguments: which grid, which numbers of its cells, what there is past its edge, then a place and what is poured there.
// Or, for those that lie so many cells away from the ones of a page along each axis, the first of these and the three ways.
constexpr u32 cells_grid = 0, cells_slot = 1, cells_width = 2, cells_edge = 3, cells_place = 4, cells_poured = 7, cells_held = 7;
constexpr u32 cells_first = 4, cells_away = 5;
} // namespace effects

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Which cells of a box triangles go through, for grids that are to know the shape of a level.
#pragma once

#include "xrCore/xrCore.h"

#include <array>
#include <span>

namespace effects
{
class Solid
{
    std::array<u32, 3> m_cells;
    u32 m_words; // of a row
    std::span<u32> m_bits;

public:
    // The bits as World::find_solid tells them.
    Solid(const std::array<u32, 3>& cells, const std::span<u32> bits) : m_cells(cells), m_words((cells[0] + 31) / 32), m_bits(bits) {}

    // The corners are told in cells. The surface becomes one cell thick and has no holes a way along an axis would lead through.
    void add(const std::array<Fvector, 3>& corners);
};
} // namespace effects

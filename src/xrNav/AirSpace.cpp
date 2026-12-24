// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "AirSpace.h"

#include <algorithm>
#include <cmath>

namespace Nav
{
namespace
{
// A way may go round the level's edge and over the tallest thing in it, metres.
constexpr float Margin = 32.f;
// The smallest cube: half of it where the level is small and its passages are narrow.
constexpr float FinestVoxel = 1.f;
constexpr float SmallLevel = 300.f;
constexpr float CoarsestVoxel = 4.f;
// A place in the grid has to fit in 11 bits along the ground and 10 up.
constexpr s32 GridSize[3]{2048, 1024, 2048};

s32 whole_columns(const float voxels) { return s32(std::ceil(voxels / float(AirColumn::Side))) * s32(AirColumn::Side); }
} // namespace

AirSpace::AirSpace(const Fbox& level, const AirBody& body) : m_body(body)
{
    const Fvector extent = Fvector().sub(level.vMax, level.vMin);
    m_voxel = std::max(extent.x, extent.z) < SmallLevel ? FinestVoxel / 2.f : FinestVoxel;
    while (m_voxel < CoarsestVoxel && m_voxel * 2.f <= std::min(body.radius, body.half_height))
        m_voxel *= 2.f;

    const Fvector room{extent.x + 2.f * Margin, extent.y + Margin, extent.z + 2.f * Margin};
    const auto fits = [&] {
        for (u32 axis = 0; axis < 3; ++axis)
            m_size[axis] = whole_columns(room[axis] / m_voxel);
        return m_size[0] <= GridSize[0] && m_size[1] <= GridSize[1] && m_size[2] <= GridSize[2];
    };
    while (!fits())
        m_voxel *= 2.f;

    m_corner.set(level.vMin.x - Margin, level.vMin.y, level.vMin.z - Margin);
    m_row = u32(m_size[0]) / AirColumn::Side;
    m_count = m_row * (u32(m_size[2]) / AirColumn::Side);
    m_columns = std::make_unique<Column[]>(m_count);
}

Fvector AirSpace::to_grid(const Fvector& place) const { return Fvector().sub(place, m_corner).div(m_voxel); }

Fvector AirSpace::from_grid(const Fvector& place) const { return Fvector().mad(m_corner, place, m_voxel); }

s32 AirSpace::voxel_of(const Fvector& grid_place, const u32 axis) const
{
    return s32(std::clamp(std::floor(grid_place[axis]), 0.f, float(m_size[axis] - 1)));
}

void AirSpace::want(const Column& column) const
{
    if (!column.being_made && !column.wanted.exchange(true, std::memory_order_relaxed))
        m_wanted.store(true, std::memory_order_relaxed);
}

std::optional<AirColumn::Cell> AirSpace::cell(const s32 (&voxel)[3]) const
{
    constexpr u32 side = AirColumn::Side;
    const u32 x = u32(voxel[0]), y = u32(voxel[1]), z = u32(voxel[2]);
    const Column& column = m_columns[z / side * m_row + x / side];
    if (column.air)
        return column.air->cell(x % side, y, z % side);
    want(column);
    return std::nullopt;
}

AirSpace::Sight AirSpace::look_in_grid(const Fvector& from, const Fvector& to) const
{
    // The part of the line in the grid.
    const Fvector way = Fvector().sub(to, from);
    float begin = 0.f, end = 1.f;
    for (u32 axis = 0; axis < 3; ++axis)
    {
        const float top = float(m_size[axis]);
        if (_abs(way[axis]) < 1e-6f)
        {
            if (from[axis] < 0.f || from[axis] >= top)
                return Sight::Clear;
            continue;
        }
        const auto [enters, leaves] = std::minmax({-from[axis] / way[axis], (top - from[axis]) / way[axis]});
        begin = std::max(begin, enters);
        end = std::min(end, leaves);
    }
    if (begin > end)
        return Sight::Clear;

    // From cube to cube. What is worked out of the line's equation is held within the cube the line is in, so it always
    // comes further, however the numbers are rounded.
    s32 at[3];
    const Fvector start = Fvector().mad(from, way, begin);
    for (u32 axis = 0; axis < 3; ++axis)
        at[axis] = voxel_of(start, axis);
    bool known = true;
    for (;;)
    {
        const std::optional<AirColumn::Cell> cell = this->cell(at);
        if (cell && cell->solid)
            return Sight::Blocked;
        known &= cell.has_value();

        const s32 size = cell ? s32(cell->size) : s32(AirColumn::Side);
        const s32 low[3]{at[0] & -size, at[1] & -size, at[2] & -size};
        float leaves = end;
        u32 through = 3;
        for (u32 axis = 0; axis < 3; ++axis)
        {
            if (_abs(way[axis]) < 1e-6f)
                continue;
            const float crossing = (float(way[axis] > 0.f ? low[axis] + size : low[axis]) - from[axis]) / way[axis];
            if (crossing < leaves)
            {
                leaves = crossing;
                through = axis;
            }
        }
        if (through == 3)
            break;
        for (u32 axis = 0; axis < 3; ++axis)
            at[axis] = std::clamp(s32(std::floor(from[axis] + way[axis] * leaves)), low[axis], low[axis] + size - 1);
        at[through] = way[through] > 0.f ? low[through] + size : low[through] - 1;
        if (at[through] < 0 || at[through] >= m_size[through])
            break;
    }
    return known ? Sight::Clear : Sight::Unknown;
}

AirSpace::Room AirSpace::room_at(const Fvector& grid_place) const
{
    const s32 centre[3]{voxel_of(grid_place, 0), voxel_of(grid_place, 1), voxel_of(grid_place, 2)};
    const std::optional<AirColumn::Cell> here = cell(centre);
    if (!here)
        return {Sight::Unknown};
    if (!here->solid)
    {
        // One beyond the level is brought to its edge.
        Fvector place = grid_place;
        for (u32 axis = 0; axis < 3; ++axis)
            clamp(place[axis], float(centre[axis]), float(centre[axis] + 1));
        return {Sight::Clear, place};
    }

    constexpr s32 above = 32, around = 8;
    constexpr s32 down = 4; // a step down is worth as many up
    s32 best = int_max, found[3]{};
    bool known = true;
    const auto consider = [&](const s32 x, const s32 y, const s32 z) {
        const s32 cost = x * x + z * z + y * y * (y < 0 ? down : 1);
        const s32 voxel[3]{centre[0] + x, centre[1] + y, centre[2] + z};
        if (cost >= best || voxel[0] < 0 || voxel[1] < 0 || voxel[2] < 0 || voxel[0] >= m_size[0] || voxel[1] >= m_size[1] ||
            voxel[2] >= m_size[2])
            return;
        const std::optional<AirColumn::Cell> there = cell(voxel);
        known &= there.has_value();
        if (!there || there->solid)
            return;
        best = cost;
        std::ranges::copy(voxel, found);
    };
    for (s32 y = 1; y <= above && best == int_max; ++y)
        consider(0, y, 0);
    for (s32 y = -around; y <= around; ++y)
        for (s32 z = -around; z <= around; ++z)
            for (s32 x = -around; x <= around; ++x)
                consider(x, y, z);
    if (!known)
        return {Sight::Unknown};
    if (best == int_max)
        return {Sight::Blocked};
    return {Sight::Clear, {float(found[0]) + .5f, float(found[1]) + .5f, float(found[2]) + .5f}};
}

void AirSpace::take_wanted(xr_vector<u32>& columns)
{
    columns.clear();
    if (!m_wanted.exchange(false, std::memory_order_relaxed))
        return;
    for (u32 i = 0; i < m_count; ++i)
    {
        Column& column = m_columns[i];
        if (column.being_made || !column.wanted.exchange(false, std::memory_order_relaxed))
            continue;
        column.being_made = true;
        columns.push_back(i);
    }
}

Fbox AirSpace::box_of(const u32 column) const
{
    const float side = float(AirColumn::Side) * m_voxel;
    const float around = m_body.radius + m_voxel, over = m_body.half_height + m_voxel;
    Fbox box;
    box.vMin.set(m_corner.x + float(column % m_row) * side, m_corner.y, m_corner.z + float(column / m_row) * side);
    box.vMax.set(box.vMin.x + side + around, box.vMin.y + float(m_size[1]) * m_voxel + over, box.vMin.z + side + around);
    box.vMin.sub({around, over, around});
    return box;
}

std::unique_ptr<const AirColumn> AirSpace::make(const u32 column, const std::span<const AirTriangle> level) const
{
    const float side = float(AirColumn::Side) * m_voxel;
    const Fvector corner{m_corner.x + float(column % m_row) * side, m_corner.y, m_corner.z + float(column / m_row) * side};
    // Half a voxel at least, or a thin wall would have holes.
    const float radius = std::max(m_body.radius / m_voxel, .5f);
    AirCast cast(u32(m_size[1]), {radius, std::max(m_body.half_height / m_voxel, .5f), radius});
    for (AirTriangle corners : level)
    {
        for (Fvector& place : corners)
            place.sub(corner).div(m_voxel);
        cast.add(corners);
    }
    return cast.finish();
}

void AirSpace::adopt(const u32 index, std::unique_ptr<const AirColumn> air)
{
    Column& column = m_columns[index];
    ++(column.air ? m_changes : m_known);
    column.air = std::move(air);
    column.being_made = false;
    // It has changed while it was being made.
    if (column.wanted.load(std::memory_order_relaxed))
        m_wanted.store(true, std::memory_order_relaxed);
}

void AirSpace::changed(const Fbox& box)
{
    const float side = float(AirColumn::Side) * m_voxel, around = m_body.radius + m_voxel;
    const auto column_of = [&](const float place, const u32 count) {
        return u32(std::clamp(std::floor(place / side), 0.f, float(count - 1)));
    };
    const u32 rows = m_count / m_row;
    const u32 last_x = column_of(box.vMax.x + around - m_corner.x, m_row), last_z = column_of(box.vMax.z + around - m_corner.z, rows);
    for (u32 z = column_of(box.vMin.z - around - m_corner.z, rows); z <= last_z; ++z)
        for (u32 x = column_of(box.vMin.x - around - m_corner.x, m_row); x <= last_x; ++x)
        {
            Column& column = m_columns[z * m_row + x];
            if (!column.air && !column.being_made)
                continue;
            column.wanted.store(true, std::memory_order_relaxed);
            m_wanted.store(true, std::memory_order_relaxed);
        }
}

size_t AirSpace::memory() const
{
    size_t result = sizeof(*this) + m_count * sizeof(Column);
    for (u32 i = 0; i < m_count; ++i)
        if (m_columns[i].air)
            result += m_columns[i].air->memory();
    return result;
}
} // namespace Nav

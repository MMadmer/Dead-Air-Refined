// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "AirSpace.h"

#include "xrCore/Tuning.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <emmintrin.h>

namespace Nav
{
namespace
{
// configs\engine\air_ways.ltx.
struct AirMaking
{
    float margin, finest, small_level, coarsest;
    s32 room_over, room_around, down_as_up;

    void Read(const Tuning::Section& in)
    {
        in(margin, "margin", 0.f);
        in(finest, "finest", .25f);
        in(small_level, "small_level");
        in(coarsest, "coarsest");
        in(room_over, "room_over", 0, 1024);
        in(room_around, "room_around", 0, 64);
        in(down_as_up, "down_as_up", 1, 64);
    }
};
const Tuning::Table<AirMaking> g_air_making{"engine_air_space"};

// A place in the grid has to fit in 11 bits along the ground and 10 up.
constexpr s32 GridSize[3]{2048, AirCastGrid::HIGHEST, 2048};

s32 whole_columns(const float voxels) { return s32(std::ceil(voxels / float(AirColumn::Side))) * s32(AirColumn::Side); }
} // namespace

AirSpace::Grid::Grid(const Fbox& level, const AirBody& body)
{
    const AirMaking& making = *g_air_making;
    const Fvector extent = Fvector().sub(level.vMax, level.vMin);
    voxel = std::max(extent.x, extent.z) < making.small_level ? making.finest / 2.f : making.finest;
    while (voxel < making.coarsest && voxel * 2.f <= std::min(body.radius, body.half_height))
        voxel *= 2.f;

    const Fvector room{extent.x + 2.f * making.margin, extent.y + making.margin, extent.z + 2.f * making.margin};
    const auto fits = [&] {
        for (u32 axis = 0; axis < 3; ++axis)
            size[axis] = whole_columns(room[axis] / voxel);
        return size[0] <= GridSize[0] && size[1] <= GridSize[1] && size[2] <= GridSize[2];
    };
    while (!fits())
        voxel *= 2.f;
    corner.set(level.vMin.x - making.margin, level.vMin.y, level.vMin.z - making.margin);
}

AirSpace::AirSpace(const Fbox& level, const AirBody& body, const size_t room)
    : m_body(body), m_grid(level, body), m_columns(m_grid.row() * m_grid.rows(), room)
{
}

Fvector AirSpace::to_grid(const Fvector& place) const { return Fvector().sub(place, m_grid.corner).div(m_grid.voxel); }

Fvector AirSpace::from_grid(const Fvector& place) const { return Fvector().mad(m_grid.corner, place, m_grid.voxel); }

s32 AirSpace::voxel_of(const Fvector& grid_place, const u32 axis) const
{
    return s32(std::clamp(std::floor(grid_place[axis]), 0.f, float(m_grid.size[axis] - 1)));
}

std::optional<AirColumn::Cell> AirSpace::cell(const s32 (&voxel)[3]) const
{
    constexpr u32 side = AirColumn::Side;
    const u32 x = u32(voxel[0]), y = u32(voxel[1]), z = u32(voxel[2]);
    if (const std::unique_ptr<const AirColumn>* air = m_columns.look(z / side * m_grid.row() + x / side))
        return (*air)->cell(x % side, y, z % side);
    return std::nullopt;
}

AirSpace::Sight AirSpace::look_in_grid(const Fvector& from, const Fvector& to) const
{
    // The part of the line in the grid.
    const Fvector way = Fvector().sub(to, from);
    float begin = 0.f, end = 1.f;
    for (u32 axis = 0; axis < 3; ++axis)
    {
        const float top = float(m_grid.size[axis]);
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
    const auto four = [](const Fvector& v) { return _mm_setr_ps(v.x, v.y, v.z, 0.f); };
    const __m128 origin = four(from), along = four(way);
    const __m128i ahead = _mm_castps_si128(_mm_cmpgt_ps(along, _mm_setzero_ps())); // on the axes it grows along
    const __m128 still = _mm_cmplt_ps(_mm_andnot_ps(_mm_set1_ps(-0.f), along), _mm_set1_ps(1e-6f));
    const __m128 never = _mm_and_ps(still, _mm_set1_ps(flt_max));
    const __m128 divisor = _mm_or_ps(_mm_andnot_ps(still, along), _mm_and_ps(still, _mm_set1_ps(1.f)));
    const Fvector start = Fvector().mad(from, way, begin);
    __m128i voxel = _mm_setr_epi32(voxel_of(start, 0), voxel_of(start, 1), voxel_of(start, 2), 0);
    const __m128i last = _mm_setr_epi32(m_grid.size[0] - 1, m_grid.size[1] - 1, m_grid.size[2] - 1, 0);
    alignas(16) constexpr s32 Lane[4][4]{{-1, 0, 0, 0}, {0, -1, 0, 0}, {0, 0, -1, 0}, {0, 0, 0, -1}};
    constexpr u32 side = AirColumn::Side;
    const AirColumn* air = nullptr;
    u32 column = u32(-1);
    bool known = true;
    for (;;)
    {
        alignas(16) s32 at[4];
        _mm_store_si128(reinterpret_cast<__m128i*>(at), voxel);
        if (const u32 here = u32(at[2]) / side * m_grid.row() + u32(at[0]) / side; here != column)
        {
            column = here;
            const std::unique_ptr<const AirColumn>* content = m_columns.look(column);
            air = content ? content->get() : nullptr;
            known &= air != nullptr;
        }
        s32 size = s32(side);
        if (air)
        {
            const AirColumn::Cell cell = air->cell(u32(at[0]) % side, u32(at[1]), u32(at[2]) % side);
            if (cell.solid)
                return Sight::Blocked;
            size = s32(cell.size);
        }

        const __m128i low = _mm_and_si128(voxel, _mm_set1_epi32(-size));
        const __m128i faces = _mm_add_epi32(low, _mm_and_si128(ahead, _mm_set1_epi32(size)));
        const __m128 crossings = _mm_or_ps(never, _mm_andnot_ps(still, _mm_div_ps(_mm_sub_ps(_mm_cvtepi32_ps(faces), origin), divisor)));
        const __m128 first = _mm_min_ss(_mm_min_ss(crossings, _mm_shuffle_ps(crossings, crossings, 1)), _mm_movehl_ps(crossings, crossings));
        const float leaves = _mm_cvtss_f32(first);
        if (!(leaves < end))
            break;
        // Beyond the face it comes to first, and on the other axes where it is then.
        const __m128 lowest = _mm_cvtepi32_ps(low), highest = _mm_add_ps(lowest, _mm_set1_ps(float(size - 1)));
        const __m128 place = _mm_add_ps(origin, _mm_mul_ps(along, _mm_set1_ps(leaves)));
        const __m128i within = _mm_cvttps_epi32(_mm_min_ps(_mm_max_ps(place, lowest), highest));
        const __m128i beyond = _mm_add_epi32(faces, _mm_andnot_si128(ahead, _mm_set1_epi32(-1)));
        const int met = _mm_movemask_ps(_mm_cmpeq_ps(crossings, _mm_shuffle_ps(first, first, 0)));
        const __m128i through = _mm_load_si128(reinterpret_cast<const __m128i*>(Lane[std::countr_zero(u32(met))]));
        voxel = _mm_or_si128(_mm_and_si128(through, beyond), _mm_andnot_si128(through, within));
        if (_mm_movemask_ps(_mm_castsi128_ps(_mm_or_si128(voxel, _mm_cmpgt_epi32(voxel, last)))))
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

    const s32 above = g_air_making->room_over, around = g_air_making->room_around, down = g_air_making->down_as_up;
    s32 best = int_max, found[3]{};
    bool known = true;
    const auto consider = [&](const s32 x, const s32 y, const s32 z) {
        const s32 cost = x * x + z * z + y * y * (y < 0 ? down : 1);
        const s32 voxel[3]{centre[0] + x, centre[1] + y, centre[2] + z};
        if (cost >= best || voxel[0] < 0 || voxel[1] < 0 || voxel[2] < 0 || voxel[0] >= m_grid.size[0] || voxel[1] >= m_grid.size[1] ||
            voxel[2] >= m_grid.size[2])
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

Fvector AirSpace::Grid::corner_of(const u32 column) const
{
    const float side = float(AirColumn::Side) * voxel;
    return {corner.x + float(column % row()) * side, corner.y, corner.z + float(column / row()) * side};
}

Fbox AirSpace::box_of(const u32 column) const
{
    const float voxel = m_grid.voxel, side = float(AirColumn::Side) * voxel;
    const float around = m_body.radius + voxel, over = m_body.half_height + voxel;
    Fbox box;
    box.vMin = m_grid.corner_of(column);
    box.vMax.set(box.vMin.x + side + around, box.vMin.y + float(m_grid.size[1]) * voxel + over, box.vMin.z + side + around);
    box.vMin.sub({around, over, around});
    return box;
}

std::unique_ptr<const AirColumn> AirSpace::make(const u32 column, const std::span<const AirTriangle> level) const
{
    // Half a voxel at least, or a thin wall would have holes.
    const float radius = std::max(m_body.radius / m_grid.voxel, .5f);
    AirCast cast(u32(m_grid.size[1]), {radius, std::max(m_body.half_height / m_grid.voxel, .5f), radius},
        m_grid.corner_of(column), m_grid.voxel);
    cast.add(level);
    return cast.finish();
}

void AirSpace::adopt(const u32 column, std::unique_ptr<const AirColumn> air)
{
    const size_t memory = air->memory();
    m_columns.adopt(column, std::move(air), memory);
}

template <typename Visit>
bool AirSpace::all_in(const Fbox& box, const Visit& visit) const
{
    const float side = float(AirColumn::Side) * m_grid.voxel;
    const auto column_of = [&](const float place, const u32 count) {
        return u32(std::clamp(std::floor(place / side), 0.f, float(count - 1)));
    };
    const u32 row = m_grid.row(), rows = m_grid.rows();
    const u32 last_x = column_of(box.vMax.x - m_grid.corner.x, row), last_z = column_of(box.vMax.z - m_grid.corner.z, rows);
    for (u32 z = column_of(box.vMin.z - m_grid.corner.z, rows); z <= last_z; ++z)
        for (u32 x = column_of(box.vMin.x - m_grid.corner.x, row); x <= last_x; ++x)
            if (!visit(z * row + x))
                return false;
    return true;
}

bool AirSpace::is_same(const Fbox& box, const u32 since) const
{
    return all_in(box, [&](const u32 column) { return m_columns.is_same(column, since); });
}

void AirSpace::changed(const Fbox& box)
{
    // The body touches it from as far away.
    all_in(Fbox(box).grow(m_body.radius + m_grid.voxel), [&](const u32 column) {
        m_columns.changed(column);
        return true;
    });
}
} // namespace Nav

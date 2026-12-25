// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "AirColumn.h"

#include <algorithm>
#include <bit>
#include <emmintrin.h>
#include <optional>

namespace Nav
{
namespace
{
constexpr u64 AllChildren = ~u64(0);
constexpr float Slack = 1e-3f; // for the rounding of the numbers, voxels
static_assert(u32(AirCastGrid::SIDE) == AirColumn::Side && sizeof(AirTriangle) == 9 * sizeof(float));

// How far around a child the others are like it: over the whole cube, over its octant or not at all. `others` are the
// children that are not.
u32 likeness(const u64 others, const u32 child)
{
    // The children of an octant; the upper bits of x, z and y are its place.
    constexpr u64 octant = 0x00330033;
    return !others ? 4 : !(others & octant << (child & 0b101010)) ? 2 : 1;
}

std::optional<AirColumn::Cell> whole_cell(const u64 any, const u64 full, const u32 child, const u32 size)
{
    if (!(any >> child & 1))
        return AirColumn::Cell{likeness(any, child) * size, false};
    if (full >> child & 1)
        return AirColumn::Cell{likeness(~full, child) * size, true};
    return std::nullopt;
}

// Swaps the bits under the mask with those `By` above them.
template <int By>
__m128i swap_bits(const __m128i v, const __m128i mask)
{
    const __m128i differ = _mm_and_si128(_mm_xor_si128(v, _mm_srli_epi64(v, By)), mask);
    return _mm_xor_si128(v, _mm_xor_si128(differ, _mm_slli_epi64(differ, By)));
}

// The sixteen leaves of 64 voxels along x that stand in four rows along z on four floors: a row has a nibble of each, a
// leaf has one of every row. Those of a part go into it one after the other.
void turn_leaves(const u64* const lines, u64 (&parts)[4][64], const u32 first)
{
    const auto load = [](const u64* at) { return _mm_loadu_si128(reinterpret_cast<const __m128i*>(at)); };
    const __m128i apart = _mm_set1_epi64x(0x0000f0f00000f0f0), across = _mm_set1_epi64x(0x00000000ff00ff00);
    __m128i left[4], right[4]; // by the floor: for each leaf the four nibbles it has there
    for (u32 y = 0; y < 4; ++y)
    {
        const __m128i a = load(lines + y * AirColumn::Side), b = load(lines + y * AirColumn::Side + 2);
        const __m128i even = _mm_unpacklo_epi16(a, b), odd = _mm_unpackhi_epi16(a, b);
        const auto turn = [&](const __m128i v) { return swap_bits<24>(swap_bits<12>(v, apart), across); };
        left[y] = turn(_mm_unpacklo_epi16(even, odd));
        right[y] = turn(_mm_unpackhi_epi16(even, odd));
    }
    const auto put = [&](const __m128i (&floors)[4], const u32 part) {
        const auto store = [&](const u32 to, const u32 leaf, const __m128i v) {
            _mm_storeu_si128(reinterpret_cast<__m128i*>(parts[to] + first + leaf), v);
        };
        const __m128i low_a = _mm_unpacklo_epi16(floors[0], floors[1]), low_b = _mm_unpacklo_epi16(floors[2], floors[3]);
        const __m128i high_a = _mm_unpackhi_epi16(floors[0], floors[1]), high_b = _mm_unpackhi_epi16(floors[2], floors[3]);
        store(part, 0, _mm_unpacklo_epi32(low_a, low_b));
        store(part, 2, _mm_unpackhi_epi32(low_a, low_b));
        store(part + 1, 0, _mm_unpacklo_epi32(high_a, high_b));
        store(part + 1, 2, _mm_unpackhi_epi32(high_a, high_b));
    };
    put(left, 0);
    put(right, 2);
}
} // namespace

AirColumn::AirColumn(const std::span<const u64> rows)
{
    for (u32 bottom = 0; bottom < rows.size() / Side; bottom += Side)
    {
        Node block{.first = u32(m_parts.size())};
        // Four parts beside each other along x lie in the same rows.
        for (u32 beside = 0; beside < 16; ++beside)
        {
            const u64* const lines = rows.data() + (bottom + (beside >> 2) * 16) * Side + (beside & 3) * 16;
            u64 any = 0, all = ~u64(0);
            for (u32 y = 0; y < 16; ++y)
                for (u32 z = 0; z < 16; ++z)
                {
                    any |= lines[y * Side + z];
                    all &= lines[y * Side + z];
                }
            if (!any)
                continue;
            if (all == AllChildren)
            {
                const u64 four = u64(15) << beside * 4;
                block.any |= four;
                block.full |= four;
                continue;
            }

            u64 leaves[4][64];
            for (u32 y = 0; y < 4; ++y)
                for (u32 z = 0; z < 4; ++z)
                    turn_leaves(lines + y * 4 * Side + z * 4, leaves, y * 16 + z * 4);
            for (u32 x = 0; x < 4; ++x)
            {
                Node inner{.first = u32(m_leaves.size())};
                u64 mixed[64];
                u32 count = 0;
                for (u32 leaf = 0; leaf < 64; ++leaf)
                {
                    const u64 voxels = leaves[x][leaf];
                    inner.any |= u64(voxels != 0) << leaf;
                    inner.full |= u64(voxels == AllChildren) << leaf;
                    mixed[count] = voxels;
                    count += voxels + 1 > 1;
                }
                m_leaves.insert(m_leaves.end(), mixed, mixed + count);
                const u64 part = u64(1) << (beside * 4 + x);
                if (inner.any)
                    block.any |= part;
                if (inner.full == AllChildren)
                    block.full |= part;
                else if (inner.any)
                    m_parts.push_back(inner);
            }
        }
        m_blocks.push_back(block);
    }
    m_parts.shrink_to_fit();
    m_leaves.shrink_to_fit();
}

AirColumn::Cell AirColumn::cell(const u32 x, const u32 y, const u32 z) const
{
    const auto child_at = [&](const u32 shift) { return (x >> shift & 3) | (z >> shift & 3) << 2 | (y >> shift & 3) << 4; };
    const auto place_of = [](const Node& node, const u32 child) {
        return node.first + u32(std::popcount(node.any & ~node.full & ((u64(1) << child) - 1)));
    };

    const Node& block = m_blocks[y / Side];
    const u32 part = child_at(4);
    if (const std::optional<Cell> whole = whole_cell(block.any, block.full, part, 16))
        return *whole;

    const Node& inner = m_parts[place_of(block, part)];
    const u32 leaf = child_at(2);
    if (const std::optional<Cell> whole = whole_cell(inner.any, inner.full, leaf, 4))
        return *whole;

    const u64 voxels = m_leaves[place_of(inner, leaf)];
    return *whole_cell(voxels, voxels, child_at(0), 1);
}

size_t AirColumn::memory() const
{
    return sizeof(*this) + (m_blocks.capacity() + m_parts.capacity()) * sizeof(Node) + m_leaves.capacity() * sizeof(u64);
}

AirCast::AirCast(const u32 height, const Fvector& half_body, const Fvector& corner, const float voxel)
    : m_grid{{corner.x, corner.y, corner.z}, voxel, {half_body.x + Slack, half_body.y + Slack, half_body.z + Slack}, s32(height)},
      m_rows(size_t(height) * AirColumn::Side)
{
    VERIFY(m_grid.height <= AirCastGrid::HIGHEST);
}

void AirCast::add(const std::span<const AirTriangle> triangles)
{
    simd::air_cast->add(&triangles.data()->data()->x, triangles.size(), m_grid, m_rows.data());
}

std::unique_ptr<const AirColumn> AirCast::finish()
{
    // Nothing flies under the ground: what lies below the lowest solid voxel is solid as well.
    u64 grounded[AirColumn::Side]{}, above[AirColumn::Side]{};
    for (size_t row = 0; row < m_rows.size(); row += AirColumn::Side)
        for (u32 z = 0; z < AirColumn::Side; ++z)
            grounded[z] |= m_rows[row + z];
    for (size_t row = 0; row < m_rows.size() && !std::ranges::equal(above, grounded); row += AirColumn::Side)
        for (u32 z = 0; z < AirColumn::Side; ++z)
        {
            above[z] |= m_rows[row + z];
            m_rows[row + z] |= grounded[z] & ~above[z];
        }
    return std::make_unique<const AirColumn>(m_rows);
}
} // namespace Nav

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Squares on pages of one size: a side is a power of two, a square lies on a multiple of its side. The pages are opened
// and closed by whoever holds what they stand for; the first page with room is asked first, so the last ones empty.
#pragma once

#include <algorithm>
#include <array>
#include <bit>

#include "xrCore/xrCore.h"

namespace xray::render
{
template <u32 PageSide, u32 SmallestSide, u32 PageCount>
class SquarePages
{
    static_assert(std::has_single_bit(PageSide) && std::has_single_bit(SmallestSide) && SmallestSide <= PageSide);

    // A page is a tree of quarters, the children of a node one after another. A node holds the largest free square in it:
    // 0 for none, 1 for the smallest side, one more for each doubling. A node that is free as a whole has free children.
    static constexpr u32 levels = std::countr_zero(PageSide / SmallestSide) + 1;
    static constexpr u32 nodes = ((1u << 2 * levels) - 1) / 3;
    struct Page
    {
        bool open = false;
        std::array<u8, nodes> free{};
    };
    std::array<Page, PageCount> m_pages{};

    static constexpr u32 rank_of(u32 side) { return std::countr_zero(side / SmallestSide) + 1; }

    static void refresh(Page& page, u32 node, u32 rank)
    {
        for (; node; ++rank)
        {
            node = (node - 1) / 4;
            const u8* child = &page.free[4 * node + 1];
            const u8 most = std::max({ child[0], child[1], child[2], child[3] });
            const bool whole = std::all_of(child, child + 4, [rank](u8 free) { return free == rank; });
            page.free[node] = whole ? u8(rank + 1) : most;
        }
    }

public:
    struct Square
    {
        u16 page = 0, x = 0, y = 0, side = 0;
    };

    // The side of the square that holds a side of this length.
    static constexpr u32 side_for(u32 length) { return std::max(std::bit_ceil(length), SmallestSide); }

    // An opened page is empty; a closed one has forgotten its squares.
    void open(u32 page)
    {
        m_pages[page].open = true;
        for (u32 rank = levels, first = 0, count = 1; rank; --rank, first += count, count *= 4)
            std::fill_n(m_pages[page].free.begin() + first, count, u8(rank));
    }
    void close(u32 page) { m_pages[page].open = false; }
    bool is_open(u32 page) const { return m_pages[page].open; }
    bool is_empty(u32 page) const { return m_pages[page].free[0] == levels; }

    // `side` comes from side_for. False when no open page has room for it.
    bool take(u32 side, Square& square)
    {
        if (side > PageSide)
            return false;
        const u32 wanted = rank_of(side);
        const auto page = std::find_if(m_pages.begin(), m_pages.end(), [wanted](const Page& p) { return p.open && p.free[0] >= wanted; });
        if (page == m_pages.end())
            return false;

        // Down into the quarter whose largest free square is the closest to the wanted one: the large ones stay whole.
        u32 node = 0, x = 0, y = 0;
        for (u32 rank = levels, half = PageSide / 2; rank > wanted; --rank, half /= 2)
        {
            u32 best = 4;
            for (u32 quarter = 0; quarter < 4; ++quarter)
            {
                const u8 free = page->free[4 * node + 1 + quarter];
                if (free >= wanted && (best == 4 || free < page->free[4 * node + 1 + best]))
                    best = quarter;
            }
            node = 4 * node + 1 + best;
            x += best & 1 ? half : 0;
            y += best & 2 ? half : 0;
        }
        page->free[node] = 0;
        refresh(*page, node, wanted);
        square = { u16(page - m_pages.begin()), u16(x), u16(y), u16(side) };
        return true;
    }

    // A square of an open page.
    void give(const Square& square)
    {
        const u32 rank = rank_of(square.side);
        u32 node = 0;
        for (u32 half = PageSide / 2; half >= square.side; half /= 2)
            node = 4 * node + 1 + (square.x & half ? 1 : 0) + (square.y & half ? 2 : 0);
        Page& page = m_pages[square.page];
        page.free[node] = u8(rank);
        refresh(page, node, rank);
    }
};
} // namespace xray::render

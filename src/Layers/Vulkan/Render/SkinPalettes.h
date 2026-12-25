// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The bones of the frame's poses and their places in the upload memory of a flush of the skinning pass (Skinning.cpp).
// Every part of a model names the same palettes, and one that stands still names one twice: a flush gives a palette one
// place and writes it once.
#pragma once

#include <algorithm>

#include <xmmintrin.h>

#include "xrCore/xrCore.h"

namespace xray::render
{
class SkinPalettes
{
    struct Palette
    {
        u32 first_row, rows;
        u32 flush; // the last one that placed it
        u32 place; // its first row in the memory of that flush
    };
    xr_vector<Fvector4> m_rows;
    xr_vector<Palette> m_palettes;
    xr_vector<u32> m_placed; // by the flush under way, in the order of their places
    u32 m_flush{};
    u32 m_placed_rows{};

public:
    void clear()
    {
        m_rows.clear();
        m_palettes.clear();
    }

    // Three rows a bone, as da_skinning.hlsl reads them.
    u32 add(const xr_vector<Fmatrix>& bones)
    {
        const u32 index = u32(m_palettes.size());
        const size_t first = m_rows.size();
        m_palettes.push_back({u32(first), u32(bones.size()) * 3, 0, 0});
        m_rows.resize(first + bones.size() * 3);
        float* out = &m_rows.data()[first].x;
        for (const Fmatrix& m : bones)
        {
            __m128 i = _mm_loadu_ps(&m.i.x), j = _mm_loadu_ps(&m.j.x), k = _mm_loadu_ps(&m.k.x), c = _mm_loadu_ps(&m.c.x);
            _MM_TRANSPOSE4_PS(i, j, k, c);
            _mm_storeu_ps(out, i);
            _mm_storeu_ps(out + 4, j);
            _mm_storeu_ps(out + 8, k);
            out += 12;
        }
        return index;
    }

    // Every flush has memory of its own: nothing is placed in it yet.
    void begin_flush()
    {
        ++m_flush;
        m_placed.clear();
        m_placed_rows = 0;
    }

    void place(u32 index)
    {
        Palette& palette = m_palettes[index];
        if (palette.flush == m_flush)
            return;
        palette.flush = m_flush;
        palette.place = m_placed_rows;
        m_placed_rows += palette.rows;
        m_placed.push_back(index);
    }

    // The bytes of all that is placed, and where a placed palette begins in them.
    u64 placed_bytes() const { return u64(m_placed_rows) * sizeof(Fvector4); }
    u64 offset(u32 index) const { return u64(m_palettes[index].place) * sizeof(Fvector4); }

    // From the first place to the last: the memory is write-combined.
    void write(Fvector4* out) const
    {
        for (const u32 index : m_placed)
            out = std::copy_n(m_rows.data() + m_palettes[index].first_row, m_palettes[index].rows, out);
    }
};
} // namespace xray::render

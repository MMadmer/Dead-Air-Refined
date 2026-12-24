// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

namespace xray::render
{
// What a draw of a moving object says of itself to the vertex shaders that take it by the draw's index and not from
// constants: draws that differ in nothing else go out as one call. shaders/r3/da_draw_record.h reads it row by row.
struct DrawPlace
{
    Fvector4 wvp[4]; // m_WVP
};

struct DrawRecord
{
    DrawPlace place;
    Fvector4 wv[3]; // m_WV
    Fvector4 w[3]; // m_W
    Fvector4 wvp_nojit[4]; // m_WVP_nojit
    Fvector4 wvp_prev[4]; // m_WVP_prev
    Fvector4 material; // L_material
    Fvector4 hemi_pos; // hemi_cube_pos_faces
    Fvector4 hemi_neg; // hemi_cube_neg_faces
};
static_assert(sizeof(DrawPlace) == 64 && sizeof(DrawRecord) == 336);

// The rows a shader multiplies a column by.
template <size_t Rows>
void write_record_rows(Fvector4 (&rows)[Rows], const Fmatrix& m)
{
    rows[0].set(m.i.x, m.j.x, m.k.x, m.c.x);
    rows[1].set(m.i.y, m.j.y, m.k.y, m.c.y);
    rows[2].set(m.i.z, m.j.z, m.k.z, m.c.z);
    if constexpr (Rows == 4)
        rows[3].set(m._14_, m._24_, m._34_, m._44_);
}
} // namespace xray::render

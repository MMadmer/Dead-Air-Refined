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
    rows[0].set(m._11, m._21, m._31, m._41);
    rows[1].set(m._12, m._22, m._32, m._42);
    rows[2].set(m._13, m._23, m._33, m._43);
    if constexpr (Rows == 4)
        rows[3].set(m._14, m._24, m._34, m._44);
}
} // namespace xray::render

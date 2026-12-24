#include "stdafx.h"
#pragma hdrstop

#include "R_Backend_hemi.h"

namespace xray::render
{
R_hemi::R_hemi(CBackend& cmd_list_in) : cmd_list(cmd_list_in) { unmap(); }
void R_hemi::unmap()
{
    c_pos_faces = nullptr;
    c_neg_faces = nullptr;
    c_material = nullptr;
    c_pass_material = nullptr;
    m_pass_material = -1.f;
}

void R_hemi::set_pos_faces(float posx, float posy, float posz)
{
    if (c_pos_faces)
        cmd_list.set_c(c_pos_faces, posx, posy, posz, 0.f);
}
void R_hemi::set_neg_faces(float negx, float negy, float negz)
{
    if (c_neg_faces)
        cmd_list.set_c(c_neg_faces, negx, negy, negz, 0.f);
}

void R_hemi::set_material(float x, float y, float z, float w)
{
    if (c_material)
        cmd_list.set_c(c_material, x, y, z, w);
}

void R_hemi::set_pass_material(float material)
{
    if (!c_pass_material || m_pass_material == material)
        return;
    m_pass_material = material;
    cmd_list.set_c(c_pass_material, material);
}
} // namespace xray::render

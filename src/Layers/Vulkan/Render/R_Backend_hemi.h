#pragma once

#include "Include/xrRender/RenderVisual.h" //--#SM+#--

namespace xray::render
{
class R_hemi
{
public:
    R_constant* c_pos_faces;
    R_constant* c_neg_faces;
    R_constant* c_material;
    R_constant* c_pass_material; // what L_material.w says, for the shaders whose draws go out together

public:
    explicit R_hemi(CBackend& cmd_list_in);
    void unmap();

    void set_c_pos_faces(R_constant* C) { c_pos_faces = C; }
    void set_c_neg_faces(R_constant* C) { c_neg_faces = C; }
    void set_c_material(R_constant* C) { c_material = C; }
    void set_c_pass_material(R_constant* C) { c_pass_material = C; }
    void set_pos_faces(float posx, float posy, float posz);
    void set_neg_faces(float negx, float negy, float negz);
    void set_material(float x, float y, float z, float w);
    void set_pass_material(float material);

    CBackend& cmd_list;

private:
    float m_pass_material; // what the constant holds, negative while nothing is known
};
} // namespace xray::render

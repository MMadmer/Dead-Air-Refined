#pragma once

namespace xray::render
{
// mesh_ms: the pass takes that mesh shader (vertex slot) and the grass amplification shader (geometry
// slot) instead of the vertex shader (mesh grass, mesh.md 3.6); false when the material
// has no mesh variant (bump, lightmap, HQ) - then nothing was compiled.
// ps_define: a macro of the caller's own variant of the pixel shader.
bool uber_deffer(CBlender_Compile& C, bool hq, LPCSTR _vspec, LPCSTR _pspec, BOOL _aref, LPCSTR _detail_replace = nullptr,
    bool DO_NOT_FINISH = false, bool zwrite = true, LPCSTR mesh_ms = nullptr, LPCSTR ps_define = nullptr);
// The variant of a model that wets itself (da_wet_model.h) and the stencil it leaves: the full-screen wet pass takes
// the pixels of 1 alone (CRenderTarget::draw_rain).
constexpr pcstr k_model_wet = "DA_MODEL_WET";
constexpr u32 k_model_wet_stencil = 0x03;
void uber_shadow(CBlender_Compile& C, LPCSTR _vspec, LPCSTR detailReplace = nullptr);
// The shadow-pass element of mesh grass (mesh.md 3.10): the mesh shader, the grass amplification
// shader and the alpha-test-only pixel shader over the detail texture; the caller finishes the pass.
void uber_detail_mesh_depth(CBlender_Compile& C, LPCSTR mesh_ms);
} // namespace xray::render

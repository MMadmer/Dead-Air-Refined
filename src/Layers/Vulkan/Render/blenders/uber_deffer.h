#pragma once

namespace xray::render
{
// mesh_ms: the pass takes that mesh shader (vertex slot) and the grass amplification shader (geometry
// slot) instead of the vertex shader (mesh grass, mesh.md 3.6); false when the material
// has no mesh variant (bump, lightmap, HQ) - then nothing was compiled.
// ps_define: a macro of the caller's own variant of the pixel shader.
bool uber_deffer(CBlender_Compile& C, bool hq, LPCSTR _vspec, LPCSTR _pspec, BOOL _aref, LPCSTR _detail_replace = nullptr,
    bool DO_NOT_FINISH = false, bool zwrite = true, LPCSTR mesh_ms = nullptr, LPCSTR ps_define = nullptr);
// The variant of a model that wets itself (da_wet_model.h).
constexpr pcstr k_model_wet = "DA_MODEL_WET";
// What a pixel of the G-buffer shows, in the stencil's low bits until the lights take them: the level, a model - it wets
// itself, and the full-screen wet pass leaves it out (CRenderTarget::draw_rain) -, or grass, which takes no marks
// (da_decals.cpp). models_pbr.s states the model's as a number.
constexpr u32 k_stencil_level = 0x01, k_stencil_model = 0x03, k_stencil_grass = 0x05;
constexpr u32 k_stencil_surface = 0x07; // the mask of them
// The lights' markers begin over them (CRenderTarget::dwLightMarkerID).
constexpr u32 k_stencil_light = 0x07;
void uber_shadow(CBlender_Compile& C, LPCSTR _vspec, LPCSTR detailReplace = nullptr);
// The shadow-pass element of mesh grass (mesh.md 3.10): the mesh shader, the grass amplification
// shader and the alpha-test-only pixel shader over the detail texture; the caller finishes the pass.
void uber_detail_mesh_depth(CBlender_Compile& C, LPCSTR mesh_ms);
} // namespace xray::render

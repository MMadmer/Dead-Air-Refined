#pragma once

namespace xray::render
{
// ps_define: a macro of the caller's own variant of the pixel shader.
bool uber_deffer(CBlender_Compile& C, bool hq, LPCSTR _vspec, LPCSTR _pspec, BOOL _aref, LPCSTR _detail_replace = nullptr,
    bool DO_NOT_FINISH = false, bool zwrite = true, LPCSTR ps_define = nullptr);
// The variant of a model that wets itself (da_wet_model.h).
constexpr pcstr k_model_wet = "DA_MODEL_WET";
// What a pixel of the G-buffer shows, in the stencil's low bits until the lights take them: the level, a model - it wets
// itself, and the full-screen wet pass leaves it out (CRenderTarget::draw_rain) -, or grass, which takes no marks
// (da_decals.cpp). models_pbr.s states the model's as a number.
constexpr u32 k_stencil_level = 0x01, k_stencil_model = 0x03, k_stencil_grass = 0x05;
constexpr u32 k_stencil_surface = 0x07; // the mask of them
// Where a hand of the first person is seen among the things of the world, while the hands are drawn (render_hud).
constexpr u32 k_stencil_hand = 0x08;
// The lights' markers begin over them (CRenderTarget::dwLightMarkerID).
constexpr u32 k_stencil_light = 0x07;
void uber_shadow(CBlender_Compile& C, LPCSTR _vspec, LPCSTR detailReplace = nullptr);
} // namespace xray::render

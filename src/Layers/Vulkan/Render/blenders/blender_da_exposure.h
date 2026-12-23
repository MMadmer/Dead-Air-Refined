// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

namespace xray::render
{
// The exposure meter's passes (r4_rendertarget_phase_exposure.cpp), all compute.
inline constexpr pcstr da_meter_luma_rt = "$user$da_meter"; // R32F: the mean luminance of each block of the small picture

inline constexpr u32 da_exposure_e_meter = 0;
inline constexpr u32 da_exposure_e_adapt = 1;
inline constexpr u32 da_exposure_e_blur_h = 2;
inline constexpr u32 da_exposure_e_blur_v = 3;

class CBlender_da_exposure final : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: Dead Air exposure meter"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};
} // namespace xray::render

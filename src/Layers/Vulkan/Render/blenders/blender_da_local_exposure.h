// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

namespace xray::render
{
// The local exposure's maps (r4_rendertarget_phase_da_local_exposure.cpp): the frame's log luminance and its square,
// the blur's second target, and the adapted mean of the whole frame.
inline constexpr pcstr da_lexp_rt = "$user$da_lexp";
inline constexpr pcstr da_lexp_temp_rt = "$user$da_lexp_t";
inline constexpr pcstr da_lexp_mean_rt = "$user$da_lexp_mean";

inline constexpr u32 da_lexp_e_down = 0;
inline constexpr u32 da_lexp_e_blur_h = 1;
inline constexpr u32 da_lexp_e_blur_v = 2;
inline constexpr u32 da_lexp_e_mean = 3;

class CBlender_da_local_exposure final : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: Dead Air local exposure"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};
} // namespace xray::render

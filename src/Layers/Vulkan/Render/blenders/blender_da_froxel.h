// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

namespace xray::render
{
// The froxel volume's passes (r4_rendertarget_phase_froxels.cpp): 0 the injection (the air's density and the sun's
// visibility, the history reprojected in), 1 the integration, 2 the apply into the volumetric light target, 3 the lamps'
// volume begun, its history reprojected in, 4 a shadow atlas batch's lamps added to it.
inline constexpr pcstr da_froxel_cur_rt = "$user$da_froxel_cur"; // RG16F: density, sun visibility (the lit particles too)
inline constexpr pcstr da_froxel_hist_rt = "$user$da_froxel_hist"; // the previous frame's copy of it
inline constexpr pcstr da_froxel_lamps_rt = "$user$da_froxel_lamps"; // RGBA16F: the lamps' light, the frame's share
inline constexpr pcstr da_froxel_lamps_hist_rt = "$user$da_froxel_lamps_hist"; // the previous frame's
inline constexpr pcstr da_froxel_int_rt = "$user$da_froxel_int"; // RGBA16F: the glow up to each slice, transmittance

class CBlender_da_froxel final : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: Dead Air froxel volume"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};
} // namespace xray::render

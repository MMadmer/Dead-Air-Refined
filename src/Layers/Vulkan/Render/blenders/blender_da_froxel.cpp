// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#pragma hdrstop

#include "blender_da_froxel.h"

namespace xray::render
{
void CBlender_da_froxel::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    switch (C.iElement)
    {
    case 0:
        C.r_ComputePass("da_froxel_inject");
        C.r_Texture("s_smap_array", r2_RT_smap_depth);
        C.r_Texture("s_cloud_map", r2_RT_cloud_map);
        C.r_Texture("s_blue_noise", r2_blue_noise);
        C.r_Texture("s_froxel_hist", da_froxel_hist_rt);
        C.r_Texture("s_wind_air", "$user$wind_air");
        C.r_SamplerState("smp_smap");
        C.r_SamplerState("smp_rtlinear");
        C.r_SamplerState("smp_linear");
        C.r_End();
        break;
    case 1:
        C.r_ComputePass("da_froxel_integrate");
        C.r_Texture("s_froxel_cur", da_froxel_cur_rt);
        C.r_Texture("s_froxel_lamps", da_froxel_lamps_rt);
        C.r_Texture("s_da_smoke", "$user$da_smoke");
        C.r_Texture("s_smoke_air", "$user$da_smoke_air");
        C.r_SamplerState("smp_rtlinear");
        C.r_End();
        break;
    case 2:
        C.r_Pass("da_fullscreen", "da_froxel_apply", FALSE, FALSE, FALSE, TRUE, gvk::LEGACY_BLEND_ONE, gvk::LEGACY_BLEND_ONE);
        C.r_Texture("s_position", r2_RT_P);
        C.r_Texture("s_froxel_int", da_froxel_int_rt);
        C.r_SamplerState("smp_nofilter");
        C.r_SamplerState("smp_rtlinear");
        C.r_End();
        break;
    case 3:
        C.r_ComputePass("da_froxel_lamps_begin");
        C.r_Texture("s_froxel_lamps_hist", da_froxel_lamps_hist_rt);
        C.r_Texture("s_da_lights", "$user$da_lights");
        C.r_Texture("s_da_light_grid", "$user$da_light_grid");
        C.r_SamplerState("smp_rtlinear");
        C.r_End();
        break;
    case 4: // (the lamps' records and projectors are bound by slot: da_lv_bind_compute)
        C.r_ComputePass("da_froxel_lamps");
        C.r_Texture("s_smap", r2_RT_smap_depth);
        C.r_SamplerState("smp_smap");
        C.r_SamplerState("smp_rtlinear");
        C.r_End();
        break;
    }
}
} // namespace xray::render

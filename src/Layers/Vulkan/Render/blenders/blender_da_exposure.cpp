// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#pragma hdrstop

#include "blender_da_exposure.h"

namespace xray::render
{
void CBlender_da_exposure::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    switch (C.iElement)
    {
    case da_exposure_e_meter:
        C.r_ComputePass("da_exposure_meter");
        C.r_dx11Texture("s_image", r2_RT_SSR);
        C.r_dx11Texture("s_vollight", r2_RT_generic2);
        C.r_dx11Texture("s_tonemap", r2_RT_luminance_cur);
        C.r_dx11Sampler("smp_rtlinear");
        break;
    case da_exposure_e_adapt:
        C.r_ComputePass("da_exposure_adapt");
        C.r_dx11Texture("s_meter", da_meter_luma_rt);
        C.r_dx11Texture("s_tonemap", r2_RT_luminance_src);
        break;
    case da_exposure_e_blur_h:
        C.r_ComputePass("da_exposure_blur");
        C.r_dx11Texture("s_bloom", r2_RT_bloom1);
        break;
    case da_exposure_e_blur_v:
        C.r_ComputePass("da_exposure_blur");
        C.r_dx11Texture("s_bloom", r2_RT_bloom2);
        break;
    default: return;
    }
    C.r_End();
}
} // namespace xray::render

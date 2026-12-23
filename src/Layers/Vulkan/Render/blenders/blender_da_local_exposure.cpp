// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#pragma hdrstop

#include "blender_da_local_exposure.h"

namespace xray::render
{
void CBlender_da_local_exposure::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    switch (C.iElement)
    {
    case da_lexp_e_down:
        C.r_Pass("da_fullscreen", "da_local_exposure_down", FALSE, FALSE, FALSE);
        C.r_dx11Texture("s_image", r2_RT_generic0);
        break;
    case da_lexp_e_blur_h:
        C.r_Pass("da_fullscreen", "da_local_exposure_blur", FALSE, FALSE, FALSE);
        C.r_dx11Texture("s_da_lexp", da_lexp_rt);
        break;
    case da_lexp_e_blur_v:
        C.r_Pass("da_fullscreen", "da_local_exposure_blur", FALSE, FALSE, FALSE);
        C.r_dx11Texture("s_da_lexp", da_lexp_temp_rt);
        break;
    // The adaptation is the blend: the pass's alpha is this frame's share of the new mean.
    case da_lexp_e_mean:
        C.r_Pass("da_fullscreen", "da_local_exposure_mean", FALSE, FALSE, FALSE, TRUE, gvk::LEGACY_BLEND_SRCALPHA,
            gvk::LEGACY_BLEND_INVSRCALPHA);
        C.r_dx11Texture("s_da_lexp", da_lexp_rt);
        break;
    default: return;
    }
    C.r_dx11Sampler("smp_rtlinear");
    C.r_End();
}
} // namespace xray::render

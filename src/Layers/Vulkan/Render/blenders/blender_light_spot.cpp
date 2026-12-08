#include "stdafx.h"
#pragma hdrstop

#include "blender_light_spot.h"

namespace xray::render::RENDER_NAMESPACE
{
// The stock spot accumulation: OpenGL's (DirectX 11, 12 and Vulkan light the lamps as volumes, da_light_volumes.h).


void CBlender_accum_volumetric_msaa::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    if (Name)
        RImplementation.m_MSAASample = atoi(Definition);
    else
        RImplementation.m_MSAASample = -1;

    switch (C.iElement)
    {
    case 0: // masking
        C.r_Pass("accum_volumetric", "accum_volumetric_msaa", false, FALSE, FALSE);

        C.r_dx11Texture("s_lmap", C.L_textures[0]);
        C.r_dx11Texture("s_smap", r2_RT_smap_depth);
        C.r_dx11Texture("s_noise", "fx" DELIMITER "fx_noise");

        C.r_dx11Sampler("smp_rtlinear");
        C.r_dx11Sampler("smp_smap");
        C.r_dx11Sampler("smp_linear");
        C.r_End();
        break;
    }
    RImplementation.m_MSAASample = -1;
}
} // namespace xray::render::RENDER_NAMESPACE

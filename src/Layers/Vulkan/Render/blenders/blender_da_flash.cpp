// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "blender_da_flash.h"

namespace xray::render
{
void CBlender_da_flash::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);
    if (C.iElement)
        return;

    C.r_Pass("da_fullscreen", "accum_flash", FALSE, FALSE, FALSE, TRUE, gvk::LEGACY_BLEND_ONE, gvk::LEGACY_BLEND_ONE);
    C.r_CullMode(gvk::LEGACY_CULL_NONE);
    C.r_dx11Texture("s_position", r2_RT_P);
    C.r_dx11Texture("s_normal", r2_RT_N);
    C.r_dx11Texture("s_diffuse", r2_RT_albedo); // the gloss (lmodel.h)
    C.r_dx11Texture("s_material", r2_material);
    C.r_dx11Texture("s_smap_flash", r2_RT_smap_flash);
    C.r_dx11Sampler("smp_nofilter");
    C.r_dx11Sampler("smp_material");
    C.r_dx11Sampler("smp_smap");
    C.r_End();
}
} // namespace xray::render

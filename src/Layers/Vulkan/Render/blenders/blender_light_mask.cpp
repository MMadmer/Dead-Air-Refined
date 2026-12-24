#include "stdafx.h"
#pragma hdrstop

#include "blender_light_mask.h"

namespace xray::render
{
CBlender_accum_direct_mask::CBlender_accum_direct_mask() { description.CLS = 0; }
CBlender_accum_direct_mask::~CBlender_accum_direct_mask() {}
void CBlender_accum_direct_mask::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    if (C.iElement)
        return;
    // The stencil mask of the directional light.
    C.r_Pass("stub_notransform_t", "accum_sun_mask_nomsaa", false, FALSE, FALSE, TRUE, gvk::LEGACY_BLEND_ZERO, gvk::LEGACY_BLEND_ONE,
        TRUE, 1);
    C.r_dx11Texture("s_position", r2_RT_P);
    C.r_dx11Sampler("smp_nofilter");
    C.r_ColorWriteEnable(false, false, false, false);
    C.r_End();
}
} // namespace xray::render

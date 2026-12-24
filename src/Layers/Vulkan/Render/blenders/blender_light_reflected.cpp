#include "stdafx.h"
#pragma hdrstop

#include "blender_light_reflected.h"

namespace xray::render
{
CBlender_accum_reflected::CBlender_accum_reflected() { description.CLS = 0; }
CBlender_accum_reflected::~CBlender_accum_reflected() {}
void CBlender_accum_reflected::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);
    constexpr BOOL blend = TRUE;
    gvk::LegacyBlend dest = blend ? gvk::LEGACY_BLEND_ONE : gvk::LEGACY_BLEND_ZERO;

    C.r_Pass("accum_volume", "accum_indirect_nomsaa", false, FALSE, FALSE, blend, gvk::LEGACY_BLEND_ONE, dest);
    C.r_dx11Texture("s_position", r2_RT_P);
    C.r_dx11Texture("s_diffuse", r2_RT_albedo); // the gloss (lmodel.h)
    C.r_dx11Texture("s_material", r2_material);
    C.r_dx11Texture("s_accumulator", r2_RT_accum);

    C.r_dx11Sampler("smp_nofilter");
    C.r_dx11Sampler("smp_material");
    C.r_End();
}
} // namespace xray::render

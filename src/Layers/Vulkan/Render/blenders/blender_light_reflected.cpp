#include "stdafx.h"
#pragma hdrstop

#include "blender_light_reflected.h"

namespace xray::render::RENDER_NAMESPACE
{
CBlender_accum_reflected::CBlender_accum_reflected() { description.CLS = 0; }
CBlender_accum_reflected::~CBlender_accum_reflected() {}
void CBlender_accum_reflected::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);
    BOOL blend = RImplementation.o.fp16_blend;
    gvk::LegacyBlend dest = blend ? gvk::LEGACY_BLEND_ONE : gvk::LEGACY_BLEND_ZERO;

    C.r_Pass("accum_volume", "accum_indirect_nomsaa", false, FALSE, FALSE, blend, gvk::LEGACY_BLEND_ONE, dest);
    // C.r_Sampler_rtf		("s_position",		r2_RT_P);
    // C.r_Sampler_rtf		("s_normal",		r2_RT_N);
    // C.r_Sampler_clw		("s_material",		r2_material);
    // C.r_Sampler_rtf		("s_accumulator",	r2_RT_accum		);
    C.r_dx11Texture("s_position", r2_RT_P);
    C.r_dx11Texture("s_normal", r2_RT_N);
    C.r_dx11Texture("s_diffuse", r2_RT_albedo); // the gloss (lmodel.h)
    C.r_dx11Texture("s_material", r2_material);
    C.r_dx11Texture("s_accumulator", r2_RT_accum);

    C.r_dx11Sampler("smp_nofilter");
    C.r_dx11Sampler("smp_material");
    C.r_End();
}

void CBlender_accum_reflected_msaa::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);
    BOOL blend = RImplementation.o.fp16_blend;
    gvk::LegacyBlend dest = blend ? gvk::LEGACY_BLEND_ONE : gvk::LEGACY_BLEND_ZERO;

    if (Name)
        RImplementation.m_MSAASample = atoi(Definition);
    else
        RImplementation.m_MSAASample = -1;

    C.r_Pass("accum_volume", "accum_indirect_msaa", false, FALSE, FALSE, blend, gvk::LEGACY_BLEND_ONE, dest);
    // C.r_Sampler_rtf		("s_position",		r2_RT_P);
    // C.r_Sampler_rtf		("s_normal",		r2_RT_N);
    // C.r_Sampler_clw		("s_material",		r2_material);
    // C.r_Sampler_rtf		("s_accumulator",	r2_RT_accum		);
    C.r_dx11Texture("s_position", r2_RT_P);
    C.r_dx11Texture("s_normal", r2_RT_N);
    C.r_dx11Texture("s_diffuse", r2_RT_albedo); // the gloss (lmodel.h)
    C.r_dx11Texture("s_material", r2_material);
    C.r_dx11Texture("s_accumulator", r2_RT_accum);

    C.r_dx11Sampler("smp_nofilter");
    C.r_dx11Sampler("smp_material");
    C.r_End();

    RImplementation.m_MSAASample = -1;
}
} // namespace xray::render::RENDER_NAMESPACE

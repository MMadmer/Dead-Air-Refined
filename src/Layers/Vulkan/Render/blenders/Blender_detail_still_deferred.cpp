#include "stdafx.h"
#pragma hdrstop

#include "Blender_detail_still.h"
#include "uber_deffer.h"

namespace xray::render
{
CBlender_Detail_Still::CBlender_Detail_Still()
{
    description.CLS = B_DETAIL;
    description.version = 0;
}

void CBlender_Detail_Still::Save(IWriter& fs)
{
    IBlender::Save(fs);
    xrPWRITE_PROP(fs, "Alpha-blend", xrPID_BOOL, oBlend);
}

void CBlender_Detail_Still::Load(IReader& fs, u16 version)
{
    IBlender::Load(fs, version);
    xrPREAD_PROP(fs, xrPID_BOOL, oBlend);
}

LPCSTR CBlender_Detail_Still::getComment()
{
    return "LEVEL: detail objects";
}

// The season's snow under the stock details (da_detail_common.h buries a tuft its depth covers): the two
// textures of r3\da_snow_sample.h by name, and the samplers it may use. Each call looks its name up in
// the compiled shaders' tables and returns silently where none reads it.
// The stock detail cards write the foliage material (deffer_base_aref_flat.ps): the full-screen snow layer
// leaves them to their own season (keep, height, burial in the snow) like the blade grass beside them.
constexpr pcstr k_stock_detail = "DA_STOCK_DETAIL";

static void detail_bind_snow(CBlender_Compile& C)
{
    C.r_dx11Texture("s_da_snow_fine", "$user$da_snow_fine");
    C.r_dx11Texture("s_da_snow_level", "$user$da_snow_level");
    C.r_dx11Sampler("smp_rtlinear");
    C.r_dx11Sampler("smp_nofilter");
    C.r_dx11Sampler("smp_linear");
}

void CBlender_Detail_Still::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    switch (C.iElement)
    {
    case SE_R2_NORMAL_HQ: // deffer wave
        uber_deffer(C, false, "detail_w", "base", true, nullptr, true, true, k_stock_detail);
        detail_bind_snow(C);
        C.r_Stencil(TRUE, gvk::CMP_ALWAYS, 0xff, 0x7f, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
        C.r_StencilRef(k_stencil_grass);
        C.r_CullMode(gvk::LEGACY_CULL_NONE);
        C.r_End();
        break;
    case SE_R2_NORMAL_LQ: // deffer still
        uber_deffer(C, false, "detail_s", "base", true, nullptr, true, true, k_stock_detail);
        detail_bind_snow(C);
        C.r_Stencil(TRUE, gvk::CMP_ALWAYS, 0xff, 0x7f, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
        C.r_StencilRef(k_stencil_grass);
        C.r_CullMode(gvk::LEGACY_CULL_NONE);
        C.r_End();
        break;
    }
}
} // namespace xray::render

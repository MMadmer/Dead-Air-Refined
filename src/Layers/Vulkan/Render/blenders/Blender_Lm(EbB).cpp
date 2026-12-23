#include "stdafx.h"
#pragma hdrstop

#include "Blender_Lm(EbB).h"

namespace xray::render
{
CBlender_LmEbB::CBlender_LmEbB()
{
    description.CLS = B_LmEbB;
    description.version = 0x1;
    xr_strcpy(oT2_Name, "$null");
    xr_strcpy(oT2_xform, "$null");
    oBlend.value = FALSE;
}

void CBlender_LmEbB::Save(IWriter& fs)
{
    description.version = 0x1;
    IBlender::Save(fs);
    xrPWRITE_MARKER(fs, "Environment map");
    xrPWRITE_PROP(fs, "Name", xrPID_TEXTURE, oT2_Name);
    xrPWRITE_PROP(fs, "Transform", xrPID_MATRIX, oT2_xform);
    xrPWRITE_PROP(fs, "Alpha-Blend", xrPID_BOOL, oBlend);
}

void CBlender_LmEbB::Load(IReader& fs, u16 version)
{
    IBlender::Load(fs, version);
    xrPREAD_MARKER(fs);
    xrPREAD_PROP(fs, xrPID_TEXTURE, oT2_Name);
    xrPREAD_PROP(fs, xrPID_MATRIX, oT2_xform);
    if (version >= 0x1)
    {
        xrPREAD_PROP(fs, xrPID_BOOL, oBlend);
    }
}

LPCSTR CBlender_LmEbB::getComment()
{
    return "LEVEL: lmap*(env^base)";
}

BOOL CBlender_LmEbB::canBeLMAPped()
{
    return TRUE;
}

void CBlender_LmEbB::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    R_ASSERT3(C.L_textures.size() >= 2, "Not enought textures for shader, base tex: %s", C.L_textures[0].c_str());

    switch (C.iElement)
    {
    case SE_R1_NORMAL_HQ:
    case SE_R1_NORMAL_LQ:
        // Level view
        if (oBlend.value)
            C.r_Pass("lmapE", "lmapE", TRUE, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_SRCALPHA, gvk::LEGACY_BLEND_INVSRCALPHA, TRUE, 0);
        else
            C.r_Pass("lmapE", "lmapE", TRUE);
        C.r_dx11Texture("s_base", C.L_textures[0]);
        C.r_dx11Sampler("smp_base");
        C.r_dx11Texture("s_lmap", C.L_textures[1]);
        C.r_dx11Sampler("smp_linear");
        C.r_dx11Texture("s_hemi", C.L_textures[2].c_str());
        C.r_dx11Sampler("smp_rtlinear");
        C.r_dx11Texture("s_env", oT2_Name);
        C.r_End();
        break;
    }
}
} // namespace xray::render

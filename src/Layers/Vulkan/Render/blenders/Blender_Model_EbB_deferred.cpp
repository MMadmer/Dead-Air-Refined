#include "stdafx.h"
#pragma hdrstop

#include "Blender_Model_EbB.h"
#include "uber_deffer.h"

namespace xray::render::RENDER_NAMESPACE
{
CBlender_Model_EbB::CBlender_Model_EbB()
{
    description.CLS = B_MODEL_EbB;
    description.version = 0x1;
    xr_strcpy(oT2_Name, "$null");
    xr_strcpy(oT2_xform, "$null");
    oBlend.value = FALSE;
}

void CBlender_Model_EbB::Save(IWriter& fs)
{
    description.version = 0x1;
    IBlender::Save(fs);
    xrPWRITE_MARKER(fs, "Environment map");
    xrPWRITE_PROP(fs, "Name", xrPID_TEXTURE, oT2_Name);
    xrPWRITE_PROP(fs, "Transform", xrPID_MATRIX, oT2_xform);
    xrPWRITE_PROP(fs, "Alpha-Blend", xrPID_BOOL, oBlend);
}

void CBlender_Model_EbB::Load(IReader& fs, u16 version)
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

LPCSTR CBlender_Model_EbB::getComment()
{
    return "MODEL: env^base";
}

void CBlender_Model_EbB::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    if (oBlend.value)
    {
        // forward
        LPCSTR vsname = nullptr;
        LPCSTR psname = nullptr;
        switch (C.iElement)
        {
        case 0:
        case 1:
            vsname = psname = "model_env_lq";
            C.r_Pass(vsname, psname, TRUE, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_SRCALPHA, gvk::LEGACY_BLEND_INVSRCALPHA, TRUE, 0);
            // C.r_Sampler			("s_base",	C.L_textures[0]);
            // C.r_Sampler			("s_env",	oT2_Name,false,gvk::TADDRESS_CLAMP);
            C.r_dx11Texture("s_base", C.L_textures[0]);
            C.r_dx11Texture("s_env", oT2_Name);
            // The weather's sky and the scene's light for the glass (model_env_lq.ps, da_particle_light.h).
            C.r_dx11Texture("sky_s0", r2_T_sky0);
            C.r_dx11Texture("sky_s1", r2_T_sky1);
            C.r_dx11Texture("s_froxel_cur", "$user$da_froxel_cur");
            C.r_dx11Texture("s_tonemap", r2_RT_luminance_cur);
            C.r_dx11Texture("env_s0", r2_T_envs0);
            C.r_dx11Texture("env_s1", r2_T_envs1);

            C.r_dx11Sampler("smp_base");
            C.r_dx11Sampler("smp_rtlinear");
            C.r_End();
            break;
        }
    }
    else
    {
        // deferred
        switch (C.iElement)
        {
        case SE_R2_NORMAL_HQ: // deffer
            uber_deffer(C, true, "model", "base", false, nullptr, true);
            C.r_Stencil(TRUE, gvk::CMP_ALWAYS, 0xff, 0x7f, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
            C.r_StencilRef(0x01);
            C.r_End();
            break;
        case SE_R2_NORMAL_LQ: // deffer
            uber_deffer(C, false, "model", "base", false, nullptr, true);
            C.r_Stencil(TRUE, gvk::CMP_ALWAYS, 0xff, 0x7f, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
            C.r_StencilRef(0x01);
            C.r_End();
            break;
        case SE_R2_SHADOW: // smap
            // if (RImplementation.o.HW_smap)	C.r_Pass	("shadow_direct_model","dumb",	FALSE,TRUE,TRUE,FALSE);
            // else							C.r_Pass	("shadow_direct_model","shadow_direct_base",FALSE);
            C.r_Pass("shadow_direct_model", "dumb", FALSE, TRUE, TRUE, FALSE);
            // C.r_Sampler		("s_base",C.L_textures[0]);
            C.r_dx11Texture("s_base", C.L_textures[0]);
            C.r_dx11Sampler("smp_base");
            C.r_dx11Sampler("smp_linear");
            C.r_ColorWriteEnable(false, false, false, false);
            C.r_End();
            break;
        }
    }
}
} // namespace xray::render::RENDER_NAMESPACE

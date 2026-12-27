#include "stdafx.h"
#pragma hdrstop

#include "Blender_Particle.h"

#define oBlendCount 6

namespace xray::render
{
CBlender_Particle::CBlender_Particle()
{
    description.CLS = B_PARTICLE;
    description.version = 0;
    oBlend.Count = oBlendCount;
    oBlend.IDselected = 0;
    oAREF.value = 32;
    oAREF.min = 0;
    oAREF.max = 255;
    oClamp.value = TRUE;
}

void CBlender_Particle::Save(IWriter& fs)
{
    IBlender::Save(fs);

    // Blend mode
    xrP_TOKEN::Item I;
    xrPWRITE_PROP(fs, "Blending", xrPID_TOKEN, oBlend);
    I.ID = 0;
    xr_strcpy(I.str, "SET");
    fs.w(&I, sizeof(I));
    I.ID = 1;
    xr_strcpy(I.str, "BLEND");
    fs.w(&I, sizeof(I));
    I.ID = 2;
    xr_strcpy(I.str, "ADD");
    fs.w(&I, sizeof(I));
    I.ID = 3;
    xr_strcpy(I.str, "MUL");
    fs.w(&I, sizeof(I));
    I.ID = 4;
    xr_strcpy(I.str, "MUL_2X");
    fs.w(&I, sizeof(I));
    I.ID = 5;
    xr_strcpy(I.str, "ALPHA-ADD");
    fs.w(&I, sizeof(I));

    // Params
    xrPWRITE_PROP(fs, "Texture clamp", xrPID_BOOL, oClamp);
    xrPWRITE_PROP(fs, "Alpha ref", xrPID_INTEGER, oAREF);
}

void CBlender_Particle::Load(IReader& fs, u16 version)
{
    IBlender::Load(fs, version);

    xrPREAD_PROP(fs, xrPID_TOKEN, oBlend);
    oBlend.Count = oBlendCount;
    xrPREAD_PROP(fs, xrPID_BOOL, oClamp);
    xrPREAD_PROP(fs, xrPID_INTEGER, oAREF);
}

LPCSTR CBlender_Particle::getComment()
{
    return "particles";
}

void CBlender_Particle::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    switch (C.iElement)
    {
    case SE_R2_NORMAL_HQ: // deffer
    case SE_R2_NORMAL_LQ: // deffer
        // The pixel shader follows the blend: the fog in-scatters differently into each, and only the blended
        // particles are lit (particle.vs, da_particle_light.h); the rest take the unlit vertex shader.
        switch (oBlend.IDselected)
        {
        case 0:
            C.r_Pass("deffer_particle", "deffer_particle", FALSE, TRUE, TRUE, FALSE, gvk::LEGACY_BLEND_ONE, gvk::LEGACY_BLEND_ZERO, FALSE,
                200);
            break; // SET
        case 1:
            C.r_Pass(
                "particle", "particle", FALSE, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_SRCALPHA, gvk::LEGACY_BLEND_INVSRCALPHA, TRUE, 0);
            break; // BLEND
        case 2:
            C.r_Pass("particle_unlit", "particle_add", FALSE, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_ONE, gvk::LEGACY_BLEND_ONE, TRUE, 0);
            break; // ADD
        case 3:
            C.r_Pass("particle_unlit", "particle_mul", FALSE, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_DESTCOLOR, gvk::LEGACY_BLEND_ZERO, TRUE, 0);
            break; // MUL
        case 4:
            C.r_Pass("particle_unlit", "particle_mul2", FALSE, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_DESTCOLOR, gvk::LEGACY_BLEND_SRCCOLOR, TRUE, 0);
            break; // MUL_2X
        case 5:
            C.r_Pass("particle_unlit", "particle_add", FALSE, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_SRCALPHA, gvk::LEGACY_BLEND_ONE, TRUE, 0);
            break; // ALPHA-ADD
        };
        {
            C.r_dx11Texture("s_base", C.L_textures[0]);
            u32 hSampler = C.r_dx11Sampler("smp_base");
            if (oClamp.value && (hSampler != (u32)-1))
                C.i_Address(hSampler, gvk::TADDRESS_CLAMP);
            //	Igor: soft particles
            C.r_dx11Texture("s_position", "$user$position");
            C.r_dx11Sampler("smp_nofilter");
            // The lit particles' vertex shader (shaders/r3/da_particle_light.h): the sun's visibility, the exposure.
            C.r_dx11Texture("s_froxel_cur", "$user$da_froxel_cur");
            C.r_dx11Texture("s_da_smoke", "$user$da_smoke");
            C.r_dx11Texture("s_tonemap", r2_RT_luminance_cur);
            C.r_dx11Texture("env_s0", r2_T_envs0);
            C.r_dx11Texture("env_s1", r2_T_envs1);
            C.r_dx11Texture("s_da_lights", "$user$da_lights");
            C.r_dx11Texture("s_da_light_grid", "$user$da_light_grid");
            C.r_dx11Sampler("smp_rtlinear");
        }
        C.r_End();
        break;
    case SE_R2_SHADOW: // smap
                       // HARD or SOFT: shadow-map
        switch (oBlend.IDselected)
        {
        case 0:
            C.r_Pass("particle_unlit", "particle", FALSE, TRUE, TRUE, FALSE, gvk::LEGACY_BLEND_ONE, gvk::LEGACY_BLEND_ZERO, TRUE, 200);
            break; // SET
        case 1:
            C.r_Pass("particle-clip", "particle_s-blend", FALSE, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_DESTCOLOR, gvk::LEGACY_BLEND_ZERO,
                TRUE, 0);
            break; // BLEND
        case 2:
            C.r_Pass("particle-clip", "particle_s-add", FALSE, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_DESTCOLOR, gvk::LEGACY_BLEND_ZERO,
                TRUE, 0);
            break; // ADD
        case 3:
            C.r_Pass("particle-clip", "particle_s-mul", FALSE, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_DESTCOLOR, gvk::LEGACY_BLEND_ZERO,
                TRUE, 0);
            break; // MUL
        case 4:
            C.r_Pass("particle-clip", "particle_s-mul", FALSE, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_DESTCOLOR, gvk::LEGACY_BLEND_ZERO,
                TRUE, 0);
            break; // MUL_2X
        case 5:
            C.r_Pass("particle-clip", "particle_s-aadd", FALSE, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_DESTCOLOR, gvk::LEGACY_BLEND_ZERO,
                TRUE, 0);
            break; // ALPHA-ADD
        };
        {
            C.r_dx11Texture("s_base", C.L_textures[0]);
            u32 hSampler = C.r_dx11Sampler("smp_base");
            if (oClamp.value && (hSampler != (u32)-1))
                C.i_Address(hSampler, gvk::TADDRESS_CLAMP);
            //	Igor: soft particles
            C.r_dx11Texture("s_position", "$user$position");
            C.r_dx11Sampler("smp_nofilter");
        }
        C.r_End();
        break;
    case 4: // deffer-EMAP
        break;
    };
}
} // namespace xray::render

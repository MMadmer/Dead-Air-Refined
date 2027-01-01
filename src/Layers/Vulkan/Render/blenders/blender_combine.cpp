#include "stdafx.h"
#pragma hdrstop

#include "blender_combine.h"
#include "blender_da_local_exposure.h"
#include "blender_da_ssr.h"

namespace xray::render
{
void CBlender_fxaa::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    C.r_Pass("fxaa_main", "fxaa_main", FALSE, FALSE, FALSE);
    C.r_Texture("s_base0", r2_RT_generic0);
    C.r_SamplerState("smp_rtlinear");
    C.r_End();
}

void CBlender_sunshafts::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    switch (C.iElement)
    {
    case 0:
        C.r_Pass("stub_notransform_aa_aa", "SunShaftsMask", FALSE, FALSE, FALSE);
        C.r_Texture("sPosition", r2_RT_P);
        C.r_Texture("sScene", r2_RT_generic0);
        C.r_SamplerState("smp_nofilter");
        C.r_SamplerState("smp_rtlinear");
        C.r_End();
        break;
    case 1:
        C.r_Pass("stub_notransform_aa_aa", "SunShaftsMaskBlur", FALSE, FALSE, FALSE);
        C.r_Texture("sMask", r2_RT_SunShaftsMask);
        C.r_SamplerState("smp_rtlinear");
        C.r_End();
        break;
    case 2:
        C.r_Pass("stub_notransform_aa_aa", "SunShaftsGeneration", FALSE, FALSE, FALSE);
        C.r_Texture("sMaskBlur", r2_RT_SunShaftsMaskSmoothed);
        C.r_SamplerState("smp_rtlinear");
        C.r_End();
        break;
    case 3:
        C.r_Pass("stub_notransform_aa_aa", "SunShaftsGeneration", FALSE, FALSE, FALSE);
        C.r_Texture("sMaskBlur", r2_RT_SunShaftsPass0);
        C.r_SamplerState("smp_rtlinear");
        C.r_End();
        break;
    case 4:
        C.r_Pass("stub_notransform_aa_aa", "SunShaftsDisplay", FALSE, FALSE, FALSE);
        C.r_Texture("sScene", r2_RT_generic0);
        C.r_Texture("sSunShafts", r2_RT_SunShaftsMaskSmoothed);
        C.r_SamplerState("smp_nofilter");
        C.r_SamplerState("smp_rtlinear");
        C.r_End();
        break;
    }
}

namespace
{
// configs\engine\surface_textures.ltx.
struct TexturesOfEyes
{
    shared_str dirt, drops, drops_run, streaks, under_water;

    void Read(const Tuning::Section& in)
    {
        in(dirt, "dirt");
        in(drops, "drops");
        in(drops_run, "drops_run");
        in(streaks, "streaks");
        in(under_water, "under_water");
    }
};
const Tuning::Table<TexturesOfEyes> g_textures_of_eyes{"engine_surface_textures_eyes"};

// What the final pass over the frame in image reads: one set with and without the edge filter and the distortion mask
// (elements 1-4).
void end_display_pass(CBlender_Compile& C, pcstr image, pcstr displayed, pcstr distort)
{
    C.r_Texture("s_position", r2_RT_P);
    C.r_Texture("s_image", C.states_light() ? image : displayed);
    C.r_Texture("s_bloom", r2_RT_bloom1);
    C.r_Texture("s_da_bloom", "$user$da_bloom0");
    C.r_Texture("s_da_lexp", da_lexp_rt);
    C.r_Texture("s_da_lexp_mean", da_lexp_mean_rt);
    C.r_Texture("s_tonemap", r2_RT_luminance_cur);
    C.r_Texture("s_da_mblur_tiles", r2_RT_da_mblur_near);
    C.r_Texture("s_da_mblur_vz", r2_RT_da_mblur_vz);
    C.r_Texture("s_distort", distort);
    C.r_Texture("s_dirt", g_textures_of_eyes->dirt);
    C.r_Texture("s_raindrops", g_textures_of_eyes->drops);
    C.r_Texture("s_rainscroll", g_textures_of_eyes->drops_run);
    C.r_Texture("s_rainstreak", g_textures_of_eyes->streaks);
    // The medium pass puts the sun's caustic on the bed while the eye is under water: the
    // field for the depth under the surface, the ripple pair and the surface's own detail
    // map for the lens (da_water_under.h). Silent no-ops for a shader without them.
    C.r_Texture("s_water_field", r2_RT_water_field);
    C.r_Texture("s_water_ripple", r2_RT_water_ripple "0");
    // The water standing on the visor.
    C.r_Texture("s_visor", r2_RT_visor_drops "0");
    C.r_Texture("s_water_nmap", g_textures_of_eyes->under_water);
    C.r_Texture("s_blue_noise", r2_blue_noise);
    C.r_SamplerState("smp_linear");
    C.r_SamplerState("smp_nofilter");
    C.r_SamplerState("smp_rtlinear");
    C.r_End();
}
} // namespace

CBlender_combine::CBlender_combine() { description.CLS = 0; }
CBlender_combine::CBlender_combine(pcstr image, pcstr displayed) : m_image(image), m_displayed(displayed) { description.CLS = 0; }
CBlender_combine::~CBlender_combine() {}
void CBlender_combine::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    switch (C.iElement)
    {
    case 0: // combine
        C.r_Pass("combine_1", "combine_1_nomsaa", FALSE, FALSE, FALSE, TRUE, gvk::LEGACY_BLEND_INVSRCALPHA,
            gvk::LEGACY_BLEND_SRCALPHA); //. MRT-blend?
        // The scene's alpha is the share of the sky in the pixel (da_scene_measured).
        C.RS.SetRS(gvk::RS_SRCBLENDALPHA, gvk::LEGACY_BLEND_ZERO);
        C.r_Stencil(TRUE, gvk::CMP_LESSEQUAL, 0xff, 0x00); // stencil should be >= 1
        C.r_StencilRef(0x01);

        C.r_Texture("s_position", r2_RT_P);
        C.r_Texture("s_diffuse", r2_RT_albedo);
        C.r_Texture("s_accumulator", r2_RT_accum);
        C.r_Texture("s_depth", r2_RT_depth);
        C.r_Texture("s_tonemap", r2_RT_luminance_cur);
        C.r_Texture("s_material", r2_material);
        C.r_Texture("env_s0", r2_T_envs0);
        C.r_Texture("env_s1", r2_T_envs1);
        C.r_Texture("sky_s0", r2_T_sky0);
        C.r_Texture("sky_s1", r2_T_sky1);
        C.r_Texture("s_occ", r2_RT_ssao_temp);
        C.r_Texture("s_rt_gloss", r2_RT_rt_gloss);
        C.r_Texture("s_rt_gi", r2_RT_rt_gi);
        C.r_Texture("s_ssr", da_ssr_rt);
        C.r_Texture("s_marks", r2_RT_marks);

        jitter(C);

        C.r_SamplerState("smp_nofilter");
        C.r_SamplerState("smp_material");
        C.r_SamplerState("smp_rtlinear");
        C.r_End();
        break;
    case 1: // edge filter
        C.r_Pass("stub_notransform_aa_AA", "combine_2_AA", FALSE, FALSE, FALSE);
        end_display_pass(C, m_image, m_displayed, r2_RT_generic1);
        break;
    case 2:
        C.r_Pass("stub_notransform_aa_AA", "combine_2_NAA", FALSE, FALSE, FALSE);
        end_display_pass(C, m_image, m_displayed, r2_RT_generic1);
        break;
    case 3: // edge filter, distortion
        C.r_Pass("stub_notransform_aa_AA", "combine_2_AA_D", FALSE, FALSE, FALSE);
        end_display_pass(C, m_image, m_displayed, r2_RT_generic1);
        break;
    case 4: // distortion
        C.r_Pass("stub_notransform_aa_AA", "combine_2_NAA_D", FALSE, FALSE, FALSE);
        end_display_pass(C, m_image, m_displayed, r2_RT_generic1);
        break;
    }
}
} // namespace xray::render

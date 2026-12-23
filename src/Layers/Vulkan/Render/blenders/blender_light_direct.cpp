#include "stdafx.h"
#pragma hdrstop

#include "blender_light_direct.h"

namespace xray::render
{
CBlender_accum_direct::CBlender_accum_direct() { description.CLS = 0; }
CBlender_accum_direct::~CBlender_accum_direct() {}
void CBlender_accum_direct::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    constexpr BOOL blend = FALSE;
    constexpr gvk::LegacyBlend dest = gvk::LEGACY_BLEND_ZERO;

    switch (C.iElement)
    {
    case SE_SUN_NEAR: // near pass - enable Z-test to perform depth-clipping
    case SE_SUN_MIDDLE: // middle pass - enable Z-test to perform depth-clipping
        C.r_Pass("accum_sun", "accum_sun_near_nomsaa_nominmax",
            false, TRUE, FALSE, blend, gvk::LEGACY_BLEND_ONE, dest);

        C.r_CullMode(gvk::LEGACY_CULL_NONE);
        C.PassSET_ZB(TRUE, FALSE, TRUE); // force inverted Z-Buffer

        C.r_dx11Texture("s_position", r2_RT_P);
        C.r_dx11Texture("s_normal", r2_RT_N);
        C.r_dx11Texture("s_diffuse", r2_RT_albedo); // the gloss (lmodel.h)
        C.r_dx11Texture("s_depth_copy", r2_RT_depth_copy);
        C.r_dx11Texture("s_material", r2_material);
        C.r_dx11Texture("s_accumulator", r2_RT_accum);
        C.r_dx11Texture("s_lmap", r2_RT_cloud_map);
        C.r_dx11Texture("s_smap", r2_RT_smap_depth);
        // Ray traced sun shadow (raytracing.md 3.5); a name without a surface where RT is off.
        C.r_dx11Texture("s_rt_sun", r2_RT_rt_sun);

        C.r_dx11Sampler("smp_nofilter");
        C.r_dx11Sampler("smp_material");
        C.r_dx11Sampler("smp_linear");
        jitter(C);
        C.r_dx11Sampler("smp_smap");

        C.r_End();
        break;
    case SE_SUN_FAR: // far pass, only stencil clipping performed
        C.r_Pass("accum_sun", "accum_sun_far_nomsaa",
            false, TRUE, FALSE, blend, gvk::LEGACY_BLEND_ONE, dest);

        C.r_CullMode(gvk::LEGACY_CULL_NONE);

        C.r_dx11Texture("s_position", r2_RT_P);
        C.r_dx11Texture("s_normal", r2_RT_N);
        C.r_dx11Texture("s_diffuse", r2_RT_albedo); // the gloss (lmodel.h)
        C.r_dx11Texture("s_depth_copy", r2_RT_depth_copy);
        C.r_dx11Texture("s_material", r2_material);
        C.r_dx11Texture("s_accumulator", r2_RT_accum);
        C.r_dx11Texture("s_lmap", r2_RT_cloud_map);
        C.r_dx11Texture("s_smap", r2_RT_smap_depth);
        // Ray traced sun shadow (raytracing.md 3.5); a name without a surface where RT is off.
        C.r_dx11Texture("s_rt_sun", r2_RT_rt_sun);

        C.r_dx11Sampler("smp_nofilter");
        C.r_dx11Sampler("smp_material");
        C.r_dx11Sampler("smp_linear");
        jitter(C);
        {
            u32 s = C.r_dx11Sampler("smp_smap");
            C.i_Address(s, gvk::TADDRESS_BORDER);
            C.i_BorderColor(s, gvk::COLOR_ARGB(255, 255, 255, 255));
        }

        C.r_End();
        break;
    }
}

void CBlender_accum_direct_msaa::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    if (Name)
        RImplementation.m_MSAASample = atoi(Definition);
    else
        RImplementation.m_MSAASample = -1;

    constexpr BOOL blend = FALSE;
    constexpr gvk::LegacyBlend dest = gvk::LEGACY_BLEND_ZERO;

    switch (C.iElement)
    {
    case SE_SUN_NEAR: // near pass - enable Z-test to perform depth-clipping
    case SE_SUN_MIDDLE: // middle pass - enable Z-test to perform depth-clipping
        C.r_Pass("accum_sun", "accum_sun_near_msaa_nominmax",
            false, TRUE, FALSE, blend, gvk::LEGACY_BLEND_ONE, dest);

        C.r_CullMode(gvk::LEGACY_CULL_NONE);
        C.PassSET_ZB(TRUE, FALSE, TRUE); // force inverted Z-Buffer

        C.r_dx11Texture("s_position", r2_RT_P);
        C.r_dx11Texture("s_normal", r2_RT_N);
        C.r_dx11Texture("s_diffuse", r2_RT_albedo); // the gloss (lmodel.h)
        C.r_dx11Texture("s_material", r2_material);
        C.r_dx11Texture("s_accumulator", r2_RT_accum);
        C.r_dx11Texture("s_lmap", r2_RT_cloud_map);
        C.r_dx11Texture("s_smap", r2_RT_smap_depth);

        C.r_dx11Sampler("smp_nofilter");
        C.r_dx11Sampler("smp_material");
        C.r_dx11Sampler("smp_linear");
        jitter(C);
        C.r_dx11Sampler("smp_smap");

        C.r_End();
        break;
    case SE_SUN_FAR: // far pass, only stencil clipping performed
        C.r_Pass("accum_sun", "accum_sun_far_msaa",
            false, TRUE, FALSE, blend, gvk::LEGACY_BLEND_ONE, dest);

        C.r_CullMode(gvk::LEGACY_CULL_NONE);

        C.r_dx11Texture("s_position", r2_RT_P);
        C.r_dx11Texture("s_normal", r2_RT_N);
        C.r_dx11Texture("s_diffuse", r2_RT_albedo); // the gloss (lmodel.h)
        C.r_dx11Texture("s_material", r2_material);
        C.r_dx11Texture("s_accumulator", r2_RT_accum);
        C.r_dx11Texture("s_lmap", r2_RT_cloud_map);
        C.r_dx11Texture("s_smap", r2_RT_smap_depth);

        C.r_dx11Sampler("smp_nofilter");
        C.r_dx11Sampler("smp_material");
        C.r_dx11Sampler("smp_linear");
        jitter(C);
        {
            u32 s = C.r_dx11Sampler("smp_smap");
            C.i_Address(s, gvk::TADDRESS_BORDER);
            C.i_BorderColor(s, gvk::COLOR_ARGB(255, 255, 255, 255));
        }

        C.r_End();
        break;
    }
    RImplementation.m_MSAASample = -1;
}
} // namespace xray::render

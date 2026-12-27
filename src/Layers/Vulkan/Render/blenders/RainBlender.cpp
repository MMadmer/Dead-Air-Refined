#include "stdafx.h"
#include "./RainBlender.h"

namespace xray::render
{
void CBlender_rain::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    RImplementation.m_SMAPSize = RImplementation.o.rain_smapsize;

    switch (C.iElement)
    {
    case 0: // Patch normals
        C.r_Pass("stub_notransform_2uv", "rain_patch_normal_nomsaa", false, TRUE, FALSE, FALSE);
        C.PassSET_ZB(TRUE, FALSE, TRUE); // force inverted Z-Buffer

        C.r_dx11Texture("s_position", r2_RT_P);
        C.r_dx11Texture("s_material", r2_material);
        // C.r_dx11Texture		("s_accumulator",	r2_RT_accum);
        C.r_dx11Texture("s_lmap", r2_sunmask);
        C.r_dx11Texture("s_smap", r2_RT_smap_rain);

        C.r_dx11Texture("s_diffuse", r2_RT_albedo);

        C.r_dx11Sampler("smp_nofilter");
        C.r_dx11Sampler("smp_material");
        C.r_dx11Sampler("smp_linear");
        C.r_dx11Sampler("smp_base");
        jitter(C);
        C.r_dx11Sampler("smp_smap");

        //		C.r_dx11Texture		("s_water",	"water\\water_water");

        C.r_dx11Texture("s_water", "water\\water_SBumpVolume");
        // C.r_dx11Texture		("s_waterFall",	"water\\water_normal");
        C.r_dx11Texture("s_waterFall", "water\\water_flowing_nmap");
        // The puddle mask the terrain G-buffer draws (da_puddles.h), for the standing water on the
        // ground: its fill map and the ripple field, bound under the names that pass uses.
        C.r_dx11Texture("s_puddle_fill", r2_RT_puddle_fill);
        C.r_dx11Texture("s_da_prints", "$user$da_prints");
        C.r_dx11Texture("s_water_ripple", r2_RT_water_ripple "0");
        C.r_dx11Texture("s_water_field", r2_RT_water_field);
        C.r_dx11Sampler("smp_rtlinear");

        C.r_End();

        break;

    case 1: // Apply normals and gloss
        C.r_Pass("stub_notransform_2uv", "rain_apply_normal_gloss_nomsaa", false, TRUE, FALSE, FALSE);
        C.PassSET_ZB(TRUE, FALSE, TRUE); // force inverted Z-Buffer

        C.r_dx11Texture("s_position", r2_RT_P);
        C.r_dx11Texture("s_material", r2_material);
        // C.r_dx11Texture		("s_accumulator",	r2_RT_accum);
        C.r_dx11Texture("s_lmap", r2_sunmask);
        C.r_dx11Texture("s_smap", r2_RT_smap_rain);

        C.r_dx11Sampler("smp_nofilter");
        C.r_dx11Sampler("smp_material");
        C.r_dx11Sampler("smp_linear");
        jitter(C);
        C.r_dx11Sampler("smp_smap");

        //		C.r_dx11Texture		("s_water",	"water\\water_water");

        // C.r_dx11Texture		("s_water",	"water\\water_studen");
        C.r_dx11Texture("s_patched_normal", r2_RT_accum);

        // The normal lies in R and G.
        C.r_ColorWriteEnable(true, true, false, false);

        C.RS.SetRS(gvk::RS_COLORWRITEENABLE1, gvk::COLOR_WRITE_ENABLE_ALL);
        C.RS.SetRS(XRDX11RS_INDEPENDENTBLEND, TRUE);
        C.RS.SetRS(XRDX11RS_ALPHABLENDENABLE1, TRUE);
        C.RS.SetRS(XRDX11RS_SRCBLEND1, gvk::LEGACY_BLEND_ZERO);
        C.RS.SetRS(XRDX11RS_DESTBLEND1, gvk::LEGACY_BLEND_SRCCOLOR);
        C.RS.SetRS(XRDX11RS_SRCBLENDALPHA1, gvk::LEGACY_BLEND_ONE);
        C.RS.SetRS(XRDX11RS_DESTBLENDALPHA1, gvk::LEGACY_BLEND_ONE);

        C.r_End();

        break;
    }

    RImplementation.m_SMAPSize = RImplementation.o.smapsize;
}
} // namespace xray::render

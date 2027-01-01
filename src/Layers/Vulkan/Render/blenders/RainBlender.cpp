#include "stdafx.h"
#include "./RainBlender.h"

namespace xray::render
{
namespace
{
// configs\engine\surface_textures.ltx.
struct TexturesOfRain
{
    shared_str ripples, runs;

    void Read(const Tuning::Section& in)
    {
        in(ripples, "ripples");
        in(runs, "runs");
    }
};
const Tuning::Table<TexturesOfRain> g_textures_of_rain{"engine_surface_textures_rain"};
} // namespace

void CBlender_rain::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    RImplementation.m_SMAPSize = RImplementation.o.rain_smapsize;

    switch (C.iElement)
    {
    case 0: // Patch normals
        C.r_Pass("stub_notransform_2uv", "rain_patch_normal_nomsaa", false, TRUE, FALSE, FALSE);
        C.PassSET_ZB(TRUE, FALSE, TRUE); // force inverted Z-Buffer

        C.r_Texture("s_position", r2_RT_P);
        C.r_Texture("s_material", r2_material);
        // C.r_Texture		("s_accumulator",	r2_RT_accum);
        C.r_Texture("s_lmap", r2_sunmask);
        C.r_Texture("s_smap", r2_RT_smap_rain);

        C.r_Texture("s_diffuse", r2_RT_albedo);

        C.r_SamplerState("smp_nofilter");
        C.r_SamplerState("smp_material");
        C.r_SamplerState("smp_linear");
        C.r_SamplerState("smp_base");
        jitter(C);
        C.r_SamplerState("smp_smap");

        //		C.r_Texture		("s_water",	"water\\water_water");

        C.r_Texture("s_water", g_textures_of_rain->ripples);
        // C.r_Texture		("s_waterFall",	"water\\water_normal");
        C.r_Texture("s_waterFall", g_textures_of_rain->runs);
        // The puddle mask the terrain G-buffer draws (da_puddles.h), for the standing water on the
        // ground: its fill map and the ripple field, bound under the names that pass uses.
        C.r_Texture("s_puddle_fill", r2_RT_puddle_fill);
        C.r_Texture("s_da_prints", "$user$da_prints");
        C.r_Texture("s_water_ripple", r2_RT_water_ripple "0");
        C.r_Texture("s_water_field", r2_RT_water_field);
        C.r_SamplerState("smp_rtlinear");

        C.r_End();

        break;

    case 1: // Apply normals and gloss
        C.r_Pass("stub_notransform_2uv", "rain_apply_normal_gloss_nomsaa", false, TRUE, FALSE, FALSE);
        C.PassSET_ZB(TRUE, FALSE, TRUE); // force inverted Z-Buffer

        C.r_Texture("s_position", r2_RT_P);
        C.r_Texture("s_material", r2_material);
        // C.r_Texture		("s_accumulator",	r2_RT_accum);
        C.r_Texture("s_lmap", r2_sunmask);
        C.r_Texture("s_smap", r2_RT_smap_rain);

        C.r_SamplerState("smp_nofilter");
        C.r_SamplerState("smp_material");
        C.r_SamplerState("smp_linear");
        jitter(C);
        C.r_SamplerState("smp_smap");

        //		C.r_Texture		("s_water",	"water\\water_water");

        // C.r_Texture		("s_water",	"water\\water_studen");
        C.r_Texture("s_patched_normal", r2_RT_accum);

        // The normal lies in R and G.
        C.r_ColorWriteEnable(true, true, false, false);

        C.RS.SetRS(gvk::RS_COLORWRITEENABLE1, gvk::COLOR_WRITE_ENABLE_ALL);
        C.RS.SetRS(XRRS_INDEPENDENTBLEND, TRUE);
        C.RS.SetRS(XRRS_ALPHABLENDENABLE1, TRUE);
        C.RS.SetRS(XRRS_SRCBLEND1, gvk::LEGACY_BLEND_ZERO);
        C.RS.SetRS(XRRS_DESTBLEND1, gvk::LEGACY_BLEND_SRCCOLOR);
        C.RS.SetRS(XRRS_SRCBLENDALPHA1, gvk::LEGACY_BLEND_ONE);
        C.RS.SetRS(XRRS_DESTBLENDALPHA1, gvk::LEGACY_BLEND_ONE);

        C.r_End();

        break;
    }

    RImplementation.m_SMAPSize = RImplementation.o.smapsize;
}
} // namespace xray::render

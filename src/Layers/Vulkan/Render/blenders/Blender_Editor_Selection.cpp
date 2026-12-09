#include "stdafx.h"
#pragma hdrstop

#include "Blender_Editor_Selection.h"

namespace xray::render::RENDER_NAMESPACE
{
CBlender_Editor_Selection::CBlender_Editor_Selection()
{
    description.CLS = B_EDITOR_SEL;
    xr_strcpy(oT_Factor, "$null");
}

LPCSTR CBlender_Editor_Selection::getComment()
{
    return "EDITOR: selection";
}

BOOL CBlender_Editor_Selection::canBeLMAPped()
{
    return FALSE;
}

void CBlender_Editor_Selection::Save(IWriter& fs)
{
    IBlender::Save(fs);

    xrPWRITE_PROP(fs, "TFactor", xrPID_CONSTANT, oT_Factor);
}

void CBlender_Editor_Selection::Load(IReader& fs, u16 version)
{
    IBlender::Load(fs, version);

    xrPREAD_PROP(fs, xrPID_CONSTANT, oT_Factor);
}

void CBlender_Editor_Selection::CompileForEditor(CBlender_Compile& C)
{
    C.PassBegin();
    {
        C.PassSET_ZB(true, false);
        C.PassSET_Blend(true, gvk::LEGACY_BLEND_SRCALPHA, gvk::LEGACY_BLEND_INVSRCALPHA, false, 0);

        // Stage0 - Base texture
        C.StageBegin();
        C.StageSET_Address(gvk::TADDRESS_CLAMP);
        C.StageSET_Color(gvk::TA_TFACTOR, gvk::TOP_MODULATE, gvk::TA_DIFFUSE);
        C.StageSET_Alpha(gvk::TA_TFACTOR, gvk::TOP_MODULATE, gvk::TA_DIFFUSE);
        C.Stage_Texture(oT_Name);
        C.Stage_Matrix(oT_xform, 0);
        C.Stage_Constant("$null");
        C.StageEnd();
    }
    C.PassEnd();
}

void CBlender_Editor_Selection::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    if (!ps_r1_flags.is_any(R1FLAG_FFP_LIGHTMAPS | R1FLAG_DLIGHTS))
    {
        CompileForEditor(C);
        return;
    }

    C.PassBegin();
    {
        C.PassSET_Shaders("editor", "simple_color");

        C.PassSET_LightFog(false, true);
        C.PassSET_ZB(true, false);
        C.PassSET_ablend_mode(true, gvk::LEGACY_BLEND_SRCALPHA, gvk::LEGACY_BLEND_INVSRCALPHA);
    }
    C.PassEnd();
}
} // namespace xray::render::RENDER_NAMESPACE

#include "stdafx.h"
#pragma hdrstop

#include "Layers/Vulkan/Render/ResourceManager.h"
#include "Layers/Vulkan/Render/Blender_Recorder.h"
#include "Layers/Vulkan/Render/Blender.h"
#include "Layers/Vulkan/Render/tss.h"
#include "Layers/Vulkan/Deferred/da_dxc.h"

#include <mutex>

namespace xray::render::RENDER_NAMESPACE
{
void fix_texture_name(pstr fn);

void CBlender_Compile::r_Stencil(BOOL Enable, u32 Func, u32 Mask, u32 WriteMask, u32 Fail, u32 Pass, u32 ZFail)
{
    RS.SetRS(gvk::RS_STENCILENABLE, BC(Enable));
    if (!Enable)
        return;
    RS.SetRS(gvk::RS_STENCILFUNC, Func);
    RS.SetRS(gvk::RS_STENCILMASK, Mask);
    RS.SetRS(gvk::RS_STENCILWRITEMASK, WriteMask);
    RS.SetRS(gvk::RS_STENCILFAIL, Fail);
    RS.SetRS(gvk::RS_STENCILPASS, Pass);
    RS.SetRS(gvk::RS_STENCILZFAIL, ZFail);
    //	Since we never really support different options for
    //	CW/CCW stencil use it to mimic DX9 behaviour for
    //	single-sided stencil
    RS.SetRS(gvk::RS_CCW_STENCILFUNC, Func);
    RS.SetRS(gvk::RS_CCW_STENCILFAIL, Fail);
    RS.SetRS(gvk::RS_CCW_STENCILPASS, Pass);
    RS.SetRS(gvk::RS_CCW_STENCILZFAIL, ZFail);
}

void CBlender_Compile::r_StencilRef(u32 Ref) { RS.SetRS(gvk::RS_STENCILREF, Ref); }
void CBlender_Compile::r_CullMode(gvk::LegacyCull Mode) { RS.SetRS(gvk::RS_CULLMODE, (u32)Mode); }
void CBlender_Compile::r_dx11Texture(LPCSTR ResourceName, LPCSTR texture, bool recursive /*= false*/)
{
    if (ctable.dx9compatibility && !recursive)
    {
        const u32 stage = r_Sampler(ResourceName, texture);
        if (stage != u16(-1))
            return;
    }

    VERIFY(ResourceName);
    if (!texture)
        return;
    //
    string256 TexName;
    xr_strcpy(TexName, texture);
    fix_texture_name(TexName);

    // Find index
    ref_constant C = ctable.get(ResourceName, ctable.dx9compatibility ? RC_dx11texture : u16(-1));
    // VERIFY(C);
    if (!C)
        return;

    R_ASSERT(C->type == RC_dx11texture);
    const ref_texture tex(RImplementation.Resources->_CreateTexture(TexName));

    // The merged table keeps one slot per name, the last merged stage's, so a texture that several stages
    // of the pass read (a vertex and a pixel shader both sampling a field) is bound at each stage's own slot.
    u32 bound = 0;
    const auto bind_at = [&](const auto& stage) {
        if (!stage)
            return;
        const R_constant_table& table = stage->constants;
        const ref_constant S = table.get(ResourceName, table.dx9compatibility ? RC_dx11texture : u16(-1));
        if (S && S->type == RC_dx11texture)
        {
            passTextures.emplace_back(S->samp.index, tex);
            ++bound;
        }
    };
    bind_at(dest.ps);
    bind_at(dest.vs);
    bind_at(dest.gs);
    bind_at(dest.hs);
    bind_at(dest.ds);
    bind_at(dest.cs);
    if (!bound)
        passTextures.emplace_back(C->samp.index, tex);
}

void CBlender_Compile::i_dx11FilterAnizo(u32 s, BOOL value)
{
    VERIFY(s != u32(-1));
    RS.SetSAMP(s, XRDX11SAMP_ANISOTROPICFILTER, value);
}

u32 CBlender_Compile::r_dx11Sampler(LPCSTR ResourceName)
{
    // TODO: DX11: Check if we can use dwStage
    u32 stage = i_Sampler(ResourceName);

    if (stage == u32(-1))
        return u32(-1);

    //	init defaults here:

    //	Use gvk::TADDRESS_CLAMP,	gvk::TEXF_POINT,			gvk::TEXF_NONE,	gvk::TEXF_POINT
    if (0 == xr_strcmp(ResourceName, "smp_nofilter"))
    {
        i_Address(stage, gvk::TADDRESS_CLAMP);
        i_Filter(stage, gvk::TEXF_POINT, gvk::TEXF_NONE, gvk::TEXF_POINT);
    }

    //	Use gvk::TADDRESS_CLAMP,	gvk::TEXF_LINEAR,			gvk::TEXF_NONE,	gvk::TEXF_LINEAR
    else if (0 == xr_strcmp(ResourceName, "smp_rtlinear"))
    {
        i_Address(stage, gvk::TADDRESS_CLAMP);
        i_Filter(stage, gvk::TEXF_LINEAR, gvk::TEXF_NONE, gvk::TEXF_LINEAR);
    }

    //	Use	gvk::TADDRESS_WRAP,	gvk::TEXF_LINEAR,			gvk::TEXF_LINEAR,	gvk::TEXF_LINEAR
    else if (0 == xr_strcmp(ResourceName, "smp_linear"))
    {
        i_Address(stage, gvk::TADDRESS_WRAP);
        i_Filter(stage, gvk::TEXF_LINEAR, gvk::TEXF_LINEAR, gvk::TEXF_LINEAR);
    }

    //	Use gvk::TADDRESS_WRAP,	gvk::TEXF_ANISOTROPIC, 	gvk::TEXF_LINEAR,	gvk::TEXF_ANISOTROPIC
    else if (0 == xr_strcmp(ResourceName, "smp_base"))
    {
        i_Address(stage, gvk::TADDRESS_WRAP);
        i_dx11FilterAnizo(stage, TRUE);
        // i_Filter(stage, gvk::TEXF_LINEAR, gvk::TEXF_LINEAR, gvk::TEXF_LINEAR);
    }

    //	Use gvk::TADDRESS_CLAMP,	gvk::TEXF_LINEAR,			gvk::TEXF_NONE,	gvk::TEXF_LINEAR
    else if (0 == xr_strcmp(ResourceName, "smp_material"))
    {
        i_Address(stage, gvk::TADDRESS_CLAMP);
        i_Filter(stage, gvk::TEXF_LINEAR, gvk::TEXF_NONE, gvk::TEXF_LINEAR);
        RS.SetSAMP(stage, gvk::SAMP_ADDRESSW, gvk::TADDRESS_WRAP);
    }

    else if (0 == xr_strcmp(ResourceName, "smp_smap"))
    {
        i_Address(stage, gvk::TADDRESS_CLAMP);
        i_Filter(stage, gvk::TEXF_LINEAR, gvk::TEXF_NONE, gvk::TEXF_LINEAR);
        RS.SetSAMP(stage, XRDX11SAMP_COMPARISONFILTER, TRUE);
        RS.SetSAMP(stage, XRDX11SAMP_COMPARISONFUNC, (u32)gvk::COMPARISON_LESS_EQUAL);
    }

    else if (0 == xr_strcmp(ResourceName, "smp_jitter"))
    {
        i_Address(stage, gvk::TADDRESS_WRAP);
        i_Filter(stage, gvk::TEXF_POINT, gvk::TEXF_NONE, gvk::TEXF_POINT);
    }

    return stage;
}

void CBlender_Compile::r_Pass(LPCSTR _vs, LPCSTR _gs, LPCSTR _ps, bool bFog, BOOL bZtest, BOOL bZwrite, BOOL bABlend,
                              gvk::LegacyBlend abSRC, gvk::LegacyBlend abDST, BOOL aTest, u32 aRef)
{
    RS.Invalidate();
    ctable.clear();
    passTextures.clear();
    passMatrices.clear();
    passConstants.clear();
    dwStage = 0;

    // Setup FF-units (Z-buffer, blender)
    PassSET_ZB(bZtest, bZwrite);
    PassSET_Blend(bABlend, abSRC, abDST, aTest, aRef);
    PassSET_LightFog(FALSE, bFog);

    // Create shaders
    SPS* ps = RImplementation.Resources->_CreatePS(_ps);
    u32 flags = 0;
    if (ps->constants.dx9compatibility)
        flags |= gvk::COMPILE_ENABLE_BACKWARDS_COMPATIBILITY;
    SVS* vs = RImplementation.Resources->_CreateVS(_vs, flags);
    SGS* gs = RImplementation.Resources->_CreateGS(_gs);
    dest.ps = ps;
    dest.vs = vs;
    dest.gs = gs;
    dest.hs = RImplementation.Resources->_CreateHS("null");
    dest.ds = RImplementation.Resources->_CreateDS("null");
    dest.cs = RImplementation.Resources->_CreateCS("null");
    UnifyShaderFormats();
    ctable.merge(&dest.ps->constants);
    ctable.merge(&dest.vs->constants);
    ctable.merge(&dest.gs->constants);

    // Last Stage - disable
    if (0 == xr_stricmp(_ps, "null"))
    {
        RS.SetTSS(0, gvk::TSS_COLOROP, gvk::TOP_DISABLE);
        RS.SetTSS(0, gvk::TSS_ALPHAOP, gvk::TOP_DISABLE);
    }
}

void CBlender_Compile::r_TessPass(LPCSTR vs, LPCSTR hs, LPCSTR ds, LPCSTR gs, LPCSTR ps, bool bFog, BOOL bZtest,
    BOOL bZwrite, BOOL bABlend, gvk::LegacyBlend abSRC, gvk::LegacyBlend abDST, BOOL aTest, u32 aRef)
{
    r_Pass(vs, gs, ps, bFog, bZtest, bZwrite, bABlend, abSRC, abDST, aTest, aRef);

    dest.hs = RImplementation.Resources->_CreateHS(hs);
    dest.ds = RImplementation.Resources->_CreateDS(ds);

    // The tessellation stages may disagree with the ones r_Pass unified: then the table is built again
    // from every stage (no r_Constant has run yet).
    if (UnifyShaderFormats())
    {
        ctable.clear();
        ctable.merge(&dest.ps->constants);
        ctable.merge(&dest.vs->constants);
        ctable.merge(&dest.gs->constants);
    }
    ctable.merge(&dest.hs->constants);
    ctable.merge(&dest.ds->constants);
}

void CBlender_Compile::r_ComputePass(LPCSTR cs)
{
    dest.cs = RImplementation.Resources->_CreateCS(cs);

    ctable.merge(&dest.cs->constants);
}

bool CBlender_Compile::UnifyShaderFormats()
{
    return false;
}
} // namespace xray::render::RENDER_NAMESPACE

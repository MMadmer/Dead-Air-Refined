// Blender_Recorder.cpp: implementation of the CBlender_Compile class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#pragma hdrstop

#include "Layers/Vulkan/Render/ResourceManager.h"
#include "Blender_Recorder.h"
#include "Blender.h"

namespace xray::render::RENDER_NAMESPACE
{
void fix_texture_name(pstr);

static int ParseName(LPCSTR N)
{
    if (0 == xr_strcmp(N, "$null"))
        return -1;
    if (0 == xr_strcmp(N, "$base0"))
        return 0;
    if (0 == xr_strcmp(N, "$base1"))
        return 1;
    if (0 == xr_strcmp(N, "$base2"))
        return 2;
    if (0 == xr_strcmp(N, "$base3"))
        return 3;
    if (0 == xr_strcmp(N, "$base4"))
        return 4;
    if (0 == xr_strcmp(N, "$base5"))
        return 5;
    if (0 == xr_strcmp(N, "$base6"))
        return 6;
    if (0 == xr_strcmp(N, "$base7"))
        return 7;
    return -1;
}

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CBlender_Compile::CBlender_Compile() {}
CBlender_Compile::~CBlender_Compile() {}
void CBlender_Compile::_cpp_Compile(ShaderElement* _SH)
{
    SH = _SH;
    RS.Invalidate();

    //	TODO: Check if we need such wired system for
    //	base texture name detection. Perhapse it's done for
    //	optimization?

    // Analyze possibility to detail this shader
    detail_texture = nullptr;
    detail_scaler = nullptr;
    LPCSTR base = nullptr;
    if (bDetail && BT->canBeDetailed())
    {
        //
        sh_list& lst = L_textures;
        int id = ParseName(BT->oT_Name);
        base = BT->oT_Name;
        if (id >= 0)
        {
            if (id >= int(lst.size()))
                xrDebug::Fatal(DEBUG_INFO, "Not enought textures for shader. Base texture: '%s'.", lst[0].c_str());
            base = lst[id].c_str();
        }
        if (!RImplementation.Resources->m_textures_description.GetDetailTexture(base, detail_texture, detail_scaler))
            bDetail = false;
    }
    else
    {
        ////////////////////
        //	Igor
        //	Need this to correct base to detect steep parallax.
        if (BT->canUseSteepParallax())
        {
            sh_list& lst = L_textures;
            int id = ParseName(BT->oT_Name);
            base = BT->oT_Name;
            if (id >= 0)
            {
                if (id >= int(lst.size()))
                    xrDebug::Fatal(DEBUG_INFO, "Not enought textures for shader. Base texture: '%s'.", lst[0].c_str());
                base = lst[id].c_str();
            }
        }
        //	Igor
        ////////////////////

        bDetail = false;
    }

    // Validate for R1 or R2
    bDetail_Diffuse = false;
    bDetail_Bump = false;

#ifndef _EDITOR
#endif

    if (bDetail)
    {
        RImplementation.Resources->m_textures_description.GetTextureUsage(base, bDetail_Diffuse, bDetail_Bump);

#ifndef _EDITOR
        //	Detect the alowance of detail bump usage here.
        if (!(RImplementation.o.advancedpp && ps_r2_ls_flags.test(R2FLAG_DETAIL_BUMP)))
        {
            bDetail_Diffuse |= bDetail_Bump;
            bDetail_Bump = false;
        }
#endif
    }

    bUseSteepParallax =
        RImplementation.Resources->m_textures_description.UseSteepParallax(base) && BT->canUseSteepParallax();
/*
    if (DEV->m_textures_description.UseSteepParallax(base))
    {
        bool bSteep = BT->canUseSteepParallax();
        DEV->m_textures_description.UseSteepParallax(base);
        bUseSteepParallax = true;
    }
*/
    TessMethod = 0;

    // Compile
    BT->Compile(*this);
}

void CBlender_Compile::SetParams(int iPriority, bool bStrictB2F)
{
    SH->flags.iPriority = iPriority;
    SH->flags.bStrictB2F = bStrictB2F;
    if (bStrictB2F)
    {
#ifdef _EDITOR
        if (1 != (SH->flags.iPriority / 2))
        {
            Log("!If StrictB2F true then Priority must div 2.");
            SH->flags.bStrictB2F = FALSE;
        }
#else
        VERIFY(1 == (SH->flags.iPriority / 2));
#endif
    }
    // SH->Flags.bLighting		= FALSE;
}

//
void CBlender_Compile::PassBegin()
{
    // Clear resources
    RS.Invalidate();
    passTextures.clear();
    passMatrices.clear();
    passConstants.clear();
    ctable.clear();
    dwStage = 0;

    // Set default pipeline state
    PassSET_ZB(true, true);
    PassSET_Blend(false, gvk::LEGACY_BLEND_ONE, gvk::LEGACY_BLEND_ZERO, false, 0);
    PassSET_LightFog(false, false);
}

void CBlender_Compile::PassEnd()
{
    // Last Stage - disable
    RS.SetTSS(Stage(), gvk::TSS_COLOROP, gvk::TOP_DISABLE);
    RS.SetTSS(Stage(), gvk::TSS_ALPHAOP, gvk::TOP_DISABLE);

    // Create pass
    if (!dest.vs) // XXX: remove
    {
        dest.vs = RImplementation.Resources->_CreateVS("null");
    }

    if (!dest.ps) // XXX: remove
    {
        dest.ps = RImplementation.Resources->_CreatePS("null");
    }

    SetMapping();
    dest.state = RImplementation.Resources->_CreateState(RS.GetContainer());
    dest.constants = RImplementation.Resources->_CreateConstantTable(ctable);
    dest.T = RImplementation.Resources->_CreateTextureList(passTextures);
    dest.M = RImplementation.Resources->_CreateMatrixList(passMatrices);
    dest.C = RImplementation.Resources->_CreateConstantList(passConstants);

    ref_pass _pass_ = RImplementation.Resources->_CreatePass(dest);
    SH->passes.push_back(_pass_);
}

void CBlender_Compile::PassSET_Shaders(pcstr _vs, pcstr _ps, pcstr _gs /*= nullptr*/, pcstr _hs /*= nullptr*/, pcstr _ds /*= nullptr*/)
{
    {
        dest.ps = RImplementation.Resources->_CreatePS(_ps);
        u32 flags = 0;
        if (dest.ps->constants.dx9compatibility)
            flags |= gvk::COMPILE_ENABLE_BACKWARDS_COMPATIBILITY;
        dest.vs = RImplementation.Resources->_CreateVS(_vs, flags);
        dest.gs = RImplementation.Resources->_CreateGS(_gs);
        dest.hs = RImplementation.Resources->_CreateHS(_hs);
        dest.ds = RImplementation.Resources->_CreateDS(_ds);
        dest.cs = RImplementation.Resources->_CreateCS("null");
        // Every stage exists before the table is merged: a twin may still replace one.
        UnifyShaderFormats();
        ctable.merge(&dest.ps->constants);
        ctable.merge(&dest.vs->constants);
        ctable.merge(&dest.gs->constants);
        ctable.merge(&dest.hs->constants);
        ctable.merge(&dest.ds->constants);
    }
}

void CBlender_Compile::PassSET_ZB(BOOL bZTest, BOOL bZWrite, BOOL bInvertZTest)
{
    if (Pass())
        bZWrite = FALSE;
    RS.SetRS(gvk::RS_ZFUNC, bZTest ? (bInvertZTest ? gvk::CMP_GREATER : gvk::CMP_LESSEQUAL) : gvk::CMP_ALWAYS);
    RS.SetRS(gvk::RS_ZWRITEENABLE, BC(bZWrite));
    /*
    if (bZWrite || bZTest)				RS.SetRS	(gvk::RS_ZENABLE,	gvk::ZB_TRUE);
    else								RS.SetRS	(gvk::RS_ZENABLE,	gvk::ZB_FALSE);
    */
}

void CBlender_Compile::PassSET_ablend_mode(BOOL bABlend, u32 abSRC, u32 abDST)
{
    if (bABlend && gvk::LEGACY_BLEND_ONE == abSRC && gvk::LEGACY_BLEND_ZERO == abDST)
        bABlend = FALSE;
    RS.SetRS(gvk::RS_ALPHABLENDENABLE, BC(bABlend));
    RS.SetRS(gvk::RS_SRCBLEND, bABlend ? abSRC : gvk::LEGACY_BLEND_ONE);
    RS.SetRS(gvk::RS_DESTBLEND, bABlend ? abDST : gvk::LEGACY_BLEND_ZERO);

    //	Since in our engine gvk::RS_SEPARATEALPHABLENDENABLE state is
    //	always set to false and in DirectX 10 blend functions for
    //	color and alpha are always independent, assign blend options for
    //	alpha in DX11 identical to color.
    // XXX: do we want to change this behaviour?
    RS.SetRS(gvk::RS_SRCBLENDALPHA, bABlend ? abSRC : gvk::LEGACY_BLEND_ONE);
    RS.SetRS(gvk::RS_DESTBLENDALPHA, bABlend ? abDST : gvk::LEGACY_BLEND_ZERO);
}
void CBlender_Compile::PassSET_ablend_aref(BOOL bATest, u32 aRef)
{
    clamp(aRef, 0u, 255u);
    RS.SetRS(gvk::RS_ALPHATESTENABLE, BC(bATest));
    if (bATest)
        RS.SetRS(gvk::RS_ALPHAREF, u32(aRef));
}

void CBlender_Compile::PassSET_Blend(BOOL bABlend, u32 abSRC, u32 abDST, BOOL bATest, u32 aRef)
{
    PassSET_ablend_mode(bABlend, abSRC, abDST);
#ifdef DEBUG
    if (strstr(Core.Params, "-noaref"))
    {
        bATest = FALSE;
        aRef = 0;
    }
#endif
    PassSET_ablend_aref(bATest, aRef);
}

void CBlender_Compile::PassSET_LightFog(BOOL bLight, BOOL bFog)
{
    RS.SetRS(gvk::RS_LIGHTING, BC(bLight));
    RS.SetRS(gvk::RS_FOGENABLE, BC(bFog));
    // SH->Flags.bLighting				|= !!bLight;
}

//
void CBlender_Compile::StageBegin()
{
    StageSET_Address(gvk::TADDRESS_WRAP); // Wrapping enabled by default
}
void CBlender_Compile::StageEnd() { dwStage++; }
void CBlender_Compile::StageSET_Address(u32 adr)
{
    RS.SetSAMP(Stage(), gvk::SAMP_ADDRESSU, adr);
    RS.SetSAMP(Stage(), gvk::SAMP_ADDRESSV, adr);
}
void CBlender_Compile::StageSET_XForm(u32 tf, u32 tc)
{
    RS.SetTSS(Stage(), gvk::TSS_TEXTURETRANSFORMFLAGS, tf);
    RS.SetTSS(Stage(), gvk::TSS_TEXCOORDINDEX, tc);
}
void CBlender_Compile::StageSET_Color(u32 a1, u32 op, u32 a2) { RS.SetColor(Stage(), a1, op, a2); }
void CBlender_Compile::StageSET_Color3(u32 a1, u32 op, u32 a2, u32 a3) { RS.SetColor3(Stage(), a1, op, a2, a3); }
void CBlender_Compile::StageSET_Alpha(u32 a1, u32 op, u32 a2) { RS.SetAlpha(Stage(), a1, op, a2); }
void CBlender_Compile::StageSET_TMC(LPCSTR T, LPCSTR M, LPCSTR C, int UVW_channel)
{
    Stage_Texture(T);
    Stage_Matrix(M, UVW_channel);
    Stage_Constant(C);
}

void CBlender_Compile::StageTemplate_LMAP0()
{
    StageSET_Address(gvk::TADDRESS_CLAMP);
    StageSET_Color(gvk::TA_TEXTURE, gvk::TOP_SELECTARG1, gvk::TA_DIFFUSE);
    StageSET_Alpha(gvk::TA_TEXTURE, gvk::TOP_SELECTARG1, gvk::TA_DIFFUSE);
    StageSET_TMC("$base1", "$null", "$null", 1);
}

void CBlender_Compile::Stage_Texture(LPCSTR name, u32, u32 fmin, u32 fmip, u32 fmag)
{
    sh_list& lst = L_textures;
    int id = ParseName(name);
    LPCSTR N = name;
    if (id >= 0)
    {
        if (id >= int(lst.size()))
            xrDebug::Fatal(DEBUG_INFO, "Not enought textures for shader. Base texture: '%s'.", lst[0].c_str());
        N = lst[id].c_str();
    }
    passTextures.emplace_back(Stage(), ref_texture(RImplementation.Resources->_CreateTexture(N)));
    //	i_Address				(Stage(),address);
    i_Filter(Stage(), fmin, fmip, fmag);
}
void CBlender_Compile::Stage_Matrix(LPCSTR name, int iChannel)
{
    sh_list& lst = L_matrices;
    int id = ParseName(name);
    CMatrix* M = RImplementation.Resources->_CreateMatrix((id >= 0) ? lst[id].c_str() : name);
    passMatrices.push_back(M);

    // Setup transform pipeline
    u32 ID = Stage();
    if (M)
    {
        switch (M->dwMode)
        {
        case CMatrix::modeProgrammable: StageSET_XForm(gvk::TTFF_COUNT3, gvk::TSS_TCI_CAMERASPACEPOSITION | ID); break;
        case CMatrix::modeTCM: StageSET_XForm(gvk::TTFF_COUNT2, gvk::TSS_TCI_PASSTHRU | iChannel); break;
        case CMatrix::modeC_refl: StageSET_XForm(gvk::TTFF_COUNT3, gvk::TSS_TCI_CAMERASPACEREFLECTIONVECTOR | ID); break;
        case CMatrix::modeS_refl: StageSET_XForm(gvk::TTFF_COUNT2, gvk::TSS_TCI_CAMERASPACENORMAL | ID); break;
        default: StageSET_XForm(gvk::TTFF_DISABLE, gvk::TSS_TCI_PASSTHRU | iChannel); break;
        }
    }
    else
    {
        // No XForm at all
        StageSET_XForm(gvk::TTFF_DISABLE, gvk::TSS_TCI_PASSTHRU | iChannel);
    }
}
void CBlender_Compile::Stage_Constant(LPCSTR name)
{
    sh_list& lst = L_constants;
    int id = ParseName(name);
    passConstants.push_back(RImplementation.Resources->_CreateConstant((id >= 0) ? lst[id].c_str() : name));
}

void CBlender_Compile::SetupSampler(u32 stage, pcstr sampler)
{
    VERIFY(stage != InvalidStage);

    u32 minFliter   = gvk::TEXF_LINEAR;
    u32 mipFilter   = gvk::TEXF_LINEAR;
    u32 magFilter   = gvk::TEXF_LINEAR;
    u32 addressMode = gvk::TADDRESS_WRAP;

    if (xr_strcmp(sampler, "smp_nofilter") == 0)
    {
        addressMode = gvk::TADDRESS_CLAMP;
        minFliter   = gvk::TEXF_POINT;
        mipFilter   = gvk::TEXF_NONE;
        magFilter   = gvk::TEXF_POINT;
    }
    else if (xr_strcmp(sampler, "smp_rtlinear") == 0)
    {
        addressMode = gvk::TADDRESS_CLAMP;
        mipFilter   = gvk::TEXF_NONE;
    }
    else if ((xr_strcmp(sampler, "s_detail") == 0) || (xr_strcmp(sampler, "s_base") == 0))
    {
        minFliter = gvk::TEXF_ANISOTROPIC;
        magFilter = gvk::TEXF_ANISOTROPIC;
    }
    else if (xr_strcmp(sampler, "smp_material") == 0)
    {
        addressMode = gvk::TADDRESS_CLAMP;
        mipFilter   = gvk::TEXF_NONE;
        RS.SetSAMP(stage, gvk::SAMP_ADDRESSW, gvk::TADDRESS_WRAP);
    }

    i_Address(stage, addressMode);
    i_Filter(stage, minFliter, mipFilter, magFilter);

    if (stage < 4)
        i_Projective(stage, false); // disable projective division by default
}

u32 CBlender_Compile::SampledImage(pcstr sampler, pcstr image, shared_str texture)
{
    const auto& findResource = [&](pcstr name, u32 type) -> u32
    {
        ref_constant C = ctable.get(name, type);
        if (!C)
        {
            return InvalidStage;
        }

        R_ASSERT(C->type == type);
        return C->samp.index;
    };

    /* Setup sampler */
    auto samplerName = HW.Caps.useCombinedSamplers ? image : sampler;
    const u32 samplerStage = findResource(samplerName, RC_sampler);
    if (samplerStage != InvalidStage)
    {
        SetupSampler(samplerStage, sampler);
    }

    /* Setup assigned texture */
    const u32 textureStage = HW.Caps.useCombinedSamplers ? samplerStage : findResource(image, RC_dx11texture);
    if (textureStage != InvalidStage && texture.size() != 0)
    {
        string256 name;
        xr_strcpy(name, texture.c_str());
        fix_texture_name(name);

        ref_texture textureResource = RImplementation.Resources->_CreateTexture(name);
        passTextures.emplace_back(textureStage, textureResource);
    }

    return samplerStage;
}
} // namespace xray::render::RENDER_NAMESPACE

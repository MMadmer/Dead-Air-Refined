// Blender_Recorder.cpp: implementation of the CBlender_Compile class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#pragma hdrstop

#include "Layers/Vulkan/Render/SceneOutput.h"
#include "Layers/Vulkan/Render/ResourceManager.h"
#include "Blender_Recorder.h"
#include "Blender.h"

namespace xray::render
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

    bDetail_Diffuse = false;
    bDetail_Bump = false;

    if (bDetail)
    {
        RImplementation.Resources->m_textures_description.GetTextureUsage(base, bDetail_Diffuse, bDetail_Bump);

        //	Detect the alowance of detail bump usage here.
        if (!(RImplementation.o.advancedpp && ps_r2_ls_flags.test(R2FLAG_DETAIL_BUMP)))
        {
            bDetail_Diffuse |= bDetail_Bump;
            bDetail_Bump = false;
        }
    }

    bUseSteepParallax =
        RImplementation.Resources->m_textures_description.UseSteepParallax(base) && BT->canUseSteepParallax();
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
        VERIFY(1 == (SH->flags.iPriority / 2));
    }
}

//
void CBlender_Compile::PassBegin()
{
    // Clear resources
    RS.Invalidate();
    passTextures.clear();
    ctable.clear();

    // Set default pipeline state
    PassSET_ZB(true, true);
    PassSET_Blend(false, gvk::LEGACY_BLEND_ONE, gvk::LEGACY_BLEND_ZERO, false, 0);
}

void CBlender_Compile::SetSceneOutput()
{
    if (m_takes_share)
        r_Constant("da_scene_out", scene_output::share_setup());
}

void CBlender_Compile::PassEnd()
{
    // Create pass
    if (!program.vs) // XXX: remove
    {
        program.vs = RImplementation.Resources->_CreateVS("null");
    }

    if (!program.ps) // XXX: remove
    {
        program.ps = RImplementation.Resources->_CreatePS("null");
    }

    add_pass();
}

void CBlender_Compile::add_pass()
{
    SetMapping();
    SetSceneOutput();
    dest.state = RImplementation.Resources->_CreateState(RS.GetContainer());
    dest.program = RImplementation.Resources->_CreateProgram(program);
    dest.constants = RImplementation.Resources->_CreateConstantTable(ctable);
    dest.T = RImplementation.Resources->_CreateTextureList(passTextures);
    SH->passes.push_back(RImplementation.Resources->_CreatePass(dest));
}

void CBlender_Compile::PassSET_Shaders(pcstr _vs, pcstr _ps, pcstr _gs /*= nullptr*/, pcstr _hs /*= nullptr*/, pcstr _ds /*= nullptr*/)
{
    {
        program.ps = RImplementation.Resources->_CreatePS(_ps);
        program.vs = RImplementation.Resources->_CreateVS(_vs);
        program.gs = RImplementation.Resources->_CreateGS(_gs);
        program.hs = RImplementation.Resources->_CreateHS(_hs);
        program.ds = RImplementation.Resources->_CreateDS(_ds);
        dest.cs = nullptr;
        ctable.merge(&program.ps->constants);
        ctable.merge(&program.vs->constants);
        ctable.merge(&program.gs->constants);
        ctable.merge(&program.hs->constants);
        ctable.merge(&program.ds->constants);
    }
}

void CBlender_Compile::PassSET_ZB(BOOL bZTest, BOOL bZWrite, BOOL bInvertZTest)
{
    if (Pass())
        bZWrite = FALSE;
    RS.SetRS(gvk::RS_ZFUNC, bZTest ? (bInvertZTest ? gvk::CMP_GREATER : gvk::CMP_LESSEQUAL) : gvk::CMP_ALWAYS);
    RS.SetRS(gvk::RS_ZWRITEENABLE, BC(bZWrite));
}

void CBlender_Compile::PassSET_ablend_mode(BOOL bABlend, u32 abSRC, u32 abDST)
{
    if (bABlend && gvk::LEGACY_BLEND_ONE == abSRC && gvk::LEGACY_BLEND_ZERO == abDST)
        bABlend = FALSE;
    RS.SetRS(gvk::RS_ALPHABLENDENABLE, BC(bABlend));
    RS.SetRS(gvk::RS_SRCBLEND, bABlend ? abSRC : gvk::LEGACY_BLEND_ONE);
    RS.SetRS(gvk::RS_DESTBLEND, bABlend ? abDST : gvk::LEGACY_BLEND_ZERO);
    m_takes_share = bABlend && scene_output::takes_share(abSRC, abDST);

    //	Since in our engine gvk::RS_SEPARATEALPHABLENDENABLE state is
    //	always set to false and blend functions for color and alpha are
    //	always independent, assign blend options for alpha identical to color.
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
}

u32 CBlender_Compile::SampledImage(pcstr sampler, pcstr image, shared_str texture)
{
    const auto& findResource = [&](pcstr name, u16 type) -> u32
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
    const u32 samplerStage = findResource(sampler, RC_sampler);
    if (samplerStage != InvalidStage)
    {
        SetupSampler(samplerStage, sampler);
    }

    /* Setup assigned texture */
    const u32 textureStage = findResource(image, RC_dx11texture);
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
} // namespace xray::render

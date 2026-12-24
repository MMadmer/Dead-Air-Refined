#include "stdafx.h"
#pragma hdrstop

#include "ResourceManager.h"
#include "Blender_Recorder.h"
#include "Blender.h"

namespace xray::render
{
void fix_texture_name(pstr fn);

void CBlender_Compile::r_Pass(LPCSTR _vs, LPCSTR _ps, bool bFog, BOOL bZtest, BOOL bZwrite,
    BOOL bABlend, gvk::LegacyBlend abSRC, gvk::LegacyBlend abDST, BOOL aTest, u32 aRef)
{
    RS.Invalidate();
    ctable.clear();
    passTextures.clear();

    // Setup FF-units (Z-buffer, blender)
    PassSET_ZB(bZtest, bZwrite);
    PassSET_Blend(bABlend, abSRC, abDST, aTest, aRef);

    // Create shaders
    {
        dest.ps = RImplementation.Resources->_CreatePS(_ps);
        dest.vs = RImplementation.Resources->_CreateVS(_vs);
        dest.gs = RImplementation.Resources->_CreateGS("null");
        dest.hs = RImplementation.Resources->_CreateHS("null");
        dest.ds = RImplementation.Resources->_CreateDS("null");
        dest.cs = RImplementation.Resources->_CreateCS("null");
        ctable.merge(&dest.ps->constants);
        ctable.merge(&dest.vs->constants);
    }
}

void CBlender_Compile::r_Constant(LPCSTR name, R_constant_setup* s)
{
    R_ASSERT(s);
    ref_constant C = ctable.get(name);
    if (C)
    {
        C->handler = s;
        // The only writer of a handler outside parse/merge, and the table caches which
        // of its constants have one.
        ctable.refresh_handlers();
    }
}

void CBlender_Compile::r_ColorWriteEnable(bool cR, bool cG, bool cB, bool cA)
{
    u8 Mask = 0;
    Mask |= cR ? gvk::COLORWRITEENABLE_RED : 0;
    Mask |= cG ? gvk::COLORWRITEENABLE_GREEN : 0;
    Mask |= cB ? gvk::COLORWRITEENABLE_BLUE : 0;
    Mask |= cA ? gvk::COLORWRITEENABLE_ALPHA : 0;

    RS.SetRS(gvk::RS_COLORWRITEENABLE, Mask);
    RS.SetRS(gvk::RS_COLORWRITEENABLE1, Mask);
    RS.SetRS(gvk::RS_COLORWRITEENABLE2, Mask);
    RS.SetRS(gvk::RS_COLORWRITEENABLE3, Mask);
}

u32 CBlender_Compile::i_Sampler(LPCSTR _name) const
{
    string256 name;
    xr_strcpy(name, _name);
    fix_texture_name(name);

    // Find index
    ref_constant C = ctable.get(name);
    if (!C)
        return u32(-1);

    R_ASSERT(C->type == RC_sampler);
    u32 stage = C->samp.index;

    // Create texture
    // while (stage>=passTextures.size())	passTextures.push_back		(NULL);
    return stage;
}

void CBlender_Compile::i_Texture(u32 s, LPCSTR name)
{
    if (name)
        passTextures.emplace_back(s, ref_texture(RImplementation.Resources->_CreateTexture(name)));
}

void CBlender_Compile::i_Address(u32 s, u32 address)
{
    RS.SetSAMP(s, gvk::SAMP_ADDRESSU, address);
    RS.SetSAMP(s, gvk::SAMP_ADDRESSV, address);
    RS.SetSAMP(s, gvk::SAMP_ADDRESSW, address);
}
void CBlender_Compile::i_BorderColor(u32 s, u32 color) { RS.SetSAMP(s, gvk::SAMP_BORDERCOLOR, color); }
void CBlender_Compile::i_Filter_Min(u32 s, u32 f) { RS.SetSAMP(s, gvk::SAMP_MINFILTER, f); }
void CBlender_Compile::i_Filter_Mip(u32 s, u32 f) { RS.SetSAMP(s, gvk::SAMP_MIPFILTER, f); }
void CBlender_Compile::i_Filter_Mag(u32 s, u32 f) { RS.SetSAMP(s, gvk::SAMP_MAGFILTER, f); }
void CBlender_Compile::i_Filter_Aniso(u32 s, u32 f) { RS.SetSAMP(s, gvk::SAMP_MAXANISOTROPY, f); }
void CBlender_Compile::i_Filter(u32 s, u32 _min, u32 _mip, u32 _mag)
{
    i_Filter_Min(s, _min);
    i_Filter_Mip(s, _mip);
    i_Filter_Mag(s, _mag);
}

u32 CBlender_Compile::r_Sampler(
    LPCSTR _name, LPCSTR texture, u32 address, u32 fmin, u32 fmip, u32 fmag)
{
    const u32 stage = i_Sampler(_name);
    if (u32(-1) != stage)
    {
        r_dx11Texture(_name, texture);

        // force ANISO-TF for "s_base"
        if ((0 == xr_strcmp(_name, "s_base")) && (fmin == gvk::TEXF_LINEAR))
        {
            fmin = gvk::TEXF_ANISOTROPIC;
            fmag = gvk::TEXF_ANISOTROPIC;
        }

        if (0 == xr_strcmp(_name, "s_base_hud"))
        {
            fmin = gvk::TEXF_GAUSSIANQUAD; // gvk::TEXF_PYRAMIDALQUAD; //gvk::TEXF_ANISOTROPIC; //gvk::TEXF_LINEAR;
            // //gvk::TEXF_POINT; //gvk::TEXF_NONE
            fmag = gvk::TEXF_GAUSSIANQUAD; // gvk::TEXF_PYRAMIDALQUAD; //gvk::TEXF_ANISOTROPIC; //gvk::TEXF_LINEAR;
        }

        if ((0 == xr_strcmp(_name, "s_detail")) && (fmin == gvk::TEXF_LINEAR))
        {
            fmin = gvk::TEXF_ANISOTROPIC;
            fmag = gvk::TEXF_ANISOTROPIC;
        }

        // Sampler states
        i_Address(stage, address);
        i_Filter(stage, fmin, fmip, fmag);
    }
    return stage;
}

void CBlender_Compile::r_Sampler_rtf(LPCSTR name, LPCSTR texture)
{
    r_Sampler(name, texture, gvk::TADDRESS_CLAMP, gvk::TEXF_POINT, gvk::TEXF_NONE, gvk::TEXF_POINT);
}
void CBlender_Compile::r_Sampler_clf(LPCSTR name, LPCSTR texture)
{
    r_Sampler(name, texture, gvk::TADDRESS_CLAMP, gvk::TEXF_LINEAR, gvk::TEXF_NONE, gvk::TEXF_LINEAR);
}
void CBlender_Compile::r_Sampler_clw(LPCSTR name, LPCSTR texture)
{
    u32 s = r_Sampler(
        name, texture, gvk::TADDRESS_CLAMP, gvk::TEXF_LINEAR, gvk::TEXF_NONE, gvk::TEXF_LINEAR);
    if (u32(-1) != s)
        RS.SetSAMP(s, gvk::SAMP_ADDRESSW, gvk::TADDRESS_WRAP);
}

void CBlender_Compile::r_End()
{
    SetMapping();
    SetSceneOutput();
    dest.constants = RImplementation.Resources->_CreateConstantTable(ctable);
    dest.state = RImplementation.Resources->_CreateState(RS.GetContainer());
    dest.T = RImplementation.Resources->_CreateTextureList(passTextures);
    SH->passes.push_back(RImplementation.Resources->_CreatePass(dest));
}
} // namespace xray::render

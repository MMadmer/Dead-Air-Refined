// Blender_Recorder.h: interface for the CBlender_Recorder class.
//
//////////////////////////////////////////////////////////////////////

#pragma once

#include "Layers/Vulkan/Render/tss.h"

#pragma pack(push, 4)

namespace xray::render
{
class CBlender_Compile
{
public:
    static constexpr auto InvalidStage = std::numeric_limits<u32>::max();

    sh_list L_textures;

    LPCSTR detail_texture;
    R_constant_setup* detail_scaler;

    bool bDetail;
    bool bDetail_Diffuse;
    bool bDetail_Bump;
    BOOL bUseSteepParallax;
    int iElement;
    // Set when a shader script threw; the half-recorded shader must not be published as-is
    bool bScriptFailed{};

public:
    CSimulator RS;
    IBlender* BT;
    ShaderElement* SH;
    enum
    {
        NO_TESS = 0,
        TESS_PN = 1,
        TESS_HM = 2,
        TESS_PN_HM = 3
    };
    u32 TessMethod;

private:
    SPass dest;
    SProgram program; // the shaders of `dest`
    R_constant_table ctable;

    STextureList passTextures;

    bool m_takes_share{}; // the pass multiplies its target (SceneOutput.h)

private:
    // Adds the pass that was put together to the element.
    void add_pass();
    inline u32 BC(BOOL v) const { return v ? 1 : 0; }
    void SetupSampler(u32 stage, pcstr sampler);
    void SetSceneOutput();

public:
    u32 SampledImage(pcstr sampler, pcstr image, shared_str texture);

    CSimulator& R() { return RS; }
    void SetParams(int iPriority, bool bStrictB2F);
    void SetMapping();

    // Fixed-function compiler
    void PassBegin();
    u32 Pass() { return SH->passes.size(); }
    void PassSET_ZB(BOOL bZTest, BOOL bZWrite, BOOL bInvertZTest = FALSE);
    void PassSET_ablend_mode(BOOL bABlend, u32 abSRC, u32 abDST);
    void PassSET_ablend_aref(BOOL aTest, u32 aRef);
    void PassSET_Blend(BOOL bABlend, u32 abSRC, u32 abDST, BOOL aTest, u32 aRef);
    void PassSET_Blend_BLEND(BOOL bAref = FALSE, u32 ref = 0)
    {
        PassSET_Blend(TRUE, gvk::LEGACY_BLEND_SRCALPHA, gvk::LEGACY_BLEND_INVSRCALPHA, bAref, ref);
    }
    void PassSET_Blend_SET(BOOL bAref = FALSE, u32 ref = 0)
    {
        PassSET_Blend(FALSE, gvk::LEGACY_BLEND_ONE, gvk::LEGACY_BLEND_ZERO, bAref, ref);
    }
    void PassSET_Blend_ADD(BOOL bAref = FALSE, u32 ref = 0)
    {
        PassSET_Blend(TRUE, gvk::LEGACY_BLEND_ONE, gvk::LEGACY_BLEND_ONE, bAref, ref);
    }
    void PassSET_Blend_MUL(BOOL bAref = FALSE, u32 ref = 0)
    {
        PassSET_Blend(TRUE, gvk::LEGACY_BLEND_DESTCOLOR, gvk::LEGACY_BLEND_ZERO, bAref, ref);
    }
    void PassSET_Blend_MUL2X(BOOL bAref = FALSE, u32 ref = 0)
    {
        PassSET_Blend(TRUE, gvk::LEGACY_BLEND_DESTCOLOR, gvk::LEGACY_BLEND_SRCCOLOR, bAref, ref);
    }
    void PassSET_Shaders(pcstr _vs, pcstr _ps, pcstr _gs = "null", pcstr _hs = "null", pcstr _ds = "null");
    void PassEnd();

    // Programmable compiler
    u32 i_Sampler(LPCSTR name) const;
    void i_Texture(u32 s, LPCSTR name);
    void i_Address(u32 s, u32 address);
    void i_Filter_Min(u32 s, u32 f);
    void i_Filter_Mip(u32 s, u32 f);
    void i_Filter_Mag(u32 s, u32 f);
    void i_Filter_Aniso(u32 s, u32 f);
    void i_dx11FilterAnizo(u32 s, BOOL value);
    void i_Filter(u32 s, u32 _min, u32 _mip, u32 _mag);
    void i_BorderColor(u32 s, u32 color);

    // Programmable compiler - templates
    void r_Pass(LPCSTR vs, LPCSTR ps, bool bFog, BOOL bZtest = TRUE, BOOL bZwrite = TRUE, BOOL bABlend = FALSE,
        gvk::LegacyBlend abSRC = gvk::LEGACY_BLEND_ONE, gvk::LegacyBlend abDST = gvk::LEGACY_BLEND_ZERO, BOOL aTest = FALSE, u32 aRef = 0);

    void r_Constant(LPCSTR name, R_constant_setup* s);
    void r_Pass(LPCSTR vs, LPCSTR gs, LPCSTR ps, bool bFog, BOOL bZtest = TRUE, BOOL bZwrite = TRUE,
        BOOL bABlend = FALSE, gvk::LegacyBlend abSRC = gvk::LEGACY_BLEND_ONE, gvk::LegacyBlend abDST = gvk::LEGACY_BLEND_ZERO, BOOL aTest = FALSE,
        u32 aRef = 0);
    void r_TessPass(LPCSTR vs, LPCSTR hs, LPCSTR ds, LPCSTR gs, LPCSTR ps, bool bFog, BOOL bZtest = TRUE,
        BOOL bZwrite = TRUE, BOOL bABlend = FALSE, gvk::LegacyBlend abSRC = gvk::LEGACY_BLEND_ONE, gvk::LegacyBlend abDST = gvk::LEGACY_BLEND_ZERO,
        BOOL aTest = FALSE, u32 aRef = 0);
    void r_ComputePass(LPCSTR cs);
    void r_Stencil(BOOL Enable, u32 Func = gvk::CMP_ALWAYS, u32 Mask = 0x00, u32 WriteMask = 0x00,
        u32 Fail = gvk::LEGACY_STENCILOP_KEEP, u32 Pass = gvk::LEGACY_STENCILOP_KEEP, u32 ZFail = gvk::LEGACY_STENCILOP_KEEP);
    void r_StencilRef(u32 Ref);
    void r_CullMode(gvk::LegacyCull Mode);

    void r_dx11Texture(LPCSTR ResourceName, LPCSTR texture);
    void r_dx11Texture(LPCSTR ResourceName, shared_str texture)
    {
        return r_dx11Texture(ResourceName, texture.c_str());
    };
    // A picture of the scene: a pixel shader that expects a display's colour gets the shown one (SceneOutput.h, Picture).
    void r_SceneTexture(LPCSTR ResourceName, LPCSTR texture);
    u32 r_dx11Sampler(LPCSTR ResourceName);

    u32 r_Sampler(LPCSTR name, LPCSTR texture, u32 address = gvk::TADDRESS_WRAP,
        u32 fmin = gvk::TEXF_LINEAR, u32 fmip = gvk::TEXF_LINEAR, u32 fmag = gvk::TEXF_LINEAR);
    u32 r_Sampler(LPCSTR name, shared_str texture, u32 address = gvk::TADDRESS_WRAP,
        u32 fmin = gvk::TEXF_LINEAR, u32 fmip = gvk::TEXF_LINEAR, u32 fmag = gvk::TEXF_LINEAR)
    {
        return r_Sampler(name, texture.c_str(), address, fmin, fmip, fmag);
    }
    void r_Sampler_rtf(LPCSTR name, LPCSTR texture);
    void r_Sampler_clf(LPCSTR name, LPCSTR texture);
    void r_Sampler_clw(LPCSTR name, LPCSTR texture);


    void r_ColorWriteEnable(bool cR = true, bool cG = true, bool cB = true, bool cA = true);
    void r_End();

    //

    CBlender_Compile();
    ~CBlender_Compile();

    void _cpp_Compile(ShaderElement* _SH);
    ShaderElement* _lua_Compile(LPCSTR namesp, LPCSTR name);
};
#pragma pack(pop)
} // namespace xray::render

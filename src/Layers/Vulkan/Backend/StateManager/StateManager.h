#pragma once

namespace xray::render
{
class CStateManager
{
public:
    explicit CStateManager(CBackend& cmd_list_in);
    ~CStateManager();

    //	Set all states to default
    void Reset();
    //	Sends states to the layer, creates new state objects if necessary
    void Apply();

    //	Unmaps all constant bindings.
    void UnmapConstants();

    //	Set appropriate state. The fastest method. Prefer this code.
    void SetRasterizerState(gvk::RasterizerState* pRState);
    void SetDepthStencilState(gvk::DepthStencilState* pDSState);
    void SetBlendState(gvk::BlendState* pBlendState);
    void SetStencilRef(u32 uiStencilRef);
    void SetAlphaRef(u32 uiAlphaRef);

    void BindAlphaRef(R_constant* C);

    //	The slowest (but finer) method
    //	Can create state objects in runtime
    //	These functions accept only DX9 style constants
    //	Don't use these directly. Only via RCache to allow it
    //	to route calls to DX9
    //	TODO: replace u32 with appropriate DX9 enums to avoid confusion
    void SetStencil(u32 Enable, u32 Func, u32 Ref, u32 Mask, u32 WriteMask, u32 Fail, u32 Pass, u32 ZFail);
    void SetDepthFunc(u32 Func);
    void SetDepthEnable(u32 Enable);
    void SetColorWriteEnable(u32 WriteMask);
    // One target's mask (the decals' G-buffer pass writes the gloss of one and the normal of another).
    void SetColorWriteEnable(u32 RenderTarget, u32 WriteMask);
    void SetCullMode(u32 Mode);
    void SetFillMode(u32 Mode);
    void SetMultisample(u32 Enable);
    void SetSampleMask(u32 Mask);

    void EnableScissoring(BOOL bEnable = TRUE);

    //	Functions which override value even if new state was set up.
    //	Reset value to current state's value if override is disabled.
    void OverrideScissoring(bool bOverride = true, BOOL bValue = TRUE);
    //	Hardware depth bias on every rasterizer state while shadow casters draw (off = the states' own).
    void OverrideDepthBias(bool bOverride, INT bias = 0, float slope = 0.f, float clamp = 0.f);
    //	Counter-clockwise front faces on every rasterizer state, each state's cull mode kept: the draws of a
    //	mirrored world matrix (off = the states' own clockwise front).
    void OverrideFrontCCW(bool bOverride);
    bool FrontCCWOverridden() const { return m_bOverrideFrontCCW; }

private:
    void ValidateRDesc();
    void ApplyDepthBias();
    void ApplyFrontFace();
    void ValidateDSDesc();
    void ValidateBDesc();

private:
    //	All states are supposed to live along all application lifetime
    gvk::RasterizerState* m_pRState; //	Weak link
    gvk::DepthStencilState* m_pDepthStencilState; //	Weak link
    gvk::BlendState* m_pBlendState; //	Weak link

    u32 m_uiStencilRef;
    u32 m_uiAlphaRef;

    //	If will need more constants create support class instead
    R_constant* m_cAlphaRef;

    //	Appropriate state should be applied
    bool m_bRSNeedApply;
    bool m_bDSSNeedApply;
    bool m_bBSNeedApply;

    //	Appropriate state is invalid.
    //	Get a new state from cache by description before apply.
    bool m_bRSChanged;
    bool m_bDSSChanged;
    bool m_bBSChanged;

    //	Appropriate description is invalid.
    //	Init description before changing.
    bool m_bRDInvalid;
    bool m_bDSDInvalid;
    bool m_bBDInvalid;

    //	Cached state descriptions
    //	Valid only if *Valid flag is set
    gvk::RasterizerDesc m_RDesc;
    gvk::DepthStencilDesc m_DSDesc;
    gvk::BlendDesc m_BDesc;

    bool m_bOverrideScissoring;
    BOOL m_bOverrideScissoringValue;
    bool m_bOverrideDepthBias;
    INT m_iDepthBias;
    float m_fSlopeDepthBias;
    float m_fDepthBiasClamp;
    bool m_bOverrideFrontCCW;
    u32 m_uiSampleMask;

    CBackend& cmd_list;
};
} // namespace xray::render

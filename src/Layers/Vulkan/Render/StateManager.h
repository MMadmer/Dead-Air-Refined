#pragma once

#include "Layers/Vulkan/Backend/StateUtils.h"
#include "Layers/Vulkan/Backend/StateManager/EditedState.h"

namespace xray::render
{
// The fixed states of a context: a pass sets its three objects, the calls below change one thing of them until the next
// pass, and Apply brings the result to the context right before a draw.
class CStateManager
{
public:
    explicit CStateManager(CBackend& cmd_list_in) : cmd_list(cmd_list_in) {}

    // Nothing is known of what the context has.
    void Reset();
    // Before the device goes.
    void OnDeviceDestroy();
    void Apply();

    void UnmapConstants() { m_cAlphaRef = nullptr; }

    void SetRasterizerState(gvk::RasterizerState* state);
    void SetDepthStencilState(gvk::DepthStencilState* state) { m_depth.set(state); }
    void SetBlendState(gvk::BlendState* state);
    void SetStencilRef(u32 ref);
    // Bits that go into the reference of whatever is drawn, over the pass's own (CBackend::set_StencilMark).
    void SetStencilMark(u32 mark);
    void SetAlphaRef(u32 ref);

    void BindAlphaRef(R_constant* C);

    // The numbers of the calls below are Direct3D 9's.
    void SetStencil(u32 Enable, u32 Func, u32 Ref, u32 Mask, u32 WriteMask, u32 Fail, u32 Pass, u32 ZFail);
    void SetDepthFunc(u32 Func);
    void SetDepthEnable(u32 Enable);
    void SetColorWriteEnable(u32 WriteMask);
    // One target's mask (the decals' G-buffer pass writes the gloss of one and the normal of another).
    void SetColorWriteEnable(u32 RenderTarget, u32 WriteMask);
    void SetCullMode(u32 Mode);
    // Off: what is out of the range of depth is drawn at its ends.
    void SetDepthClip(bool on);
    void EnableScissoring(BOOL bEnable = TRUE);

    // What holds over every pass until it is taken back; then the state is the pass's own again.
    void OverrideScissoring(bool bOverride, BOOL bValue = TRUE);
    // The depth bias shadow casters are drawn with.
    void OverrideDepthBias(bool bOverride, int bias = 0, float slope = 0.f, float clamp = 0.f);
    // Counter-clockwise front faces, each state's cull mode kept: the draws of a mirrored world matrix.
    void OverrideFrontCCW(bool bOverride);
    // The target's alpha gathers how much of what was there the blended draws cover, whatever the passes do with it.
    void OverrideCoverage(bool bOverride);
    bool FrontCCWOverridden() const { return m_bOverrideFrontCCW; }

private:
    struct Device
    {
        template <class Desc>
        static void defaults(Desc& desc) { StateUtils::ResetDescription(desc); }
        template <class Desc>
        static auto make(const Desc& desc) { return StateUtils::MakeState(desc); }
    };

    void PutCoverage();
    void PutDepthBias(int bias, float slope, float clamp);

    EditedState<gvk::RasterizerState, gvk::RasterizerDesc, Device> m_raster;
    EditedState<gvk::DepthStencilState, gvk::DepthStencilDesc, Device> m_depth;
    EditedState<gvk::BlendState, gvk::BlendDesc, Device> m_blend;

    u32 m_uiStencilRef{};
    u32 m_stencil_mark{};
    u32 m_uiAlphaRef{};
    R_constant* m_cAlphaRef{};

    bool m_bOverrideScissoring{};
    BOOL m_bOverrideScissoringValue{};
    bool m_bOverrideDepthBias{};
    int m_iDepthBias{};
    float m_fSlopeDepthBias{};
    float m_fDepthBiasClamp{};
    bool m_bOverrideFrontCCW{};
    bool m_bOverrideCoverage{};

    CBackend& cmd_list;
};
} // namespace xray::render

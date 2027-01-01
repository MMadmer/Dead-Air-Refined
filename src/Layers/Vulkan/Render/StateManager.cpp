#include "stdafx.h"
#include "StateManager.h"

namespace xray::render
{
void CStateManager::Reset()
{
    UnmapConstants();

    m_raster.forget();
    m_depth.forget();
    m_blend.forget();

    m_uiStencilRef = 0;
    m_stencil_mark = 0;
    m_uiAlphaRef = 0;

    m_bOverrideScissoring = false;
    m_bOverrideDepthBias = false;
    m_bOverrideFrontCCW = false;
    m_bOverrideCoverage = false;
}

void CStateManager::OnDeviceDestroy()
{
    Reset();
    m_raster.lose();
    m_depth.lose();
    m_blend.lose();
}

void CStateManager::Apply()
{
    gvk::Context* context = HW.get_context(cmd_list.context_id);

    if (gvk::RasterizerState* raster; m_raster.take(raster))
        context->RSSetState(raster);
    if (gvk::DepthStencilState* depth; m_depth.take(depth))
        context->OMSetDepthStencilState(depth, m_uiStencilRef | m_stencil_mark);
    if (gvk::BlendState* blend; m_blend.take(blend))
    {
        static constexpr float kBlendFactor[4]{};
        context->OMSetBlendState(blend, kBlendFactor, 0xffffffff);
    }
}

void CStateManager::SetRasterizerState(gvk::RasterizerState* state)
{
    m_raster.set(state);

    if (m_bOverrideScissoring)
        EnableScissoring(m_bOverrideScissoringValue);
    if (m_bOverrideDepthBias)
        PutDepthBias(m_iDepthBias, m_fSlopeDepthBias, m_fDepthBiasClamp);
    if (m_bOverrideFrontCCW)
        m_raster.put(m_raster.desc().FrontCounterClockwise, TRUE);
}

void CStateManager::SetBlendState(gvk::BlendState* state)
{
    m_blend.set(state);
    if (m_bOverrideCoverage)
        PutCoverage();
}

void CStateManager::SetStencilRef(u32 ref)
{
    if (m_uiStencilRef == ref)
        return;
    m_uiStencilRef = ref;
    m_depth.touch();
}

void CStateManager::SetStencilMark(u32 mark)
{
    if (m_stencil_mark == mark)
        return;
    m_stencil_mark = mark;
    m_depth.touch();
}

void CStateManager::SetAlphaRef(u32 ref)
{
    if (m_uiAlphaRef == ref)
        return;
    m_uiAlphaRef = ref;
    if (m_cAlphaRef)
        cmd_list.set_c(m_cAlphaRef, (float)m_uiAlphaRef / 255.0f);
}

void CStateManager::BindAlphaRef(R_constant* C)
{
    m_cAlphaRef = C;
    if (m_cAlphaRef)
        cmd_list.set_c(m_cAlphaRef, (float)m_uiAlphaRef / 255.0f);
}

void CStateManager::SetStencil(u32 Enable, u32 Func, u32 Ref, u32 Mask, u32 WriteMask, u32 Fail, u32 Pass, u32 ZFail)
{
    gvk::DepthStencilDesc& desc = m_depth.desc();
    m_depth.put(desc.StencilEnable, Enable ? TRUE : FALSE);
    if (!Enable)
        return;

    SetStencilRef(Ref);
    m_depth.put(desc.StencilReadMask, (u8)Mask);
    m_depth.put(desc.StencilWriteMask, (u8)WriteMask);

    const gvk::ComparisonFunc func = StateUtils::ConvertCmpFunction(gvk::CmpFunc(Func));
    const gvk::StencilOp fail = StateUtils::ConvertStencilOp(gvk::LegacyStencilOp(Fail));
    const gvk::StencilOp pass = StateUtils::ConvertStencilOp(gvk::LegacyStencilOp(Pass));
    const gvk::StencilOp zfail = StateUtils::ConvertStencilOp(gvk::LegacyStencilOp(ZFail));
    for (gvk::DepthStencilOpDesc* face : {&desc.FrontFace, &desc.BackFace})
    {
        m_depth.put(face->StencilFunc, func);
        m_depth.put(face->StencilFailOp, fail);
        m_depth.put(face->StencilPassOp, pass);
        m_depth.put(face->StencilDepthFailOp, zfail);
    }
}

void CStateManager::SetDepthFunc(u32 Func)
{
    m_depth.put(m_depth.desc().DepthFunc, StateUtils::ConvertCmpFunction(gvk::CmpFunc(Func)));
}

void CStateManager::SetDepthEnable(u32 Enable)
{
    m_depth.put(m_depth.desc().DepthEnable, Enable ? TRUE : FALSE);
}

void CStateManager::SetColorWriteEnable(u32 WriteMask)
{
    for (u32 i = 0; i < 4; ++i)
        m_blend.put(m_blend.desc().RenderTarget[i].RenderTargetWriteMask, (u8)WriteMask);
}

void CStateManager::SetColorWriteEnable(u32 RenderTarget, u32 WriteMask)
{
    gvk::BlendDesc& desc = m_blend.desc();
    // Without independent blending every target takes target 0's settings, its mask included: the others copy its
    // blend first.
    if (!desc.IndependentBlendEnable)
    {
        for (u32 i = 1; i < 8; ++i)
        {
            const u8 mask = desc.RenderTarget[i].RenderTargetWriteMask;
            desc.RenderTarget[i] = desc.RenderTarget[0];
            desc.RenderTarget[i].RenderTargetWriteMask = mask;
        }
        m_blend.put(desc.IndependentBlendEnable, TRUE);
    }
    m_blend.put(desc.RenderTarget[RenderTarget].RenderTargetWriteMask, (u8)WriteMask);
}

void CStateManager::SetCullMode(u32 Mode)
{
    m_raster.put(m_raster.desc().CullMode, StateUtils::ConvertCullMode((gvk::LegacyCull)Mode));
}

void CStateManager::SetDepthClip(bool on)
{
    m_raster.put(m_raster.desc().DepthClipEnable, on ? TRUE : FALSE);
}

void CStateManager::EnableScissoring(BOOL bEnable)
{
    m_raster.put(m_raster.desc().ScissorEnable, bEnable);
}

void CStateManager::OverrideScissoring(bool bOverride, BOOL bValue)
{
    m_bOverrideScissoring = bOverride;
    m_bOverrideScissoringValue = bValue;
    EnableScissoring(bOverride ? bValue : m_raster.own_desc().ScissorEnable);
}

void CStateManager::PutDepthBias(int bias, float slope, float clamp)
{
    gvk::RasterizerDesc& desc = m_raster.desc();
    m_raster.put(desc.DepthBias, bias);
    m_raster.put(desc.SlopeScaledDepthBias, slope);
    m_raster.put(desc.DepthBiasClamp, clamp);
}

void CStateManager::OverrideDepthBias(bool bOverride, int bias, float slope, float clamp)
{
    m_bOverrideDepthBias = bOverride;
    m_iDepthBias = bias;
    m_fSlopeDepthBias = slope;
    m_fDepthBiasClamp = clamp;
    if (bOverride)
        PutDepthBias(bias, slope, clamp);
    else
    {
        const gvk::RasterizerDesc own = m_raster.own_desc();
        PutDepthBias(own.DepthBias, own.SlopeScaledDepthBias, own.DepthBiasClamp);
    }
}

// Right for a draw that lays a colour over the target. What only adds light or multiplies counts as a cover of its alpha:
// more than it hides, never less.
void CStateManager::PutCoverage()
{
    gvk::RenderTargetBlendDesc& target = m_blend.desc().RenderTarget[0];
    if (!target.BlendEnable)
        return;
    m_blend.put(target.SrcBlendAlpha, gvk::BLEND_ONE);
    m_blend.put(target.DestBlendAlpha, gvk::BLEND_INV_SRC_ALPHA);
    m_blend.put(target.BlendOpAlpha, gvk::BLEND_OP_ADD);
}

void CStateManager::OverrideCoverage(bool bOverride)
{
    if (m_bOverrideCoverage == bOverride)
        return;
    m_bOverrideCoverage = bOverride;
    if (bOverride)
    {
        PutCoverage();
        return;
    }
    const gvk::RenderTargetBlendDesc own = m_blend.own_desc().RenderTarget[0];
    gvk::RenderTargetBlendDesc& target = m_blend.desc().RenderTarget[0];
    m_blend.put(target.SrcBlendAlpha, own.SrcBlendAlpha);
    m_blend.put(target.DestBlendAlpha, own.DestBlendAlpha);
    m_blend.put(target.BlendOpAlpha, own.BlendOpAlpha);
}

void CStateManager::OverrideFrontCCW(bool bOverride)
{
    if (m_bOverrideFrontCCW == bOverride)
        return;
    m_bOverrideFrontCCW = bOverride;
    m_raster.put(m_raster.desc().FrontCounterClockwise, bOverride ? TRUE : m_raster.own_desc().FrontCounterClockwise);
}
} // namespace xray::render

#include "stdafx.h"
#include "StateCache.h"

namespace xray::render::RENDER_NAMESPACE
{
CStateCache<gvk::RasterizerState, gvk::RasterizerDesc> RSManager;
CStateCache<gvk::DepthStencilState, gvk::DepthStencilDesc> DSSManager;
CStateCache<gvk::BlendState, gvk::BlendDesc> BSManager;

template <class IDeviceState, class StateDecs>
CStateCache<IDeviceState, StateDecs>::CStateCache()
{
    static const int iMasRSStates = 10;
    m_StateArray.reserve(iMasRSStates);
}

template <class IDeviceState, class StateDecs>
CStateCache<IDeviceState, StateDecs>::~CStateCache()
{
    ClearStateArray();
    //	VERIFY(m_StateArray.empty());
}

/*
template <class IDeviceState, class StateDecs>
void
CStateCache<IDeviceState, StateDecs>
::FlushStates()
{
    ClearStateArray();
}
*/

template <class IDeviceState, class StateDecs>
void CStateCache<IDeviceState, StateDecs>::ClearStateArray()
{
    std::unique_lock write(m_lock);
    for (u32 i = 0; i < m_StateArray.size(); ++i)
    {
        _RELEASE(m_StateArray[i].m_pState);
    }

    m_StateArray.clear();
}

template <>
void CStateCache<gvk::RasterizerState, gvk::RasterizerDesc>::CreateState(
    gvk::RasterizerDesc desc, gvk::RasterizerState** ppIState)
{
    CHK_DX(HW.pDevice->CreateRasterizerState(&desc, ppIState));

//	TODO: DX11: Remove this.
#ifdef DEBUG
    Msg("ID3DRasterizerState #%d created.", m_StateArray.size());
#endif //	DEBUG
}

template <>
void CStateCache<gvk::DepthStencilState, gvk::DepthStencilDesc>::CreateState(
    gvk::DepthStencilDesc desc, gvk::DepthStencilState** ppIState)
{
    CHK_DX(HW.pDevice->CreateDepthStencilState(&desc, ppIState));

//	TODO: DX11: Remove this.
#ifdef DEBUG
    Msg("ID3DDepthStencilState #%d created.", m_StateArray.size());
#endif //	DEBUG
}

template <>
void CStateCache<gvk::BlendState, gvk::BlendDesc>::CreateState(gvk::BlendDesc desc, gvk::BlendState** ppIState)
{
    CHK_DX(HW.pDevice->CreateBlendState(&desc, ppIState));

//	TODO: DX11: Remove this.
#ifdef DEBUG
    Msg("ID3DBlendState #%d created.", m_StateArray.size());
#endif //	DEBUG
}

/*
template <>
void
CStateCache<gvk::RasterizerState, gvk::RasterizerDesc>
::ResetDescription( gvk::RasterizerDesc &desc )
{
    ZeroMemory(&desc, sizeof(desc));
    desc.FillMode = gvk::FILL_SOLID;
    desc.CullMode = D3Dxx_CULL_BACK;
    desc.FrontCounterClockwise = FALSE;
    desc.DepthBias = 0;
    desc.DepthBiasClamp = 0.0f;
    desc.SlopeScaledDepthBias = 0.0f;
    desc.DepthClipEnable = TRUE;
    desc.ScissorEnable = FALSE;
    desc.MultisampleEnable = FALSE;
    desc.AntialiasedLineEnable = FALSE;
}

template <>
void
CStateCache<gvk::DepthStencilState, gvk::DepthStencilDesc>
::ResetDescription( gvk::DepthStencilDesc &desc )
{
    ZeroMemory(&desc, sizeof(desc));
    desc.DepthEnable = TRUE;
    desc.DepthWriteMask = gvk::DEPTH_WRITE_MASK_ALL;
    desc.DepthFunc = D3Dxx_COMPARISON_LESS;
    desc.StencilEnable = TRUE;
    desc.StencilReadMask = 0xFF;
    desc.StencilWriteMask = 0xFF;

    desc.FrontFace.StencilFailOp = D3Dxx_STENCIL_OP_KEEP;
    desc.FrontFace.StencilDepthFailOp = D3Dxx_STENCIL_OP_KEEP;
    desc.FrontFace.StencilPassOp = D3Dxx_STENCIL_OP_KEEP;
    desc.FrontFace.StencilFunc = D3Dxx_COMPARISON_ALWAYS;

    desc.BackFace.StencilFailOp = D3Dxx_STENCIL_OP_KEEP;
    desc.BackFace.StencilDepthFailOp = D3Dxx_STENCIL_OP_KEEP;
    desc.BackFace.StencilPassOp = D3Dxx_STENCIL_OP_KEEP;
    desc.BackFace.StencilFunc = D3Dxx_COMPARISON_ALWAYS;
}

template <>
void
CStateCache< gvk::BlendState , gvk::BlendDesc >
::ResetDescription( gvk::BlendDesc &desc )
{
    ZeroMemory(&desc, sizeof(desc));

    desc.AlphaToCoverageEnable = FALSE;
    desc.SrcBlend = D3Dxx_BLEND_ONE;
    desc.DestBlend = D3Dxx_BLEND_ZERO;
    desc.BlendOp = D3Dxx_BLEND_OP_ADD;
    desc.SrcBlendAlpha = D3Dxx_BLEND_ONE;
    desc.DestBlendAlpha = D3Dxx_BLEND_ZERO;
    desc.BlendOpAlpha = D3Dxx_BLEND_OP_ADD;

    for ( int i=0; i<8; ++i)
    {
        desc.BlendEnable[i] = FALSE;
        desc.RenderTargetWriteMask[i] = D3Dxx_COLOR_WRITE_ENABLE_ALL;
    }
}
*/
} // namespace xray::render::RENDER_NAMESPACE

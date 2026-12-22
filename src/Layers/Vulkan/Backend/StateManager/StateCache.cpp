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

//	TODO: Remove this.
#ifdef DEBUG
    Msg("ID3DRasterizerState #%d created.", m_StateArray.size());
#endif //	DEBUG
}

template <>
void CStateCache<gvk::DepthStencilState, gvk::DepthStencilDesc>::CreateState(
    gvk::DepthStencilDesc desc, gvk::DepthStencilState** ppIState)
{
    CHK_DX(HW.pDevice->CreateDepthStencilState(&desc, ppIState));

//	TODO: Remove this.
#ifdef DEBUG
    Msg("ID3DDepthStencilState #%d created.", m_StateArray.size());
#endif //	DEBUG
}

template <>
void CStateCache<gvk::BlendState, gvk::BlendDesc>::CreateState(gvk::BlendDesc desc, gvk::BlendState** ppIState)
{
    CHK_DX(HW.pDevice->CreateBlendState(&desc, ppIState));

//	TODO: Remove this.
#ifdef DEBUG
    Msg("ID3DBlendState #%d created.", m_StateArray.size());
#endif //	DEBUG
}

} // namespace xray::render::RENDER_NAMESPACE

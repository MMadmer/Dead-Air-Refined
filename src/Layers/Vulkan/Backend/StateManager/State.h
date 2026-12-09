#pragma once

#include "SamplerStateCache.h"

namespace xray::render::RENDER_NAMESPACE
{
class SimulatorStates;

class CRenderState
{
    //	Public interface
public:
    CRenderState(); //	These have to be private bu new/xr_delete don't support this
    ~CRenderState();

    static CRenderState* Create(SimulatorStates& state_code);

    //	DX9 unified interface
    HRESULT Apply(CBackend& cmd_list);
    void Release();

    //	DX11 specific
    void UpdateStencilRef(u32 Ref) { m_uiStencilRef = Ref; }
    void UpdateAlphaRef(u32 Ref) { m_uiAlphaRef = Ref; }
    //	User restricted interface
private:
    typedef CSamplerStateCache::HArray tSamplerHArray;

private:
    static void InitSamplers(tSamplerHArray& SamplerArray, SimulatorStates& state_code, int iBaseSamplerIndex);

private:
    //	All states are supposed to live along all application lifetime
    gvk::RasterizerState* m_pRasterizerState{ nullptr }; //	Weak link
    gvk::DepthStencilState* m_pDepthStencilState{ nullptr }; //	Weak link
    gvk::BlendState* m_pBlendState{ nullptr }; //	Weak link

    tSamplerHArray m_VSSamplers;
    tSamplerHArray m_PSSamplers;
    tSamplerHArray m_GSSamplers;
    tSamplerHArray m_CSSamplers;
    tSamplerHArray m_HSSamplers;
    tSamplerHArray m_DSSamplers;

    u32 m_uiStencilRef{ u32(-1) };
    u32 m_uiAlphaRef{ 0 };

    //	Private data
private:
};
} // namespace xray::render::RENDER_NAMESPACE

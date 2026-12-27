#pragma once

#include "Layers/Vulkan/Backend/StateManager/SamplerStateCache.h"

namespace xray::render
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
    void Apply(CBackend& cmd_list);
    // What a dispatch reads of it: the samplers of the compute stage.
    void ApplyCompute(CBackend& cmd_list);
    void Release();
    const CSamplerStateCache::HArray& samplers(gvk::Stage stage) const { return m_samplers[u32(stage)]; }

    void UpdateStencilRef(u32 Ref) { m_uiStencilRef = Ref; }
    void UpdateAlphaRef(u32 Ref) { m_uiAlphaRef = Ref; }
    //	User restricted interface
private:
    using tSamplerHArray = CSamplerStateCache::HArray;

private:
    static void InitSamplers(tSamplerHArray& SamplerArray, SimulatorStates& state_code, int iBaseSamplerIndex);

private:
    //	All states are supposed to live along all application lifetime
    gvk::RasterizerState* m_pRasterizerState{ nullptr }; //	Weak link
    gvk::DepthStencilState* m_pDepthStencilState{ nullptr }; //	Weak link
    gvk::BlendState* m_pBlendState{ nullptr }; //	Weak link

    tSamplerHArray m_samplers[u32(gvk::Stage::Count)];

    u32 m_uiStencilRef{ u32(-1) };
    u32 m_uiAlphaRef{ 0 };

    //	Private data
private:
};
} // namespace xray::render

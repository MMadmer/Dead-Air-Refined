#include "stdafx.h"
#include "State.h"
#include "Layers/Vulkan/Backend/StateUtils.h"

namespace xray::render
{
CRenderState::CRenderState()
{
}

CRenderState::~CRenderState()
{
    //	m_pRasterizerState is a weak link
    //	m_pDepthStencilState is a weak link
    //	m_pBlendState is a weak link
}

CRenderState* CRenderState::Create(SimulatorStates& state_code)
{
    CRenderState* pState = xr_new<CRenderState>();

    state_code.UpdateState(*pState);

    const auto described = [&state_code](auto desc) {
        StateUtils::ResetDescription(desc);
        state_code.UpdateDesc(desc);
        return desc;
    };
    pState->m_pRasterizerState = StateUtils::MakeState(described(gvk::RasterizerDesc{}));
    pState->m_pDepthStencilState = StateUtils::MakeState(described(gvk::DepthStencilDesc{}));
    pState->m_pBlendState = StateUtils::MakeState(described(gvk::BlendDesc{}));

    //	Create samplers here
    for (const u32 first : {CTexture::rstPixel, CTexture::rstVertex, CTexture::rstGeometry, CTexture::rstHull,
             CTexture::rstDomain, CTexture::rstCompute})
        InitSamplers(pState->m_samplers[u32(CTexture::slot_of(first).stage)], state_code, first);

    return pState;
}

void CRenderState::Apply(CBackend& cmd_list)
{
    VERIFY(m_pRasterizerState);
    cmd_list.StateManager.SetRasterizerState(m_pRasterizerState);
    VERIFY(m_pDepthStencilState);
    cmd_list.StateManager.SetDepthStencilState(m_pDepthStencilState);
    if (m_uiStencilRef != -1)
        cmd_list.StateManager.SetStencilRef(m_uiStencilRef);
    VERIFY(m_pBlendState);
    cmd_list.StateManager.SetBlendState(m_pBlendState);
    cmd_list.StateManager.SetAlphaRef(m_uiAlphaRef);

    for (const gvk::Stage stage : {gvk::Stage::VS, gvk::Stage::PS, gvk::Stage::GS, gvk::Stage::HS, gvk::Stage::DS})
        cmd_list.set_Samplers(stage, m_samplers[u32(stage)]);
}

void CRenderState::ApplyCompute(CBackend& cmd_list)
{
    cmd_list.set_Samplers(gvk::Stage::CS, m_samplers[u32(gvk::Stage::CS)]);
}

void CRenderState::Release()
{
    CRenderState* pState = this;
    xr_delete/*<CRenderState>*/(pState);
}

void CRenderState::InitSamplers(tSamplerHArray& SamplerArray, SimulatorStates& state_code, int iBaseSamplerIndex)
{
    gvk::SamplerDesc descArray[gvk::COMMONSHADER_SAMPLER_SLOT_COUNT];
    bool SamplerUsed[gvk::COMMONSHADER_SAMPLER_SLOT_COUNT];

    for (int i = 0; i < gvk::COMMONSHADER_SAMPLER_SLOT_COUNT; ++i)
    {
        SamplerUsed[i] = false;
        StateUtils::ResetDescription(descArray[i]);
    }

    state_code.UpdateDesc(descArray, SamplerUsed, iBaseSamplerIndex);

    int iMaxSampler = gvk::COMMONSHADER_SAMPLER_SLOT_COUNT - 1;
    for (; iMaxSampler > -1; --iMaxSampler)
    {
        if (SamplerUsed[iMaxSampler])
            break;
    }

    if (iMaxSampler > -1)
    {
        SamplerArray.reserve(iMaxSampler + 1);
        for (int i = 0; i <= iMaxSampler; ++i)
        {
            if (SamplerUsed[i])
                SamplerArray.push_back(SSManager.GetState(descArray[i]));
            else
                SamplerArray.push_back(u32(CSamplerStateCache::hInvalidHandle));
        }
    }
}
} // namespace xray::render

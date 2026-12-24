#include "stdafx.h"
#include "SamplerStateCache.h"
#include "Layers/Vulkan/Backend/StateUtils.h"

namespace xray::render
{
using StateUtils::operator==;

CSamplerStateCache SSManager;

CSamplerStateCache::CSamplerStateCache() : m_uiMaxAnisotropy(1), m_uiMipLODBias(0.0f)
{
    // Far above the states a level uses: the parallel contexts index this array while a shader
    // created during the frame adds to it, and growing it would move it from under them.
    static const int iMaxRSStates = 256;
    m_StateArray.reserve(iMaxRSStates);
}

CSamplerStateCache::~CSamplerStateCache() { ClearStateArray(); }
CSamplerStateCache::SHandle CSamplerStateCache::GetState(gvk::SamplerDesc& desc)
{
    SHandle hResult;

    //	MaxAnisitropy is reset by ValidateState if not aplicable
    //	to the filter mode used.
    desc.MaxAnisotropy = m_uiMaxAnisotropy;
    // RZ
    desc.MipLODBias = m_uiMipLODBias;

    StateUtils::ValidateState(desc);

    u32 crc = StateUtils::GetHash(desc);

    hResult = FindState(desc, crc);

    if (hResult == hInvalidHandle)
    {
        StateRecord rec{};
        rec.m_crc = crc;
        rec.m_desc = desc;
        CreateState(desc, &rec.m_pState);
        CreateSceneState(rec);
        hResult = m_StateArray.size();
        m_StateArray.push_back(rec);
    }

    return hResult;
}

void CSamplerStateCache::CreateState(StateDecs desc, IDeviceState** ppIState)
{
    CHK_DX(HW.pDevice->CreateSamplerState(&desc, ppIState));
}

void CSamplerStateCache::CreateSceneState(StateRecord& rec)
{
    _RELEASE(rec.m_pSceneState);
    if (m_fSceneMipBias == 0.f && m_uiSceneMinAniso <= m_uiMaxAnisotropy)
        return;

    StateDecs desc = rec.m_desc;
    desc.MipLODBias = m_uiMipLODBias + m_fSceneMipBias;
    // ValidateState drops the anisotropy again where the filter does not use it.
    desc.MaxAnisotropy = std::max(m_uiMaxAnisotropy, m_uiSceneMinAniso);
    StateUtils::ValidateState(desc);
    CreateState(desc, &rec.m_pSceneState);
}

void CSamplerStateCache::SetSceneMipBias(float extraBias, u32 minAniso)
{
    clamp(minAniso, 0u, 16u);
    if (m_fSceneMipBias == extraBias && m_uiSceneMinAniso == minAniso)
        return;

    m_fSceneMipBias = extraBias;
    m_uiSceneMinAniso = minAniso;
    for (StateRecord& rec : m_StateArray)
        CreateSceneState(rec);
}

void CSamplerStateCache::UseSceneBias(u32 contextId, bool use)
{
    VERIFY(contextId < R__NUM_CONTEXTS);
    m_bSceneBias[contextId] = use;
}

CSamplerStateCache::SHandle CSamplerStateCache::FindState(const StateDecs& desc, u32 StateCRC)
{
    u32 res = 0xffffffff;
    u32 i = 0;
    while (i < m_StateArray.size())
    {
        if (m_StateArray[i].m_crc == StateCRC)
        {
            if (m_StateArray[i].m_desc == desc)
            // return i;
            //	TEST
            {
                res = i;
                break;
            }
        }
        i++;
    }

    return res != 0xffffffff ? i : (u32)hInvalidHandle;
}

void CSamplerStateCache::ClearStateArray()
{
    for (u32 i = 0; i < m_StateArray.size(); ++i)
    {
        _RELEASE(m_StateArray[i].m_pState);
        _RELEASE(m_StateArray[i].m_pSceneState);
    }

    m_StateArray.clear();
}

gvk::SamplerState* CSamplerStateCache::state(u32 contextId, SHandle handle) const
{
    VERIFY(contextId < R__NUM_CONTEXTS);
    if (handle == hInvalidHandle)
        return nullptr;
    VERIFY(handle < m_StateArray.size());
    const StateRecord& rec = m_StateArray[handle];
    return m_bSceneBias[contextId] && rec.m_pSceneState ? rec.m_pSceneState : rec.m_pState;
}

void CSamplerStateCache::SetMaxAnisotropy(u32 uiMaxAniso)
{
    clamp(uiMaxAniso, (u32)1, (u32)16);

    if (m_uiMaxAnisotropy == uiMaxAniso)
        return;

    m_uiMaxAnisotropy = uiMaxAniso;

    for (u32 i = 0; i < m_StateArray.size(); ++i)
    {
        StateRecord& rec = m_StateArray[i];
        StateDecs desc = rec.m_desc;

        //	MaxAnisitropy is reset by ValidateState if not aplicable
        //	to the filter mode used.
        //	Reason: all checks for aniso applicability are done
        //	in ValidateState.
        desc.MaxAnisotropy = m_uiMaxAnisotropy;
        StateUtils::ValidateState(desc);

        //	This can cause fragmentation if called too often
        rec.m_pState->Release();
        CreateState(desc, &rec.m_pState);
        rec.m_desc = desc;
        CreateSceneState(rec);
    }
}

void CSamplerStateCache::SetMipLODBias(float uiMipLODBias)
{
    if (m_uiMipLODBias == uiMipLODBias)
        return;

    m_uiMipLODBias = uiMipLODBias;

    for (u32 i = 0; i < m_StateArray.size(); ++i)
    {
        StateRecord& rec = m_StateArray[i];
        StateDecs desc = rec.m_desc;

        desc.MipLODBias = m_uiMipLODBias;
        StateUtils::ValidateState(desc);

        // This can cause fragmentation if called too often
        rec.m_pState->Release();
        CreateState(desc, &rec.m_pState);
        rec.m_desc = desc;
        CreateSceneState(rec);
    }
}
} // namespace xray::render

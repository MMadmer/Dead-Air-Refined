#pragma once
#include "Layers/Vulkan/Backend/StateUtils.h"

namespace xray::render::RENDER_NAMESPACE
{
using StateUtils::operator==;

template <class IDeviceState, class StateDecs>
IDeviceState* CStateCache<IDeviceState, StateDecs>::GetState(SimulatorStates& state_code)
{
    StateDecs desc;
    StateUtils::ResetDescription(desc);
    state_code.UpdateDesc(desc);

    return GetState(desc);

}

template <class IDeviceState, class StateDecs>
IDeviceState* CStateCache<IDeviceState, StateDecs>::GetState(StateDecs& desc)
{
    StateUtils::ValidateState(desc);

    const u32 crc = StateUtils::GetHash(desc);

    {
        std::shared_lock read(m_lock);
        if (IDeviceState* found = FindState(desc, crc))
            return found;
    }

    std::unique_lock write(m_lock);
    // Another context may have created it between the two locks.
    if (IDeviceState* found = FindState(desc, crc))
        return found;

    StateRecord rec;
    rec.m_crc = crc;
    CreateState(desc, &rec.m_pState);
    m_StateArray.push_back(rec);
    return rec.m_pState;
}

template <class IDeviceState, class StateDecs>
IDeviceState* CStateCache<IDeviceState, StateDecs>::FindState(const StateDecs& desc, u32 StateCRC)
{
    u32 res = 0xffffffff;
    for (u32 i = 0; i < m_StateArray.size(); ++i)
    {
        if (m_StateArray[i].m_crc == StateCRC)
        {
            StateDecs descCandidate;
            m_StateArray[i].m_pState->GetDesc(&descCandidate);
            // if ( !memcmp(&descCandidate, &desc, sizeof(desc)) )
            if (descCandidate == desc)
            // break;
            //	TEST
            {
                res = i;
                break;
            }
        }
    }

    if (res != 0xffffffff)
        return m_StateArray[res].m_pState;
    else
        return nullptr;
}
} // namespace xray::render::RENDER_NAMESPACE

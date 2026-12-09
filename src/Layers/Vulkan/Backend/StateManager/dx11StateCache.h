#pragma once

#include <shared_mutex>

namespace xray::render::RENDER_NAMESPACE
{
template <class IDeviceState, class StateDecs>
class dx11StateCache
{
    //	Public interface
public:
    dx11StateCache();
    ~dx11StateCache();

    void ClearStateArray();

    IDeviceState* GetState(SimulatorStates& state_code);
    IDeviceState* GetState(StateDecs& desc);
    //	Can be called on device destruction only!
    //	dx11State holds weak links on manager's states and
    //	won't understand that state was destroyed
    // void	FlushStates();
    //	Private functionality

    //	Private declarations
private:
    struct StateRecord
    {
        u32 m_crc;
        IDeviceState* m_pState;
    };

private:
    void CreateState(StateDecs desc, IDeviceState** ppIState);
    IDeviceState* FindState(const StateDecs& desc, u32 StateCRC);

    //	Private data
private:
    //	This must be cleared on device destroy
    xr_vector<StateRecord> m_StateArray;
    // The parallel contexts share the cache: a miss on one grows the array under another one's search.
    std::shared_mutex m_lock;
};

extern dx11StateCache<gvk::RasterizerState, gvk::RasterizerDesc> RSManager;
extern dx11StateCache<gvk::DepthStencilState, gvk::DepthStencilDesc> DSSManager;
extern dx11StateCache<gvk::BlendState, gvk::BlendDesc> BSManager;
} // namespace xray::render::RENDER_NAMESPACE

#include "dx11StateCacheImpl.h"

#include "stdafx.h"
#include "r__sync_point.h"

#include "QueryHelper.h"
#include "Layers/Vulkan/Backend/dx11Native.h"

namespace xray::render::RENDER_NAMESPACE
{
void R_sync_point::Create()
{
    for (u32 i = 0; i < HW.Caps.iGPUNum; ++i)
        R_CHK(CreateQuery((gvk::Query**)&q_sync_point[i], gvk::QUERY_EVENT));
    // Prevent error on first get data
    CHK_DX(EndQuery((gvk::Query*)q_sync_point[0]));
}

void R_sync_point::Destroy()
{
    for (u32 i = 0; i < HW.Caps.iGPUNum; ++i)
        R_CHK(ReleaseQuery((gvk::Query*)q_sync_point[i]));
}

bool R_sync_point::Wait(u32 wait_sleep, u64 timeout)
{
    ZoneScoped;
    // The thread sleeps on the GPU's timeline: a polling core takes power a laptop's GPU shares.
    if (xrvk::WaitQuery(HW.get_context(CHW::IMM_CTX_ID), (gvk::Query*)q_sync_point[q_sync_count], u32(timeout)))
        return true;
    CTimer T;
    T.Start();
    BOOL result = FALSE;
    HRESULT hr = S_FALSE;
    while ((hr = GetData((gvk::Query*)q_sync_point[q_sync_count], &result, sizeof(result))) == S_FALSE)
    {
        if (!SwitchToThread())
            Sleep(wait_sleep);
        if (T.GetElapsed_ms() > timeout)
        {
            result = FALSE;
            break;
        }
    }
    return result;
}

void R_sync_point::End()
{
    q_sync_count = (q_sync_count + 1) % HW.Caps.iGPUNum;
    CHK_DX(EndQuery((gvk::Query*)q_sync_point[q_sync_count]));
}
} // namespace xray::render::RENDER_NAMESPACE

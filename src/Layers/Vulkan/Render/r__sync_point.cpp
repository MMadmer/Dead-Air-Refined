#include "stdafx.h"
#include "r__sync_point.h"

#include "Layers/Vulkan/Core/gvk_commands.h"
#include "xrCore/Platform/Thread.h"

#include <chrono>
#include <thread>

namespace xray::render
{
void R_sync_point::Create()
{
    const gvk::QueryDesc desc{gvk::QUERY_EVENT};
    R_CHK(HW.pDevice->CreateQuery(&desc, &m_query));
    // The first wait comes before the first frame's end.
    End();
}

void R_sync_point::Destroy()
{
    _RELEASE(m_query);
}

bool R_sync_point::Wait(const u32 wait_sleep, const u32 timeout)
{
    gvk::Context* context = HW.get_context(CHW::IMM_CTX_ID);
    // The thread sleeps on the GPU's timeline: a polling core takes power a laptop's GPU shares.
    if (gvk::WaitQuery(context, m_query, timeout))
        return true;
    CTimer waited;
    waited.Start();
    for (;;)
    {
        BOOL passed = FALSE;
        if (context->GetData(m_query, &passed, sizeof(passed), 0) != gvk::Result::NotReady)
            return passed;
        if (!Platform::yield())
            std::this_thread::sleep_for(std::chrono::milliseconds(wait_sleep));
        if (waited.GetElapsed_ms() > timeout)
            return false;
    }
}

void R_sync_point::End()
{
    HW.get_context(CHW::IMM_CTX_ID)->End(m_query);
}
} // namespace xray::render

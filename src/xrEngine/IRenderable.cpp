#include "stdafx.h"

#include "IRenderable.h"
#include "Render.h"
#include "device.h"

#include "xrCDB/ISpatial.h"

std::span<const ScenePart> SceneProxy::ask(IRenderable& object)
{
    const u32 now = Device.dwFrame << 1;
    u32 state = told.load(std::memory_order_acquire);
    if ((state & ~1u) != now && told.compare_exchange_strong(state, now | 1, std::memory_order_acquire))
    {
        parts.clear();
        object.renderable_Parts(parts);
        told.store(now, std::memory_order_release);
        told.notify_all();
        return parts.all();
    }
    for (; state != now; state = told.load(std::memory_order_acquire))
        told.wait(state, std::memory_order_acquire);
    return parts.all();
}

std::span<const ScenePart> SceneProxy::draw(IRenderable& object)
{
    const auto shown = ask(object);
    if (drawn.load(std::memory_order_relaxed) != Device.dwFrame && drawn.exchange(Device.dwFrame) != Device.dwFrame)
    {
        for (const ScenePart& part : shown)
            part.owner->renderable_Drawn();
    }
    return shown;
}

extern std::atomic<bool> g_bRendering;
RenderData::~RenderData()
{
    VERIFY(!g_bRendering);
    GEnv.Render->model_Delete(visual);
    if (pROS)
        GEnv.Render->ros_destroy(pROS);
}

IRender_ObjectSpecific* RenderData::ros(IRenderable& owner)
{
    if (!pROS && pROS_Allowed)
        pROS = GEnv.Render->ros_create(&owner);
    return pROS;
}

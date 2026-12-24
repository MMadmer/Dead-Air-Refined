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

RenderableBase::RenderableBase()
{
    renderable.xform.identity();
    renderable.visual = nullptr;
    renderable.pROS = nullptr;
    renderable.pROS_Allowed = true;
    ISpatial* self = smart_cast<ISpatial*>(this);
    if (self)
        self->GetSpatialData().type |= STYPE_RENDERABLE;
}

extern std::atomic<bool> g_bRendering;
RenderableBase::~RenderableBase()
{
    VERIFY(!g_bRendering);
    GEnv.Render->model_Delete(renderable.visual);
    if (renderable.pROS)
        GEnv.Render->ros_destroy(renderable.pROS);
    renderable.visual = nullptr;
    renderable.pROS = nullptr;
}

IRender_ObjectSpecific* RenderableBase::renderable_ROS()
{
    if (!renderable.pROS && renderable.pROS_Allowed)
        renderable.pROS = GEnv.Render->ros_create(this);
    return renderable.pROS;
}

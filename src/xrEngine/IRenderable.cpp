#include "stdafx.h"
#include <atomic>

#include "IRenderable.h"
#include "Render.h"

#include "xrCDB/ISpatial.h"

RenderableBase::RenderableBase()
{
    renderable.xform.identity();
    renderable.visual = nullptr;
    renderable.pROS = nullptr;
    renderable.pROS_Allowed = true;
    renderable.invisible = false;
    renderable.hud = false;
    ISpatial* self = dynamic_cast<ISpatial*>(this);
    if (self)
        self->GetSpatialData().type |= STYPE_RENDERABLE;
}

extern ENGINE_API std::atomic<bool> g_bRendering;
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

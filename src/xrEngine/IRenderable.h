#pragma once

class IRenderVisual;
class IRender_ObjectSpecific;

extern ENGINE_API float psHUD_FOV;
extern ENGINE_API float psHUD_FOV_def;

//////////////////////////////////////////////////////////////////////////
// definition ("Renderable")

class RenderData
{
public:
    Fmatrix xform;
    IRenderVisual* visual;
    IRender_ObjectSpecific* pROS;
    bool pROS_Allowed;
    bool invisible; // object should be invisible on the scene graph
    bool hud; // At the current moment, object is being rendered on HUD
};

class XR_NOVTABLE IRenderable
{
public:
    virtual ~IRenderable() = 0;
    virtual RenderData& GetRenderData() = 0;
    virtual void renderable_Render(u32 context_id, IRenderable* root) = 0;
    virtual IRender_ObjectSpecific* renderable_ROS() = 0;
    virtual bool renderable_ShadowGenerate() = 0;
    virtual bool renderable_ShadowReceive() = 0;
    virtual bool renderable_Invisible() = 0;
    virtual void renderable_Invisible(bool value) = 0;
    virtual bool renderable_HUD() = 0;
    virtual void renderable_HUD(bool value) = 0;
    // What renderable_Render draws besides the object's own visual, with its world transform: the weapon in a
    // character's hands, its gear (the ray traced scene takes them with their carrier, render-features/raytracing.md 3.15).
    virtual void renderable_Attachments(xr_vector<std::pair<IRenderVisual*, Fmatrix>>& out) { out.clear(); }
};

inline IRenderable::~IRenderable() = default;

// XXX: can't be NOVTABLE because of dynamic_cast in the constructor.. Fix some day
class ENGINE_API /*XR_NOVTABLE*/ RenderableBase : public virtual IRenderable
{
public:
    RenderData renderable;

public:
    RenderableBase();
    virtual ~RenderableBase();
    virtual RenderData& GetRenderData() override final { return renderable; }
    virtual IRender_ObjectSpecific* renderable_ROS() override final;
    virtual bool renderable_ShadowGenerate() override { return false; }
    virtual bool renderable_ShadowReceive() override { return false; }
    bool renderable_Invisible() override { return renderable.invisible; }
    void renderable_Invisible(bool value) override { renderable.invisible = value; }
    bool renderable_HUD() override { return renderable.hud; }
    void renderable_HUD(bool value) override { renderable.hud = value; }
};

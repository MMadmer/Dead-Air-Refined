#pragma once

#include <atomic>
#include <span>

class IRenderable;
class IRenderVisual;
class IRender_ObjectSpecific;

extern float psHUD_FOV;
extern float psHUD_FOV_def;
// What a scene frames the hands by in the place of the setting; 0 without one.
extern float g_scene_hud_fov;
inline float HandsFovSetting() { return g_scene_hud_fov > 0.f ? g_scene_hud_fov : psHUD_FOV_def; }

//////////////////////////////////////////////////////////////////////////
// definition ("Renderable")

// One visual an object shows, where it stands.
struct ScenePart
{
    enum Flags : u32
    {
        Ghost = 1 << 0, // casts its shadow and is not seen
        Unshadowed = 1 << 1, // is seen and casts none
        Hands = 1 << 2, // of the first person's hands: seen through their own projection and depth
        EyesShut = 1 << 3, // its eyes return no light of a lamp
    };
    IRenderVisual* visual;
    IRenderable* owner; // hears that it was drawn
    Fmatrix xform;
    u32 flags;
};

class SceneParts
{
    xr_vector<ScenePart> parts;

public:
    void add(IRenderable& owner, IRenderVisual* visual, const Fmatrix& xform, u32 flags = 0)
    {
        if (visual)
            parts.push_back({ visual, &owner, xform, flags });
    }
    bool shows(const IRenderVisual* visual) const
    {
        return std::any_of(parts.begin(), parts.end(), [visual](const ScenePart& part) { return part.visual == visual; });
    }
    void clear() { parts.clear(); }
    // Gives every part another place: place(xform).
    template <typename Place>
    void place(Place&& to)
    {
        for (ScenePart& part : parts)
            to(part.xform);
    }
    std::span<const ScenePart> all() const { return parts; }
};

// What an object shows in a frame. It tells it once, to whoever asks first - a view that reaches it, the rays' scene -
// and every other view reads what was told.
class SceneProxy
{
    SceneParts parts;
    std::atomic<u32> told{ u32(-2) }; // the frame twice over, odd while the object is telling
    std::atomic<u32> drawn{ u32(-1) }; // the frame

public:
    std::span<const ScenePart> ask(IRenderable& object);
    // The same for a view that draws it: the owners of the parts hear of the first one of the frame.
    std::span<const ScenePart> draw(IRenderable& object);
};

class RenderData
{
public:
    Fmatrix xform{ Fidentity };
    IRenderVisual* visual{};
    IRender_ObjectSpecific* pROS{};
    bool pROS_Allowed{ true };
    u8 mark{}; // SceneMark (Accessibility.h): the colour of its own it is drawn in, when the player has asked for them
    SceneProxy proxy;

    RenderData() = default;
    ~RenderData();
    IRender_ObjectSpecific* ros(IRenderable& owner);
};

class XR_NOVTABLE IRenderable
{
public:
    virtual ~IRenderable() = 0;
    virtual RenderData& GetRenderData() = 0;
    // Tells what it shows this frame, brought up to the frame. One thread asks an object, and others may be asking other
    // objects meanwhile (SceneProxy).
    virtual void renderable_Parts(SceneParts& parts) = 0;
    // A view draws a part of it this frame; once a frame for all the views.
    virtual void renderable_Drawn() {}
    virtual IRender_ObjectSpecific* renderable_ROS() = 0;
    virtual bool renderable_ShadowGenerate() = 0;
    virtual bool renderable_ShadowReceive() = 0;
};

inline IRenderable::~IRenderable() = default;

// What is seen, over the interface it shows (SpatialOf).
template <std::derived_from<IRenderable> Interface>
class XR_NOVTABLE RenderableOf : public Interface
{
public:
    RenderData renderable;

    using Interface::Interface;

    RenderData& GetRenderData() final { return renderable; }
    IRender_ObjectSpecific* renderable_ROS() final { return renderable.ros(*this); }
    bool renderable_ShadowGenerate() override { return false; }
    bool renderable_ShadowReceive() override { return false; }
};

using RenderableBase = RenderableOf<IRenderable>;

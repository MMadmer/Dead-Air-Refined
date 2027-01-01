#pragma once

#include <functional>
#include <span>

#include "xrEngine/Engine.h"
#include "xrCDB/Frustum.h"
#include "xrCDB/ISpatial.h"
#include "vis_common.h"
#include "Include/xrRender/FactoryPtr.h"
#include "xrCore/xr_resource.h"

// refs
class IRenderable;
struct FSlideWindowItem;

// fwd. decl.
struct SDL_Window;
struct SPPInfo;
class IRenderVisual;
class IKinematics;
class IGameFont;
class IPerformanceAlert;
struct Fbox2;
struct Fcolor;
class IReader;
class CMemoryWriter;
namespace effects
{
class Show;
}
namespace xray::load
{
class Graph;
}
namespace Assets
{
struct Order;
struct Ticket;
} // namespace Assets

// A light seen from so far away that nothing it lights is.
struct FarLight
{
    Fvector place;
    float radius; // metres
    Fvector color; // as bright as a display shows it, 0..1
    Fvector across{}, along{}; // of a patch that lies on the ground; else it faces the eye
};

extern const float fLightSmoothFactor;
//////////////////////////////////////////////////////////////////////////
// definition (Dynamic Light)
class IRender_Light : public xr_resource
{
public:
    enum LT
    {
        DIRECT = 0,
        POINT = 1,
        SPOT = 2,
        OMNIPART = 3,
        REFLECTED = 4,
    };

public:
    virtual void set_type(LT type) = 0;
    virtual void set_active(bool) = 0;
    virtual bool get_active() = 0;
    virtual void set_shadow(bool) = 0;
    virtual void set_volumetric(bool) = 0;
    virtual void set_volumetric_quality(float) = 0;
    virtual void set_volumetric_intensity(float) = 0;
    virtual void set_volumetric_distance(float) = 0;
    virtual void set_indirect(bool){};
    virtual void set_position(const Fvector& P) = 0;
    virtual void set_rotation(const Fvector& D, const Fvector& R) = 0;
    virtual void set_cone(float angle) = 0;
    virtual void set_range(float R) = 0;
    virtual void set_virtual_size(float R) = 0;
    virtual void set_texture(pcstr name) = 0;
    virtual void set_color(const Fcolor& C) = 0;
    virtual void set_color(float r, float g, float b) = 0;
    virtual void set_hud_mode(bool b) = 0;
    virtual bool get_hud_mode() = 0;
    // Light that r__light_shadow_budget never demotes and that costs no budget slot
    // (the actor's torch). Not pure: renderers without the budget ignore it.
    virtual void set_never_demote(bool) {}
    ~IRender_Light() override;
};
struct resptrcode_light : public resptr_base<IRender_Light>
{
    void destroy() { _set(nullptr); }
};
using ref_light = resptr_core<IRender_Light, resptrcode_light>;

//////////////////////////////////////////////////////////////////////////
// definition (Per-object render-specific data)
class IRender_ObjectSpecific
{
public:
    enum mode
    {
        TRACE_LIGHTS = (1 << 0),
        TRACE_SUN = (1 << 1),
        TRACE_HEMI = (1 << 2),
        TRACE_ALL = (TRACE_LIGHTS | TRACE_SUN | TRACE_HEMI),
    };

public:
    virtual void force_mode(u32 mode) = 0;
    virtual float get_luminocity() = 0;
    virtual float get_luminocity_hemi() = 0;
    virtual float* get_luminocity_hemi_cube() = 0;

    virtual ~IRender_ObjectSpecific(){};
};

struct xrImTextureData
{
    ImTextureID texture{};
    Fvector2 size{};
};

enum class DeviceState
{
    Normal = 0,
    Lost,
    NeedReset, // the output no longer fits the display
};

class IRender
{
public:
    enum ScreenshotMode : u32
    {
        SM_NORMAL = 0, // jpeg, name ignored
        SM_FOR_CUBEMAP = 1, // tga, name used as postfix
        SM_FOR_GAMESAVE = 2, // dds/dxt1,name used as full-path
        SM_FOR_LEVELMAP = 3, // tga, name used as postfix (level_name)
        SM_PHOTO = 4, // jpeg of the best quality, cut to the frame of the photo mode; the name of the file in $screenshots$
    };

    enum RenderContext
    {
        NoContext = -1,
        PrimaryContext,
        HelperContext
    };

    struct RenderStatistics
    {
        CStatTimer Culling; // portal traversal, frustum culling, the objects telling what they show
        CStatTimer Primitives; // actual primitive rendering
        CStatTimer WaitS; // ...frame-limit sync
        CStatTimer RenderTargets; // ...render-targets
        CStatTimer DetailVisibility; // ...details visibility detection
        CStatTimer DetailRender; // ...details rendering
        CStatTimer DetailCache; // ...details slot cache access
        u32 DetailCount; // ...number of DT-elements
        CStatTimer Wallmarks; // ...wallmark sorting, rendering
        u32 StaticWMCount; // ...number of static wallmark
        u32 DynamicWMCount; // ...number of dynamic wallmark
        u32 WMTriCount; // ...number of wallmark tri
        CStatTimer HUD; // ...hud rendering
        CStatTimer Glows; // ...glows vis-testing,sorting,render
        CStatTimer Lights; // ...d-lights building/rendering
        CStatTimer Projectors; // ...projectors building
        CStatTimer ShadowsCalc; // ...shadows building
        CStatTimer ShadowsRender; // ...shadows render
        u32 LampsTested; // against the depth of the frames before
        u32 LampsHidden;

        void FrameStart()
        {
            Culling.FrameStart();
            Primitives.FrameStart();
            WaitS.FrameStart();
            RenderTargets.FrameStart();
            DetailVisibility.FrameStart();
            DetailRender.FrameStart();
            DetailCache.FrameStart();
            DetailCount = 0;
            Wallmarks.FrameStart();
            StaticWMCount = 0;
            DynamicWMCount = 0;
            WMTriCount = 0;
            HUD.FrameStart();
            Glows.FrameStart();
            Lights.FrameStart();
            Projectors.FrameStart();
            ShadowsCalc.FrameStart();
            ShadowsRender.FrameStart();
            LampsTested = 0;
            LampsHidden = 0;
        }

        void FrameEnd()
        {
            Culling.FrameEnd();
            Primitives.FrameEnd();
            WaitS.FrameEnd();
            RenderTargets.FrameEnd();
            DetailVisibility.FrameEnd();
            DetailRender.FrameEnd();
            DetailCache.FrameEnd();
            Wallmarks.FrameEnd();
            HUD.FrameEnd();
            Glows.FrameEnd();
            Lights.FrameEnd();
            Projectors.FrameEnd();
            ShadowsCalc.FrameEnd();
            ShadowsRender.FrameEnd();
        }
    };

public:
    // options
    bool m_hq_skinning;
    bool m_skinning; // the vertex shaders being made take a skeleton's vertex
    u32 m_SMAPSize;

    // data
    CFrustum ViewBase;

public:
    virtual bool is_sun_static() = 0;

    // Loading / Unloading
    virtual void create() = 0;
    virtual void destroy() = 0;
    virtual void reset_begin() = 0;
    virtual void reset_end() = 0;

    // Adds the renderer's steps to a level's loading (xrEngine/Load/LoadGraph.h). After LEVEL_SHADERS the level's models may
    // be announced. From LEVEL_STANDS on the level's static collision is the one the level keeps - the trees that stand for
    // others are in it - and Environment().level_trees are the level's.
    static constexpr pcstr LEVEL_SHADERS = "the shaders";
    static constexpr pcstr LEVEL_STANDS = "the trees' collision";
    virtual void level_Load(xray::load::Graph& load) = 0;
    // Of a loading that was left half way it takes what there is.
    virtual void level_Unload() = 0;

    void shader_option_skinning(bool on) { m_skinning = on; }
    // True: `result` is the shader.
    virtual bool shader_compile(pcstr name, IReader* fs, pcstr pFunctionName, pcstr pTarget, u32 Flags,
        void*& result, u32& settings) = 0;

    // Information
    virtual void DumpStatistics(IGameFont& font, IPerformanceAlert* alert) = 0;

    virtual pcstr getShaderPath() = 0;
    virtual IRenderVisual* getVisual(int id) = 0;

    virtual xrImTextureData GetImGuiTextureId(pcstr texture_name) = 0;

    // Main
    virtual void add_StaticWallmark(IWallMarkArray* pArray, const Fvector& P, float s, CDB::TRI* T, Fvector* V) = 0;
    // Everything a game has left on its level: the marks and the trails in the snow.
    virtual void clear_static_wallmarks() = 0;
    // The level's ground changed inside the box: its marks there that lie on nothing any more go.
    virtual void remove_static_wallmarks(const Fbox& changed) = 0;
    virtual void add_SkeletonWallmark(const Fmatrix* xf, IKinematics* obj, IWallMarkArray* pArray, const Fvector& start,
        const Fvector& dir, float size) = 0;

    virtual IRender_ObjectSpecific* ros_create(IRenderable* parent) = 0;
    virtual void ros_destroy(IRender_ObjectSpecific*&) = 0;

    // Lighting/glowing
    virtual IRender_Light* light_create() = 0;
    virtual void light_destroy(IRender_Light*) {}

    // Models
    // An animated one may be given motions beside those its file names: files of them, the last one looked into first.
    virtual IRenderVisual* model_Create(pcstr name, std::span<const shared_str> motions = {}) = 0;
    // From any thread: the model will be created soon and is read meanwhile (docs/dead-air/ASSETS.md). It is there once
    // Assets::lane().pending(the ticket) is false; created before that, it comes at once.
    virtual Assets::Ticket model_Announce(
        pcstr name, const Assets::Order& order, std::span<const shared_str> motions = {}) = 0;
    virtual void model_Delete(IRenderVisual*& V, bool bDiscard = false) = 0;
    virtual void models_Prefetch() = 0;
    virtual void models_Clear(bool b_complete) = 0;
    virtual size_t models_GetMemoryUsage() = 0;

    // Occlusion culling
    // False when the hills and houses of this frame's occlusion picture hide all of the box: a level without one hides
    // nothing by it. The picture is waited for. The game's thread, once the camera of the frame stands.
    virtual bool BoxMayBeSeen(const Fbox& box) const = 0;

    // The far lights of the frame, instead of those of the last one.
    virtual void ShowFarLights(std::span<const FarLight> lights) = 0;

    // Main
    virtual void Calculate() = 0;
    virtual void Render() = 0;
    virtual void RenderMenu() = 0;

    virtual void BeforeWorldRender() = 0; //--#SM+#-- Перед рендерингом мира

    virtual void Screenshot(ScreenshotMode mode = SM_NORMAL, pcstr name = nullptr) = 0;
    // The next frame drawn is copied to the render target $user$game_frame: the game under the pause menu,
    // for a menu's shaders. A renderer without it leaves the texture empty.
    virtual void CaptureMenuFrame() {}
    // What `draw` draws of the interface, as a picture of the screen rectangle `rect` (pixels): straight-alpha
    // RGBA, rows of the rectangle's width. It draws twice, over black and over white, which gives the alpha back.
    // For the loading screen's own presenter (da_loading_presenter.h); false where the renderer has no way.
    virtual bool RenderUIPicture(const Irect& /*rect*/, const std::function<void()>& /*draw*/, xr_vector<u32>& /*rgba*/)
    {
        return false;
    }
    virtual void SetPostProcessParams(const SPPInfo& ppi) = 0;
    // The commands of the console its swap chain, its targets and its own shaders are made from: a change of one needs
    // vid_restart (PictureSettings.h).
    virtual xr_vector<pcstr> SettingsMadeFrom() const { return {}; }

    // Constructor/destructor
    virtual ~IRender() {}

public:
    //	Destroy
    virtual void OnDeviceDestroy(bool bKeepTextures) = 0;
    virtual void Destroy() = 0;
    virtual void Reset(SDL_Window* hWnd, u32& dwWidth, u32& dwHeight, float& fWidth_2, float& fHeight_2) = 0;

    //	Init
    virtual void SetupStates() = 0;
    virtual void OnDeviceCreate(pcstr shName) = 0;
    virtual void Create(SDL_Window* hWnd, u32& dwWidth, u32& dwHeight, float& fWidth_2, float& fHeight_2) = 0;

    //	Overdraw

    //	Resources control
    virtual void DeferredLoad(bool E) = 0;
    virtual void ResourcesDeferredUpload() = 0;
    virtual void ResourcesDeferredUnload() = 0;
    virtual void ResourcesGetMemoryUsage(u32& m_base, u32& c_base, u32& m_lmaps, u32& c_lmaps) = 0;
    virtual void ResourcesDestroyNecessaryTextures() = 0;
    virtual void ResourcesStoreNecessaryTextures() = 0;
    virtual void ResourcesDumpMemoryUsage() = 0;

    //	HWSupport

    //	Device state
    virtual DeviceState GetDeviceState() = 0;
    virtual u32 GetCacheStatPolys() = 0;
    // The renderer's own work of a frame, before anything of the game: what was put off, streamed and deleted.
    virtual void OnFrame() = 0;
    virtual void OnCameraUpdated() = 0;
    // The effects' stage of the frame is over: what they look like is taken for the picture. `show` stays as it is until
    // the next one, `dt` is how long this one was.
    virtual void OnEffectsShown(const effects::Show& show, float dt) = 0;
    // m from the camera, beyond which no effects are seen; 0 when they are seen from anywhere.
    virtual float ParticlesReach() const = 0;
    virtual void Begin() = 0;
    virtual void Clear() = 0;
    virtual void End() = 0;
    virtual void ClearTarget() = 0;
    virtual void SetCacheXform(Fmatrix& mView, Fmatrix& mProject) = 0;
    virtual void OnAssetsChanged() = 0;

    virtual RenderContext GetCurrentContext() const = 0;
    virtual void MakeContextCurrent(RenderContext context) = 0;

    // Latency markers of the frame loop (NVIDIA Reflex, PC latency stats, AMD Anti-Lag),
    // sent in this order every frame; a renderer without a use for them ignores the calls.
    enum class FrameMarker : u32
    {
        FrameStart, // before input and simulation: the renderer waits here for the card, as long as that costs no frames
        SimulationStart,
        SimulationEnd,
        RenderSubmitStart,
        RenderSubmitEnd,
        PresentStart, // the renderer sends these two around its Present
        PresentEnd,
    };
    virtual void OnFrameMarker(FrameMarker /*marker*/) {}

    // The engine's frame limit (0 = none), once per frame. true: the renderer paces the frame rate
    // itself (the driver's limiter while frame generation runs) and the engine's limiter stands aside.
    virtual bool OwnFrameLimit(u32 /*fpsLimit*/) { return false; }

    // Frames a second on the screen that stand in for a vsync the renderer cannot give now (0: none): the engine's
    // limiter holds them.
    virtual u32 VsyncFrameLimit() const { return 0; }

    // The window is on another display, or its display is in another mode, in its HDR mode or out of it, or shows its white
    // at another brightness.
    virtual void OnDisplayChanged() {}

    // Builds in the background the pipelines of earlier sessions whose shaders exist now.
    virtual void PrewarmPipelines() {}
};

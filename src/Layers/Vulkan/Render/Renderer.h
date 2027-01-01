#pragma once

#include "Layers/Vulkan/Render/RenderBase.h"
#include "Layers/Vulkan/Render/r__sync_point.h"

#include "Layers/Vulkan/Render/EffectPainter.h"

#include "r2_types.h"
#include "Layers/Vulkan/Render/da_temporal.h"
#include "Layers/Vulkan/Render/da_texture_stream.h"

#include "Layers/Vulkan/Render/HOM.h"
#include "Layers/Vulkan/Render/StaticScene.h"
#include "Layers/Vulkan/Render/LampVisibility.h"
#include "Layers/Vulkan/Render/DetailManager.h"
#include "Layers/Vulkan/Render/ModelPool.h"

#include "SMAP_Allocator.h"
#include "Layers/Vulkan/Render/Light_DB.h"
#include "Layers/Vulkan/Render/Light_Render_Direct.h"
#include "Layers/Vulkan/Render/LightTrack.h"
#include "Layers/Vulkan/Render/SkinSlices.h"
#include "Layers/Vulkan/Render/r_sun_cascades.h"

#include "xrEngine/IRenderable.h"
#include "xrCore/Prof.h"
#include "xrCore/Threading/TaskManager.hpp"
#include "xrCore/FMesh.hpp"

// XMS module descriptor: only referenced by the overlay loader, no need to drag
// the whole module system header into everything that includes the renderer.
namespace XMS
{
struct Module;
struct LevelCuts;
}

namespace gvk::shader
{
enum class Option : u32;
}

namespace xray::render
{
class SceneTargets;
class CRenderVisual;
struct VisualTables;

// TODO: move it into separate file.
struct i_render_phase
{
    explicit i_render_phase(const xr_string& name_in)
        : name(name_in)
    {
        o.active = false;
        o.mt_calc_enabled = false;
        o.mt_draw_enabled = false;
    }

    virtual ~i_render_phase() = default;

    ICF void run()
    {
        if (!o.active)
            return;

        if (o.mt_calc_enabled)
        {
            task = TaskScheduler->AddTask("view", [this]
            {
                choose();
                if (o.mt_draw_enabled)
                    draw();
            });
        }
        else
        {
            choose();
            if (o.mt_draw_enabled)
                task = TaskScheduler->AddTask("view", [this] { draw(); });
        }
    }

    ICF void sync()
    {
        const bool drawn = task && o.mt_draw_enabled;
        TaskScheduler->Wait(std::exchange(task, {}));
        if (!drawn)
            render();

        flush();

        o.active = false;
    }

    virtual void init() = 0;
    virtual void calculate() = 0;
    virtual void render() = 0;
    virtual void flush() {}

    struct options_t
    {
        u32 active : 1;
        u32 mt_calc_enabled : 1;
        u32 mt_draw_enabled : 1;
    } o;
    TaskHandle task;
    xr_string name{ "<UNKNOWN>" };

private:
    void choose()
    {
        const Prof::Zone zone("choose", name.c_str());
        calculate();
    }
    void draw()
    {
        const Prof::Zone zone("draw", name.c_str());
        render();
    }
};

struct render_main : public i_render_phase
{
    render_main() : i_render_phase("main_render") {}

    void init() override;
    void calculate() override;
    void render() override;
};

// configs\engine\sky_maps.ltx: the maps of the rain, of a lightning and of the sun.
struct SkyMapRain
{
    float above, depth;

    void Read(const Tuning::Section& in)
    {
        in(above, "above", 0.f);
        in(depth, "depth", 1.f);
    }
};
inline const Tuning::Table<SkyMapRain> g_sky_map_rain{"engine_sky_maps_rain"};

struct SkyMapFlash
{
    float half, before, behind;

    void Read(const Tuning::Section& in)
    {
        in(half, "half", 1.f);
        in(before, "before", 1.f);
        in(behind, "behind", 0.f);
    }
};
inline const Tuning::Table<SkyMapFlash> g_sky_map_flash{"engine_sky_maps_lightning"};

struct SkyMapSun
{
    float turn;

    void Read(const Tuning::Section& in) { in(turn, "turn", 0.f, 1.5f); }
};
inline const Tuning::Table<SkyMapSun> g_sky_map_sun{"engine_sky_maps_sun"};

// What stands between the sky and the ground round the camera, seen from straight above. What stands still is drawn
// when the square is laid and kept while the camera walks inside it; what moves and the crowns go over a copy of it.
struct render_rain : public i_render_phase
{
    render_rain() : i_render_phase("rain_render") {}

    void init() override;
    void calculate() override;
    void render() override;
    void flush() override;
    // Main thread: what stands still is another now - a level, a piece of it.
    void forget();

    light RainLight;
    u32 context_id{ R_dsgraph_structure::INVALID_CONTEXT_ID };
    // The world's square the map covers: its middle at the height the eye had, half its side, metres.
    struct
    {
        Fvector middle{};
        float half{};
        bool laid{};
    } square;
    bool wet{}; // the wet look is on this frame
    bool lay{}; // this frame draws what stands still

private:
    // Main thread: the maps are made as something begins to fall and let go some time after the last of it.
    void hold_maps(bool wanted);

    xr_vector<CRenderVisual*> trees; // the square's trees, which sway and are drawn with what moves
    u32 drawn_at{};
    u32 wanted_at{};
};

// What stands round the camera seen from a lightning discharge (env/Lightning.h). A discharge stands still for its short
// life: its map is drawn once, as it begins, and read until its light is gone.
struct render_flash : public i_render_phase
{
    render_flash() : i_render_phase("flash_render") {}

    void init() override;
    void calculate() override;
    void render() override;
    void flush() override;

    // The world into the map of the discharge that lasts; null while it has none.
    const Fmatrix* map() const;

private:
    // Main thread: the map is made as a storm begins, ahead of its first discharge, and let go some time after it.
    void hold_map(bool wanted);

    u32 context_id{ R_dsgraph_structure::INVALID_CONTEXT_ID };
    u32 wanted_at{};
    u32 drawn{}; // the number of the discharge the map is of
    Fvector middle{};
    Fvector direction{}; // the light's
    Fmatrix combine{ Fidentity };
};

struct render_sun : public i_render_phase
{
    render_sun() : i_render_phase("sun_render") {}

    void init() override;
    // The frame's maps are fitted to the view, before anything picks its casters by them (reaches).
    void place();
    void calculate() override;
    void render() override;
    void flush() override;
    // The maps are made anew: nothing kept is in them.
    void forget();
    // A caster of that radius casts into the cascade's map: seen from the sun it stands over the map's square, however
    // long its shadow is and wherever it falls.
    bool reaches(u32 cascade_ind, const Fvector& at, float radius) const;

    void accumulate_cascade(u32 cascade_ind);

    sun::cascade m_sun_cascades[R__NUM_SUN_CASCADES];
    light* sun{ nullptr };

    // Where the frame's cascades look from and what they take (place).
    struct cascade_view
    {
        CFrustum frustum;
        Fvector from;
        Fmatrix xform;
    };
    cascade_view m_views[R__NUM_SUN_CASCADES];

    u32 contexts_ids[R__NUM_SUN_CASCADES];

    // The world point each cascade's texel grid is aligned to: carried beside the camera by whole steps of the grid.
    Fvector m_snap_anchor[R__NUM_SUN_CASCADES]{};

    // The middle and far maps kept between their draws (render_phase_sun.cpp). A kept map is only ever sampled
    // with the matrix it was drawn with, so the pair is stored together. A level's loading is longer than the
    // interval: it ends the slot by age before it is sampled again.
    struct smap_cache
    {
        Fmatrix xform; // matrix the cached map was rendered with
        Fvector cam_pos; // camera position at render time
        Fvector cam_dir; // camera direction at render time
        Fvector sun_dir; // sun direction at render time
        u32 time_ms{ 0 };
        bool valid{ false };
    };
    smap_cache m_smap_cache[R__NUM_SUN_CASCADES];

    // Decided once per frame in init(), obeyed by calculate() and render(): skipping the draw must
    // always pair with keeping the cached matrix.
    bool m_smap_render[R__NUM_SUN_CASCADES]{};
    bool m_smap_stagger{ false };

    bool cascade_cache_expired(u32 cascade_ind) const;
    void decide_maps();

    // The sun's exact early-out (render_phase_sun.cpp). Set by flush: the cascade's depth ranges
    // were recorded and submitted apart, to be timed.
    bool m_gvk_mm_done[R__NUM_SUN_CASCADES]{};
};

// The sun cascade's map is drawn this frame (render_phase_sun.cpp): false in a frame that samples the kept map, where
// nothing need be picked, generated or uploaded for the cascade. Valid from render_sun::init() on.
bool da_sun_cascade_renders(u32 cascade);
// The middle and far maps are kept between their draws this session. Whoever culls a kept cascade's casters by the
// view takes the view turned g_sky_map_sun->turn radians every way: a later frame's view samples the map.
bool da_sun_maps_kept();

//----

// definition
class CRender final : public CRenderBase
{
public:
    enum
    {
        PHASE_NORMAL = 0, // E[0]
        PHASE_SMAP = 1, // E[1]
    };

public:
    struct _options
    {
        u32 rain_smapsize : 16;
        u32 smapsize : 16;
        u32 depth16 : 1;
        gvk::LegacyFormat smap_format;
        u32 distortion : 1;
        u32 distortion_enabled : 1;

        u32 sunstatic : 1;
        u32 noshadows : 1;
        u32 Tshadows : 1; // transluent shadows
        u32 disasm : 1;
        u32 advancedpp : 1; //	advanced post process (DOF, SSAO, volumetrics, etc.)

        u32 forcegloss : 1;

        u32 mt_calculate : 1;
        u32 mt_render : 1;

        float forcegloss_v;
    } o;

    struct RenderR2Statistics
    {
        u32 l_total;
        u32 l_visible;
        u32 l_shadowed;
        u32 l_unshadowed;
        s32 s_used;
        s32 s_merged;
        s32 s_finalclip;
        u32 ic_total;
        u32 ic_culled;

        RenderR2Statistics() { FrameStart(); }
        void FrameStart()
        {
            l_total = 0;
            l_visible = 0;
            l_shadowed = 0;
            l_unshadowed = 0;
            s_used = 0;
            s_merged = 0;
            s_finalclip = 0;
            ic_total = 0;
            ic_culled = 0;
        }

        void FrameEnd() {}
    };

public:
    RenderR2Statistics Stats;
    // Sector detection and visibility
    IRender_Sector::sector_id_t last_sector_id{IRender_Sector::INVALID_SECTOR_ID};
    u32 uLastLTRACK;
    xrXRC Sectors_xrc;
    CDB::MODEL* rmPortals;
    CHOM HOM;
    StaticScene Statics;
    TaskHandle ProcessHOMTask;

    // Headlamp projector warmup. After a clean start the FIRST torch press lit nothing:
    // light::set_texture creates the projector shader for the texture name (light.cpp:86)
    // together with loading the texture itself, and the first press paid for exactly
    // that. The reference is held for the whole level so the refcount cannot drop and
    // undo the warmup. No light parameters are touched - only the resource exists.
    ref_texture m_torch_projector_warm;
    // The flesh of a torn body (SkeletonTear.cpp): the first limb to come off waits for no file and no shader.
    ref_shader m_flesh_warm;
    SkinSlices m_flesh_slices;

    // Global vertex-buffer container
    xr_vector<FSlideWindowItem> SWIs;
    xr_vector<ref_shader> Shaders;
    using VertexDeclarator = svector<VertexElement, gvk::MAX_DECL_LENGTH + 1>;
    xr_vector<VertexDeclarator> nDC, xDC;
    xr_vector<VertexStagingBuffer> nVB, xVB;
    xr_vector<IndexStagingBuffer> nIB, xIB;
    // -wvdbg only: the level shader table's "blender/texture" names, index-aligned with Shaders.
    xr_vector<shared_str> ShaderNames_dbg;
    xr_vector<CRenderVisual*> Visuals;
    EffectPainter Effects;

    // null is a legal "no level" state - created as a level loads, deleted in level_Unload,
    // and a deferred quit event races net_Stop into these
    CDetailManager* Details{};
    CModelPool* Models{};

    SceneTargets* Target; // the frame's targets, of which the scene knows its own (Deferred/r4_rendertarget.h, frame_target)

    LampVisibility Lamps; // which lamps show; a lamp tells it that it goes, so it stands before whoever holds them
    CLight_DB Lights;
    CLight_Compute_XFORM_and_VIS LR;
    SMAP_Allocator LP_smap_pool;

    R_sync_point q_sync_point;

    bool m_fast_geom_loaded{};

private:
    // Loading / Unloading
    bool m_level_begun{}; // level_Load added its steps: level_Unload has something to take
    void ForgetLevel();
    void LoadShaders(IReader& fs);
    // Beside the main line: files and buffers.
    void LoadGeometry();
    void PublishTrees();
    void PublishWater();
    void FinishLevel();
    void LoadBuffers(IReader* fs, bool alternative);
    void LoadVisuals(IReader* fs);
    void LoadLights(IReader* fs);
    void LoadSectors(IReader* fs);
    void LoadSWIs(IReader* fs);

    void LoadOverlayVisuals();
    void UnloadOverlayVisuals();
    bool AttachOverlayVisual(
        const XMS::Module& module, pcstr level_name, pcstr rel_file, int forced_sector, const VisualTables& level);
    u32 HideOverlayGeometry(const Fbox& region, bool overlap, int forced_sector);

    // XMS visual overlays: module-supplied world-space .ogf parented to a sector root.
    // They never enter Visuals,
    // so unload has to detach and free them explicitly.
    struct overlay_visual
    {
        CRenderVisual* parent;
        CRenderVisual* visual;
    };
    xr_vector<overlay_visual> m_overlay_visuals;

    // XMS exact cuts (overlay.cut): a level visual a region cut draws from buffers of its own,
    // kept here and freed after the visuals that hold them.
    void ApplyLevelCuts();
    u32 CutLevelVisuals(const XMS::LevelCuts& cuts, pcstr level_name);
    void UnloadLevelCuts();
    struct cut_geometry
    {
        VertexStagingBuffer vb;
        IndexStagingBuffer ib;
    };
    xr_vector<cut_geometry*> m_cut_geometry;

public:
    // Level pieces (r2_loader.cpp, docs/dead-air/XMS_ARCHITECTURE.md 8.3): compiled parts of the level's picture that
    // a module keeps beside the level, hung on its sectors and streamed by distance. Their own tables: while a piece's
    // visuals load, the id getters answer from these alone.
    struct PieceTables
    {
        xr_vector<ref_shader> shaders;
        xr_vector<VertexDeclarator> nDC, xDC;
        xr_vector<VertexStagingBuffer> nVB, xVB;
        xr_vector<IndexStagingBuffer> nIB, xIB;
        xr_vector<FSlideWindowItem> swis;
        xr_vector<CRenderVisual*> visuals;
    };
    struct LevelPieces;
    // The streaming's safe point, the top of Calculate (a level without pieces never gets here).
    void PiecesFrame();
    bool HasPieces() const { return !!m_pieces; }
    // A piece's own texture: the physical file a renamed texture of its shader table stands for, and its bytes.
    bool PieceTexturePath(pcstr name, string_path& path) const;
    IReader* PieceTextureRead(pcstr path) const;

private:
    void FindPieces();
    void LoadPieces();
    void UnloadPieces();
    bool AttachPiece(LevelPieces& pieces, u32 index);
    void ReleasePiece(LevelPieces& pieces, u32 index);
    // The systems that keep the visual tree let go of it (before) or take it again (after a change).
    void NotifyPieces(bool before, bool visible);

    // Set on the thread that loads a piece's visuals, for the time it does; null everywhere else.
    static thread_local PieceTables* s_piece_loading;
    LevelPieces* m_pieces{};
    // The renamed textures of the attached pieces -> their files; read by the texture loaders on any thread.
    mutable std::mutex m_piece_textures_lock;
    xr_vector<std::pair<xr_string, xr_string>> m_piece_textures;
    std::atomic<u32> m_piece_textures_count{};

public:
    void render_forward();
    void render_indirect(light* L) const;
    void render_lights(light_Package& LP);
    // First-person self-shadow: builds the HUD caster map and modulates the sun term on the
    // HUD pixels. A no-op unless the Maximum preset turned r__hud_shadow on.
    void render_hud_shadow();

    render_main r_main;
    render_rain r_rain;
    render_flash r_flash;

    render_sun r_sun;

public:
    auto get_largest_sector() const { return largest_sector_id; }
    // Whether this frame's sun draws its cascades: render_sun::init's test, on the environment the frame already took,
    // so the shrubs, trees and blades ask it before the sun's phase is set up and prepare nothing for a sun that is not
    // there (night, the static sun).
    bool sun_cascades_this_frame() const;
    // The rain's map if this frame draws the crowns into it: known once Calculate has set the rain's phase up
    // (da_veg.cpp asks after).
    const render_rain* rain_map_this_frame() const { return r_rain.o.active && r_rain.wet ? &r_rain : nullptr; }
    ShaderElement* rimp_select_sh_static(CRenderVisual* pVisual, float cdist_sq, u32 phase);
    ShaderElement* rimp_select_sh_dynamic(CRenderVisual* pVisual, float cdist_sq, u32 phase);
    VertexElement* getVB_Format(int id, bool alternative = false);
    VertexStagingBuffer* getVB(int id, bool alternative = false);
    IndexStagingBuffer* getIB(int id, bool alternative = false);
    FSlideWindowItem* getSWI(int id);

    ICF void apply_object(CBackend& cmd_list, IRenderable* O)
    {
        cmd_list.o_wet = 0.f;
        if (!O || !O->renderable_ROS())
            return;

        CROS_impl& LT = *(CROS_impl*)O->renderable_ROS();
        LT.update_smooth(O);
        cmd_list.o_hemi = g_surface_light->thing_hemi * LT.get_hemi();
        cmd_list.o_sun = g_surface_light->thing_sun * LT.get_sun();
        cmd_list.o_wet = LT.get_wet();
        memcpy(cmd_list.o_hemi_cube, LT.get_hemi_cube(), CROS_impl::NUM_FACES * sizeof(float));
    }

public:
    bool is_sun_static() override { return o.sunstatic; }

    pcstr getShaderPath() override { return "r3\\"; }

    [[nodiscard]]
    bool IsFastGeomSupported() const
    {
        return m_fast_geom_loaded;
    }

    // Loading / Unloading
    void create() override;
    void destroy() override;
    void reset_begin() override;
    void reset_end() override;

    void level_Load(xray::load::Graph& load) override;
    void level_Unload() override;

    // tail (da_texture_stream.h): asks for the resident tail of a streamed texture instead of its whole chain.
    gvk::Resource* texture_load(pcstr fname, u32& msize, DaTextureTail* tail = nullptr);

    // A loaded shader states no light and reads the copy of the scene: pass_grab makes one in display colours too.
    std::atomic<bool> scene_copy_displayed{};
    // The same of the traced reflections (pass_reflections).
    std::atomic<bool> traced_displayed{};
    bool shader_compile(pcstr name, IReader* fs,
        pcstr pFunctionName, pcstr pTarget, u32 Flags, void*& result, u32& settings) override;

    // Information
    void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert) override;
    ref_shader getShader(int id);
    IRenderVisual* getVisual(int id) override;

    // Main
    // wallmarks
    void add_StaticWallmark(const ref_shader& S, const Fvector& P, float s, CDB::TRI* T, Fvector* V);
    void add_StaticWallmark(IWallMarkArray* pArray, const Fvector& P, float s, CDB::TRI* T, Fvector* V) override;
    void clear_static_wallmarks() override;
    void remove_static_wallmarks(const Fbox& changed) override;
    void add_SkeletonWallmark(const Fmatrix* xf, IKinematics* obj, IWallMarkArray* pArray, const Fvector& start,
                              const Fvector& dir, float size) override;

    //
    IBlender* blender_create(CLASS_ID cls);
    void blender_destroy(IBlender*&);

    //
    IRender_ObjectSpecific* ros_create(IRenderable* parent) override;
    void ros_destroy(IRender_ObjectSpecific*&) override;

    // Lighting
    IRender_Light* light_create() override;

    // Models
    IRenderVisual* model_Create(pcstr name, std::span<const shared_str> motions = {}) override;
    Assets::Ticket model_Announce(pcstr name, const Assets::Order& order, std::span<const shared_str> motions = {}) override;
    void model_Delete(IRenderVisual*& V, bool bDiscard) override;
    void models_Prefetch() override;
    void models_Clear(bool b_complete) override;
    void OnAssetsChanged() override;
    // Before the renderer is created (a session_report from user.ltx) there are no models.
    size_t models_GetMemoryUsage() override { return Models ? Models->memory_usage() : 0; }

    // Occlusion culling
    bool BoxMayBeSeen(const Fbox& box) const override;
    void ShowFarLights(std::span<const FarLight> lights) override;

    // Main
    void OnCameraUpdated() override;
    void OnEffectsShown(const effects::Show& show, float dt) override { Effects.Take(show, dt); }
    float ParticlesReach() const override;

    void Calculate() override;
    void Render() override;
    void RenderMenu() override;

    void Screenshot(ScreenshotMode mode = SM_NORMAL, pcstr name = nullptr) override;
    void CaptureMenuFrame() override;
    bool RenderUIPicture(const Irect& rect, const std::function<void()>& draw, xr_vector<u32>& rgba) override;
    void OnFrame() override;
    void ProcessScreenshots();
    void VideoCaptureTick();

    void BeforeWorldRender() override; //--#SM+#-- +SecondVP+ Procedure is called before world render and post-effects

    void SetPostProcessParams(const SPPInfo& ppi) override;

    // The end of the frame and its marks (Deferred/FrameLoop.cpp).
    void End() override;
    void OnFrameMarker(FrameMarker marker) override;
    bool OwnFrameLimit(u32 fpsLimit) override;
    u32 VsyncFrameLimit() const override;

    // Render mode
    void rmNear(CBackend& cmd_list);
    void rmFar(CBackend& cmd_list);
    void rmNormal(CBackend& cmd_list);

    // Constructor/destructor/loader
    CRender();
    ~CRender() override;

    void addShaderOption(pcstr name, pcstr value);
    void clearAllShaderOptions() { m_ShaderOptions.clear(); }

    // What the settings make of the shaders: those made at another answer are others.
    u64 shader_settings() const;
    xr_vector<pcstr> SettingsMadeFrom() const override;

private:
    // Where an option of the shaders is taken from (r4_shaders.cpp).
    struct TakenOption;
    static std::span<const TakenOption> taken_options();

    struct ShaderOption
    {
        gvk::shader::Option option;
        u32 value;
        bool operator==(const ShaderOption&) const = default;
    };
    // The same options in the same order whatever the settings are.
    xr_vector<ShaderOption> shader_options() const;
    void forget_changed_shaders();
    void take_map_sizes();

    // The passes held through a reset, and the settings the shaders there are were made with.
    xr_vector<ref_pass> m_kept_passes;
    xr_vector<ShaderOption> m_made_with;

    xr_vector<gvk::ShaderMacro> m_ShaderOptions;

    IRender_Sector::sector_id_t largest_sector_id{ IRender_Sector::INVALID_SECTOR_ID };
};

extern CRender RImplementation;
} // namespace xray::render

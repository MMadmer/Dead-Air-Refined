// DetailManager.h: interface for the CDetailManager class.
//
//////////////////////////////////////////////////////////////////////

#pragma once

#include "xrCore/xrPool.h"
#include "DetailFormat.h"
#include "DetailModel.h"

class CFrustum;

namespace xray::render
{
const int dm_max_decompress = 7;
const int dm_cache1_count = 4;
//const int dm_cache1_line = dm_size * 2 / dm_cache1_count; //! dm_size*2 must be div dm_cache1_count
const int dm_max_objects = 64;
const int dm_obj_in_slot = 4;
const float dm_slot_size = DETAIL_SLOT_SIZE;

extern u32 dm_size;
extern u32 dm_cache1_line;
extern u32 dm_cache_line;
extern u32 dm_cache_size;
extern float dm_fade;
extern u32 dm_current_size;// = iFloor((float)ps_r__detail_radius/4)*2; //!
extern u32 dm_current_cache1_line;// = dm_current_size*2/dm_cache1_count; //! dm_current_size*2 must be div dm_cache1_count
extern u32 dm_current_cache_line;// = dm_current_size+1+dm_current_size;
extern u32 dm_current_cache_size;// = dm_current_cache_line*dm_current_cache_line;
extern float dm_current_fade;// = float(2*dm_current_size)-.5f;
extern float ps_current_detail_density;
extern float ps_current_detail_height;

class CDetailManager
{
public:
    // One plant: the transposed rows of its rotation with the position in w, as they are uploaded.
    struct alignas(16) SlotItem
    {
        Fvector4 row[3];
        float scale;
        u32 wave; // the wind group it is drawn in: 0 still, 1 and 2 swaying
        float sun;
        float hemi;

        [[nodiscard]] Fvector position() const { return { row[0].w, row[1].w, row[2].w }; }
    };
    static_assert(sizeof(SlotItem) == 64);

    using SlotItemVec = xr_vector<SlotItem>;

    // The four constant-buffer rows one instance contributes, in upload order: three rows
    // of a 3x4 transform, then colour.
    struct InstanceRows
    {
        Fvector4 row[4];
    };

    using InstanceRowVec = xr_vector<InstanceRows>;

    struct Slot;
    struct SlotPart;

    // Where the rows of one wave group of a part live in the mesh path's GPU pool
    // (DetailManager_MS.cpp): a block of the pool, current while `gen` equals the part's.
    struct GpuRows
    {
        u32 gen{};
        u32 last_frame{};
        u32 first_unit{};
        u32 order{u32(-1)}; // log2 of the block's units; -1 = not resident
        u32 live_index{};   // in the pool's list of live blocks (eviction)
    };

    struct VisiblePart
    {
        InstanceRowVec* rows;
        // The slot rather than just its bounds: the frustum answer depends only on the
        // slot, and one slot yields a part per object id per wave group.
        Slot* slot;
        // Mesh path: the part and, this frame, its entries in the row list (count 0 = the part is
        // not resident and the vertex path draws it).
        SlotPart* part;
        u32 index_first;
        u32 index_count;
    };

    struct SlotPart
    { //
        u32 id; // ID модельки
        SlotItemVec items;
        // What the last refresh of the slot found worth drawing, a list per wind group, packed as uploaded: the
        // upload is a copy of straight memory.
        InstanceRowVec r_rows[3];
        // Mesh path: bumped whenever r_rows change (slot refresh, re-targeting); the GPU copy of
        // a wave group is current while its gen matches.
        u32 gen{};
        GpuRows gpu[3];
    };

    enum SlotType : u8
    {
        stReady = 0, // Ready to use
        stPending, // Pending for decompression
    };

    struct Bounds
    {
        Fsphere sphere;
        Fbox box;
        void clear()
        {
            sphere.P.set(0.f, 0.f, 0.f);
            sphere.R = 0.f;
            box.invalidate();
        }
    };

    // An unpacked cell of dm_slot_size metres. The first cache line is all the visibility pass reads of it.
    struct alignas(64) Slot
    {
        Bounds vis;
        u32 hom_frame{}; // when the next occlusion test is due
        u32 frame{}; // when the next refresh is due
        int sx{}, sz{};
        u16 drawn{}; // a bit per part and wind group that has rows: part * 3 + group
        bool empty{ true };
        SlotType type{ stReady };

        // Which visibility pass last asked about this slot, and what it answered: every part of the slot shares the
        // answer. One per render context, as the sun cascades and the lamps walk the slots side by side, each with
        // a frustum of its own.
        u32 vis_stamp[R__NUM_CONTEXTS]{};
        u8 vis_result[R__NUM_CONTEXTS]{};
        SlotPart G[dm_obj_in_slot];

        Slot() { vis.clear(); }
    };
    static_assert(offsetof(Slot, vis_stamp) <= 64);

    // dm_cache1_count x dm_cache1_count slots together.
    struct SlotGroup
    {
        Bounds vis;
        bool empty{ true };
        SlotGroup() { vis.clear(); }
    };

    using VisiblePartVec = xr_vector<VisiblePart>;
    using vis_list = xr_vector<VisiblePartVec>;
    using DetailVec = svector<CDetail*, dm_max_objects>;
    using DetailIt = DetailVec::iterator;

    int dither[16][16];

    // swing values
    struct SSwingValue
    {
        float rot1;
        float rot2;
        float amp1;
        float amp2;
        float speed;
        void lerp(const SSwingValue& v1, const SSwingValue& v2, float factor);
    };
    SSwingValue swing_desc[2];
    SSwingValue swing_current;
    float m_time_rot_1;
    float m_time_rot_2;
    float m_time_pos;
    float m_global_time_old;
    Fvector4 m_wind_dir1{};
    Fvector4 m_wind_dir2{};
    // The same three as the previous frame drew with them: the motion vectors bend every blade
    // with both (UpdateRenderState keeps them, hw_Render_dump hands them over as *_prev).
    float m_time_pos_prev{};
    Fvector4 m_wind_dir1_prev{};
    Fvector4 m_wind_dir2_prev{};
    u32 m_render_state_frame{u32(-1)};
    // CPU time of every grass pass (all contexts) and the frames it covers: the [gpu] line's grass_cpu.
    std::atomic<u64> m_render_ticks{0};
    std::atomic<u32> m_render_frames{0};
    // Bumped once per render entry of ITS OWN context, where that context's frustum
    // changes. Slot stamps start at 0, so these start at 1 and no slot can look
    // pre-tested.
    u32 m_vis_stamp[R__NUM_CONTEXTS];

    IReader* dtFS;
    DetailHeader dtH;
    DetailSlot* dtSlots; // note: pointer into VFS
    DetailSlot DS_empty;

    DetailVec objects;
    svector<float, dm_max_objects> m_objectRadiusSquared;
    svector<u32, dm_max_objects> m_objectVertexOffsets;
    svector<u32, dm_max_objects> m_objectIndexOffsets;
    vis_list m_visibles[3]; // 0=still, 1=Wave1, 2=Wave2
    svector<u8, dm_max_objects> m_visibleObjectIds[3];

    xrXRC xrc;
    //AVO: detail draw radius
    xr_vector<SlotGroup> m_groups; // dm_cache1_line x dm_cache1_line
    xr_vector<Slot*> m_grid; // dm_cache_line x dm_cache_line, moving with the camera
    Slot*& cell(int x, int z) { return m_grid[size_t(z) * dm_cache_line + x]; }
    xr_vector<Slot*> cache_task; // non-unpacked slots
    std::unique_ptr<Slot[]> m_slots;

    int cache_cx;
    int cache_cz;

    Fvector EYE;

    void UpdateVisibleM();
    void RefreshSlot(Slot& slot, float dist_sq, float fade, float fade_flat);

    ref_geom hw_Geom;
    size_t hw_BatchSize;

    // Copies of each detail mesh stored in the HW buffers: a single copy, replicated with
    // DrawIndexedInstanced (the shader reads SV_InstanceID).
    size_t hw_GeometryCopies() const
    {
        return 1;
    }

    VertexStagingBuffer hw_VB;
    IndexStagingBuffer hw_IB;

    ref_constant hwc_consts;
    ref_constant hwc_wave;
    ref_constant hwc_wind;
    ref_constant hwc_array;
    ref_constant hwc_s_consts;
    ref_constant hwc_s_xform;
    ref_constant hwc_s_array;
    void hw_Load();
    void hw_Load_Geom();
    void hw_Load_Shaders();
    void hw_Unload();
    void hw_Render(CBackend& cmd_list, bool collectStats, const CFrustum* frustum, u32 dumps = all_dumps);
    // wave_prev/wind_prev: the same pair as the previous frame drew with it (motion vectors).
    // hybrid: only the parts the mesh path does not draw this frame (DetailManager_MS.cpp).
    void hw_Render_dump(CBackend& cmd_list, const Fvector4& consts, const Fvector4& wave,
        const Fvector4& wind, const Fvector4& wave_prev, const Fvector4& wind_prev, u32 var_id, u32 lod_id,
        bool collectStats, const CFrustum* frustum, bool hybrid = false);
    // The per-dump inputs of hw_Render: the constants, this and the previous frame's wave and wind
    // of dump d (0 wave 1, 1 wave 2, 2 still) and the group and element it draws.
    struct DumpInputs
    {
        Fvector4 consts, wave, wind, wave_prev, wind_prev;
        u32 var_id, lod_id;
    };
    DumpInputs hw_DumpInputs(u32 dump) const;

    // Mesh-shader grass (DetailManager_MS.cpp; docs/dead-air/render-features/mesh.md 3.2-3.8). m_mesh_frame is latched once per frame by UpdateRenderState: the calc task, the frame
    // prep and every pass of the frame use that value.
    struct MeshPath;
    MeshPath* m_mesh{};
    bool m_mesh_frame{};
    // Seasons of the stock classes (docs/dead-air/GRASS.md): no rebuild, no reload - every draw carries
    // its class's keep, height and burial rule for this and the previous frame, and the vertex, mesh and
    // amplification shaders apply them (da_detail_common.h). Season class 0 is the generic grass of
    // unknown keys (and of the blade classes while the stock path draws them), 1..7 forb .. decal.
    static constexpr u32 season_class_count = 8;
    // x keep, y height, z hide_rel, w hide_margin of each season class, this and the previous frame.
    Fvector4 m_stock_season[season_class_count]{};
    Fvector4 m_stock_season_prev[season_class_count]{};
    float m_stock_hide_abs[season_class_count]{};
    // 1 while snow lies anywhere on the level this frame (the shaders skip the depth fetch otherwise).
    float m_stock_snow{};
    // A class whose keep stays 0 for the next days is not even packed (UpdateVisibleM).
    bool m_season_skip[season_class_count]{};
    // The blade classes are drawn by da_grass_blades.cpp while this is set: decompress leaves them out.
    bool m_blades{};
    // Turns the blades on or off for this manager; a change re-decompresses every cached slot.
    void SetBladesActive(bool active);
    u32 SeasonClass(u32 object_id) const;
    // The three constants of an object's draws: stock_season, stock_season_prev, stock_obj.
    void StockSeasonConstants(u32 object_id, Fvector4& cur, Fvector4& prev, Fvector4& obj) const;
    void StockSeasonUpdate();
    void ms_Load();
    void ms_Unload();
    bool ms_Latch();
    // Calc task, after UpdateVisibleM: pool blocks, uploads and the chunk list of the frame.
    void ms_Calc();
    // cache_Task: the part's pool blocks go back.
    void ms_Release(SlotPart& part);
    // Render thread, top of the frame: the frame's uploads into the pool and the row list.
    void ms_FramePrepare(CBackend& cmd_list);
    void ms_Render(CBackend& cmd_list, bool collectStats, const CFrustum* frustum, u32 dumps);
    // False: the part is drawn by the vertex path this frame.
    bool ms_Resident(u32 object_id, const VisiblePart& part) const;
    // r__dbg_grass_ab: this context draws its grass through the vertex path for the A/B's first half.
    bool ms_ForceVertex(u32 context_id) const;
    bool ms_HasHybrid(u32 var_id, u32 object_id) const;
    void ms_Stats();
    bool IsPartVisible(const VisiblePart& part, const CFrustum* frustum, u32 context_id);

    // get unpacked slot
    DetailSlot& QueryDB(int sx, int sz);

    void cache_Initialize();
    void cache_Update(int sx, int sz, Fvector& view);
    void cache_Task(int gx, int gz, Slot* D);
    Slot* cache_Query(int sx, int sz);
    void cache_Decompress(Slot* D);
    BOOL cache_Validate();
    // cache grid to world
    int cg2w_X(int x) { return cache_cx - dm_size + x; }
    int cg2w_Z(int z) { return cache_cz - dm_size + (dm_cache_line - 1 - z); }
    // world to cache grid
    int w2cg_X(int x) { return x - cache_cx + dm_size; }
    int w2cg_Z(int z) { return cache_cz - dm_size + (dm_cache_line - 1 - z); }
    void Load();
    void Unload();
    bool HasRenderableDetails() const;
    void UpdateRenderState();
    // The three batches hw_Render draws (two wind waves and the still objects); a parallel pass
    // hands each to a context of its own.
    static constexpr u32 dump_count = 3;
    static constexpr u32 all_dumps = (1u << dump_count) - 1;
    void Render(CBackend& cmd_list, bool collectStats, const CFrustum* frustum = nullptr, u32 dumps = all_dumps);

    /// MT stuff
    // The main pass and the parallel sun cascade passes all render details and all wait for
    // the calc first; the handle is claimed atomically by one of them, the rest spin on the
    // running flag (a shared plain pointer let two renderers race on the same task).
    std::atomic<Task*> m_calc_task{};
    std::atomic_bool m_calc_running{};
    u32 m_calc_scheduled_frame{u32(-1)};
    // The walkers of the frame the calc runs for: it says of each whether there is grass under it.
    env::WindFrame::Press m_wind_probes[env::WindFrame::max_motors];
    // What was dug of the voxel terrain since the last calc: the slots over it decompress again.
    Fbox m_dug;
    u32 m_voxel_serial{};

    void WaitForCalc();
    void DispatchMTCalc();

    CDetailManager();
    virtual ~CDetailManager();
};
} // namespace xray::render

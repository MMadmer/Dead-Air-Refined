// DetailManager.h: interface for the CDetailManager class.
//
//////////////////////////////////////////////////////////////////////

#pragma once

#include "xrCore/xrPool.h"
#include "xrCore/Threading/Task.hpp"
#include "xrCore/Tuning.h"
#include "xrEngine/env/Wind.h"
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

struct GrassCards
{
    Ivector2 refresh;
    float cheap_below, fade_from, fade_least, season_ahead, season_ahead_frames, jitter, steepest, full_meadow;
    Fvector2 scale;

    void Read(const Tuning::Section& in)
    {
        in(refresh, "refresh", 1, 10000);
        in(cheap_below, "cheap_below");
        in(fade_from, "fade_from");
        in(fade_least, "fade_least", 0.1f);
        in(season_ahead, "season_ahead", 0.f);
        in(season_ahead_frames, "season_ahead_frames", 0.f);
        in(jitter, "jitter", 0.1f);
        in(scale, "scale", 0.01f, 100.f);
        in(steepest, "steepest", 0.01f, 1.f);
        in(full_meadow, "full_meadow", 1.f);
    }
};
inline const Tuning::Table<GrassCards> g_grass_cards{"engine_grass_cards"};

struct GrassCardsWind
{
    float bend_calm, bend_wind, pace_calm, pace_wind, split;
    std::array<float, 3> wave_first, wave_second;

    void Read(const Tuning::Section& in)
    {
        in(bend_calm, "bend_calm");
        in(bend_wind, "bend_wind");
        in(pace_calm, "pace_calm");
        in(pace_wind, "pace_wind");
        in(split, "split");
        in(wave_first, "wave_first", 0.01f, 1000.f);
        in(wave_second, "wave_second", 0.01f, 1000.f);
    }
};
inline const Tuning::Table<GrassCardsWind> g_grass_cards_wind{"engine_grass_cards_wind"};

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

    struct VisiblePart
    {
        InstanceRowVec* rows;
        // The slot rather than just its bounds: the frustum answer depends only on the
        // slot, and one slot yields a part per object id per wave group.
        Slot* slot;
    };

    struct SlotPart
    { //
        u32 id; // ID модельки
        SlotItemVec items;
        // What the last refresh of the slot found worth drawing, a list per wind group, packed as uploaded: the
        // upload is a copy of straight memory.
        InstanceRowVec r_rows[3];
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

        u8 place{}; // within its group
        u16 group{};
        SlotPart G[dm_obj_in_slot];

        Slot() { vis.clear(); }
    };
    static_assert(offsetof(Slot, G) <= 64);

    // dm_cache1_count x dm_cache1_count slots together.
    struct SlotGroup
    {
        CullBoxes boxes; // of the slots
        u16 filled{}; // a bit per slot that is not empty

        // Which visibility pass last asked about the slots, and which of them it sees. One per render context, as the
        // sun cascades and the lamps walk the slots side by side, each with a frustum of its own.
        u16 seen[R__NUM_CONTEXTS]{};
        u32 stamp[R__NUM_CONTEXTS]{};
    };
    static_assert(dm_cache1_count * dm_cache1_count == CullBoxes::COUNT);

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
    IReader* dtSlotsChunk;
    const DetailSlot* dtSlots; // note: pointer into dtSlotsChunk

    DetailVec objects;
    svector<float, dm_max_objects> m_objectRadiusSquared;
    svector<u32, dm_max_objects> m_objectVertexOffsets;
    svector<u32, dm_max_objects> m_objectIndexOffsets;
    vis_list m_visibles[3]; // 0=still, 1=Wave1, 2=Wave2
    svector<u8, dm_max_objects> m_visibleObjectIds[3];

    xrXRC xrc;
    //AVO: detail draw radius
    xr_vector<SlotGroup> m_groups; // dm_cache1_line x dm_cache1_line
    xr_vector<CullBoxes> m_group_boxes; // of the groups, sixteen to each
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

    void hw_Load();
    void hw_Load_Geom();
    void hw_Unload();
    void hw_Render(CBackend& cmd_list, bool collectStats, const CFrustum* frustum, u32 dumps = all_dumps);
    // wave_prev/wind_prev: the same pair as the previous frame drew with it (motion vectors).
    void hw_Render_dump(CBackend& cmd_list, const Fvector4& consts, const Fvector4& wave,
        const Fvector4& wind, const Fvector4& wave_prev, const Fvector4& wind_prev, u32 var_id, u32 lod_id,
        bool collectStats, const CFrustum* frustum);
    // The per-dump inputs of hw_Render: the constants, this and the previous frame's wave and wind
    // of dump d (0 wave 1, 1 wave 2, 2 still) and the group and element it draws.
    struct DumpInputs
    {
        Fvector4 consts, wave, wind, wave_prev, wind_prev;
        u32 var_id, lod_id;
    };
    DumpInputs hw_DumpInputs(u32 dump) const;

    // Seasons of the stock classes (docs/dead-air/GRASS.md): no rebuild, no reload - every draw carries
    // its class's keep, height and burial rule for this and the previous frame, and the vertex
    // shaders apply them (da_detail_common.h). Season class 0 is the generic grass of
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
    // Main thread, before the frame's cells are asked for.
    void FollowSettings();
    u32 SeasonClass(u32 object_id) const;
    // The three constants of an object's draws: stock_season, stock_season_prev, stock_obj.
    void StockSeasonConstants(u32 object_id, Fvector4& cur, Fvector4& prev, Fvector4& obj) const;
    void StockSeasonUpdate();
    bool IsPartVisible(const VisiblePart& part, const CFrustum* frustum, u32 context_id);

    // get unpacked slot
    DetailSlot QueryDB(int sx, int sz) const;

    void TakeSettings();
    void cache_Initialize();
    void cache_Update(int sx, int sz, Fvector& view);
    // Takes the bounds of a group's slots anew, and which of them have plants.
    void GatherGroup(u32 group);
    void cache_Task(int gx, int gz, Slot* D);
    Slot* cache_Query(int sx, int sz);
    void cache_Decompress(Slot* D, xrXRC& xrc);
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
    // The main pass and the parallel sun cascade passes all render details and all wait for the calc first.
    TaskHandle m_calc;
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

// DetailManager.cpp: implementation of the CDetailManager class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#pragma hdrstop

#include "DetailManager.h"
#include "VisualCheck.h"
#include "xrCommon/xr_fnv.h"
#include "xrCDB/Intersect.hpp"
#include "xrEngine/da_season.h"
#include "xrEngine/da_snow_field.h"
#include "da_grass_data.h"
#include "da_grass_blades.h"
#include "da_voxel.h"


#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Environment.h"

#include "xrCore/Threading/TaskManager.hpp"

#include <xmmintrin.h>
#include "Layers/Vulkan/Backend/GpuTimers.h"
#include "Layers/Vulkan/Render/da_temporal.h"

namespace xray::render
{
const float dbgOffset = 0.f;
const int dbgItems = 128;

// A history reset (level load, teleport, back from the menu) starts the previous frame over.
static bool detail_history_reset()
{
    return da_history_reset();
}

//--------------------------------------------------- Decompression
static int magic4x4[4][4] = {{0, 14, 3, 13}, {11, 5, 8, 6}, {12, 2, 15, 1}, {7, 9, 4, 10}};

void bwdithermap(int levels, int magic[16][16])
{
    /* Get size of each step */
    float N = 255.0f / (levels - 1);

    /*
     * Expand 4x4 dither pattern to 16x16.  4x4 leaves obvious patterning,
     * and doesn't give us full intensity range (only 17 sublevels).
     *
     * magicfact is (N - 1)/16 so that we get numbers in the matrix from 0 to
     * N - 1: mod N gives numbers in 0 to N - 1, don't ever want all
     * pixels incremented to the next level (this is reserved for the
     * pixel value with mod N == 0 at the next level).
     */

    float magicfact = (N - 1) / 16;
    for (int i = 0; i < 4; i++)
    {
        for (int j = 0; j < 4; j++)
        {
            for (int k = 0; k < 4; k++)
            {
                for (int l = 0; l < 4; l++)
                {
                    magic[4 * k + i][4 * l + j] =
                        (int)(0.5 + magic4x4[i][j] * magicfact + (magic4x4[k][l] / 16.) * magicfact);
                }
            }
        }
    }
}
//--------------------------------------------------- Decompression

void CDetailManager::SSwingValue::lerp(const SSwingValue& A, const SSwingValue& B, float f)
{
    float fi = 1.f - f;
    amp1 = fi * A.amp1 + f * B.amp1;
    amp2 = fi * A.amp2 + f * B.amp2;
    rot1 = fi * A.rot1 + f * B.rot1;
    rot2 = fi * A.rot2 + f * B.rot2;
    speed = fi * A.speed + f * B.speed;
}
//---------------------------------------------------

namespace
{
// The models' content keys (KSPR, docs/dead-air/SEASON_DATA.md): CDetail::Load's K1 folded with the mip-0
// DXT blocks of the level's BASE atlas ($level$\build_details.dds - season overlays are resolved per
// texture name, never here) that the model's uv rectangle touches, block rows top to bottom. Byte for byte
// the reference generator's rule, Python slicing and floor division included.
void detail_fold_sprites(CDetailManager::DetailVec& objects)
{
    if (!FS.exist("$level$", "build_details.dds"))
        return;
    string_path fn;
    FS.update_path(fn, "$level$", "build_details.dds");
    IReader* atlas = FS.r_open(fn);
    if (!atlas)
        return;
    const u8* bytes = static_cast<const u8*>(atlas->pointer());
    const s64 size = atlas->length();
    if (size >= 128)
    {
        u32 h = 0, w = 0;
        memcpy(&h, bytes + 12, 4);
        memcpy(&w, bytes + 16, 4);
        const bool dx10 = !memcmp(bytes + 84, "DX10", 4);
        const bool dxt1 = !memcmp(bytes + 84, "DXT1", 4);
        const s64 off = 128 + (dx10 ? 20 : 0);
        const s64 bs = dxt1 ? 8 : 16;
        const s64 bw = (s64(w) + 3) / 4;
        const s64 W = s64(w), H = s64(h);
        const auto floor4 = [](s64 a) { return a >= 0 ? a / 4 : -((-a + 3) / 4); };
        const auto clamp_index = [size](s64 i) {
            if (i < 0)
                i += size;
            return std::clamp<s64>(i, 0, size);
        };
        for (CDetail* object : objects)
        {
            const s64 x0 = std::max<s64>(0, s64(double(object->m_uv_min[0]) * double(W)));
            const s64 x1 = std::min<s64>(W - 1, s64(double(object->m_uv_max[0]) * double(W) - 1e-6));
            const s64 y0 = std::max<s64>(0, s64(double(object->m_uv_min[1]) * double(H)));
            const s64 y1 = std::min<s64>(H - 1, s64(double(object->m_uv_max[1]) * double(H) - 1e-6));
            for (s64 by = floor4(y0); by < floor4(y1) + 1; ++by)
            {
                const s64 row = off + (by * bw + floor4(x0)) * bs;
                const s64 start = clamp_index(row);
                const s64 stop = clamp_index(row + (floor4(x1) - floor4(x0) + 1) * bs);
                if (stop > start)
                    object->m_key = xr_fnv64_bytes(bytes + start, size_t(stop - start), object->m_key);
            }
        }
    }
    FS.r_close(atlas);
}

// The class of every model of the level from its content key.
void detail_classify(CDetailManager::DetailVec& objects)
{
    detail_fold_sprites(objects);
    const DaSeasonData& data = da_season_data();
    u32 blades = 0, known = 0;
    for (CDetail* object : objects)
    {
        const auto it = data.detail_types.find(object->m_key);
        object->m_class = it != data.detail_types.end() ? it->second : dcUnknown;
        known += it != data.detail_types.end() ? 1 : 0;
        blades += da_grass_object_profile(*object) >= 0 ? 1 : 0;
    }
    Msg("* [details] %u models: %u known by content key, %u grown as blades", u32(objects.size()), known, blades);
}

// The per-item hash of the stock season (da_detail_common.h stock_u): drawn iff u < keep.
u32 detail_pcg(u32 v)
{
    v = v * 747796405u + 2891336453u;
    const u32 w = ((v >> ((v >> 28u) + 4u)) ^ v) * 277803737u;
    return (w >> 22u) ^ w;
}

float detail_stock_u(float x, float z)
{
    const s32 qx = s32(floorf(x * 64.f)), qz = s32(floorf(z * 64.f));
    return float(detail_pcg(u32(qx) ^ detail_pcg(u32(qz) + 0x9E3779B9u)) & 0xFFFFFFu) / 16777216.f;
}
} // namespace

u32 CDetailManager::SeasonClass(u32 object_id) const
{
    return object_id < objects.size() ? da_season_class(objects[object_id]->m_class) : 0u;
}

void CDetailManager::StockSeasonConstants(u32 object_id, Fvector4& cur, Fvector4& prev, Fvector4& obj) const
{
    const u32 season_class = SeasonClass(object_id);
    cur = m_stock_season[season_class];
    prev = m_stock_season_prev[season_class];
    const float top = object_id < objects.size() ? objects[object_id]->bv_bb.vMax.y : 0.f;
    obj.set(top, m_stock_hide_abs[season_class], m_stock_snow, 1.f);
}

// Main thread, once per frame (and at load, both with no calc task running): the season classes' keep,
// height and burial rule at D and at D_prev, and the classes whose keep stays zero over the next days
// (their parts are not even packed). A slot repacks every 15-30 frames, so the look-ahead covers 32
// frames of D's current motion (the QA year run, the glide after an r__season change), and a class that
// comes back after all (a pin jumping D) repacks every cached slot at once.
void CDetailManager::StockSeasonUpdate()
{
    const DaSeasonData& data = da_season_data();
    const float day = da_season_day(), day_prev = da_season_day_prev();
    const SSnowFrame& snow = da_snow_frame();
    const float visible = std::clamp(snow.grass_visible, 0.f, 1.f);
    m_stock_snow = snow.active ? 1.f : 0.f;
    // Days per frame along the shorter arc of the year; the look-ahead follows the direction D moves.
    const float rate = da_season_wrap(day - day_prev + 182.5f) - 182.5f;
    const float ahead_days = std::min(std::max(4.f, std::abs(rate) * 32.f), 365.f);
    const float dir = rate < 0.f ? -1.f : 1.f;
    bool returned = false;
    for (u32 c = 0; c < season_class_count; ++c)
    {
        const DaStockSeason& k = data.stock[c];
        const auto eval = [&k, visible](float d) {
            const float keep = k.keep.n ? std::clamp(k.keep.at(d), 0.f, 1.f) : 1.f;
            const float height = k.height.n ? std::clamp(k.height.at(d), 0.05f, 1.f) : 1.f;
            const float hide_rel = k.hide_rel.n ? std::max(k.hide_rel.at(d), 0.f) : 1.f;
            return Fvector4{keep * (k.grass_visible ? visible : 1.f), height, hide_rel, k.hide_margin};
        };
        m_stock_season[c] = eval(day);
        m_stock_season_prev[c] = eval(day_prev);
        m_stock_hide_abs[c] = k.hide_abs;
        float ahead = std::max(m_stock_season[c].x, m_stock_season_prev[c].x);
        for (float step = 1.f; step <= ahead_days && ahead <= 0.f; step += 1.f)
            ahead = std::max(ahead, k.keep.n ? k.keep.at(day + dir * step) : 1.f);
        if (ahead <= 0.f && k.keep.n)
            ahead = std::max(ahead, k.keep.at(day + dir * ahead_days));
        const bool skip = ahead <= 0.f;
        returned = returned || (m_season_skip[c] && !skip);
        m_season_skip[c] = skip;
    }
    if (returned)
        for (u32 i = 0; i < dm_cache_size; ++i)
            m_slots[i].frame = 0;
}

// The blades take over the blade classes (or give them back): every cached slot decompresses again.
void CDetailManager::SetBladesActive(bool active)
{
    if (m_blades == active)
        return;
    WaitForCalc();
    m_blades = active;
    if (!dtFS)
        return;
    for (u32 z = 0; z < dm_cache_line; ++z)
        for (u32 x = 0; x < dm_cache_line; ++x)
            if (Slot* slot = cell(x, z))
                cache_Task(int(x), int(z), slot);
}

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
// XXX stats: add to statistics
CDetailManager::CDetailManager() : xrc("detail manager")
{
    dtFS = nullptr;
    dtSlotsChunk = nullptr;
    dtSlots = nullptr;
    hw_Geom = nullptr;
    hw_BatchSize = 0;
    for (u32& stamp : m_vis_stamp)
        stamp = 1;
    m_time_rot_1 = 0;
    m_time_rot_2 = 0;
    m_time_pos = 0;
    m_global_time_old = 0;
    TakeSettings();
}

// KD: variable detail radius
void CDetailManager::TakeSettings()
{
    dm_size = dm_current_size;
    dm_cache_line = dm_current_cache_line;
    dm_cache1_line = dm_current_cache1_line;
    dm_cache_size = dm_current_cache_size;
    dm_fade = dm_current_fade;
    ps_r__Detail_density = ps_current_detail_density;
    ps_current_detail_height = ps_r__Detail_height;
    cache_task.reserve(dm_cache_size);
    m_groups.resize(size_t(dm_cache1_line) * dm_cache1_line);
    m_group_boxes.resize((m_groups.size() + CullBoxes::COUNT - 1) / CullBoxes::COUNT);
    m_grid.resize(size_t(dm_cache_line) * dm_cache_line);
    m_slots = std::make_unique<Slot[]>(dm_cache_size);
}

// The level's models and slots stay: only the cells round the eye are made for the radius, the density and the height.
void CDetailManager::FollowSettings()
{
    if (dm_size == dm_current_size && fsimilar(ps_r__Detail_density, ps_current_detail_density) &&
        fsimilar(ps_current_detail_height, ps_r__Detail_height))
        return;
    WaitForCalc();
    for (u32 i = 0; i < std::size(m_visibles); ++i)
    {
        for (auto& visible : m_visibles[i])
            visible.clear();
        m_visibleObjectIds[i].clear();
    }
    cache_task.clear();
    TakeSettings();
    if (dtFS)
        cache_Initialize();
}

CDetailManager::~CDetailManager()
{
    WaitForCalc();
}

void CDetailManager::Load()
{
    // Open file stream
    if (!FS.exist("$level$", "level.details"))
    {
        dtFS = nullptr;
        return;
    }

    string_path fn;
    FS.update_path(fn, "$level$", "level.details");
    dtFS = FS.r_open(fn);
    if (xr_string why; !sound_details(*dtFS, dm_max_objects, why))
    {
        Msg("! level.details %s: nothing grows on this level", why.c_str());
        FS.r_close(dtFS);
        return;
    }

    // Header
    dtFS->r_chunk_safe(0, &dtH, sizeof(dtH));
    u32 m_count = dtH.object_count();
    objects.reserve(m_count);

    // Models
    IReader* m_fs = dtFS->open_chunk(1);
    for (u32 m_id = 0; m_id < m_count; m_id++)
    {
        CDetail* dt = xr_new<CDetail>();
        IReader* S = m_fs->open_chunk(m_id);
        dt->Load(S);
        objects.push_back(dt);
        m_objectRadiusSquared.push_back(dt->bv_sphere.R * dt->bv_sphere.R);
        S->close();
    }
    m_fs->close();

    // Every model's class by its content key (dead_air_x64_seasons.ltx [detail_types]): blades, a stock
    // season class, or unknown (stock card with the generic grass season).
    da_season_data_reload();
    detail_classify(objects);
    {
        bool any_blade = false;
        for (const CDetail* object : objects)
            any_blade = any_blade || da_grass_object_profile(*object) >= 0;
        m_blades = any_blade && da_grass_blades_available();
    }
    StockSeasonUpdate();

    // The trample-rustle grass test classifies details by height (see k_veg_min_height).
    // Dump what this level actually ships so the threshold can be checked against real
    // models rather than guessed.
    if (strstr(Core.Params, "-wvdbg"))
        for (u32 i = 0; i < objects.size(); ++i)
            Msg("* [wind-veg] detail[%u] model height %.3f m, scale %.2f-%.2f -> world %.2f-%.2f", i,
                objects[i]->bv_bb.vMax.y - objects[i]->bv_bb.vMin.y, objects[i]->m_fMinScale,
                objects[i]->m_fMaxScale, (objects[i]->bv_bb.vMax.y - objects[i]->bv_bb.vMin.y) * objects[i]->m_fMinScale,
                (objects[i]->bv_bb.vMax.y - objects[i]->bv_bb.vMin.y) * objects[i]->m_fMaxScale);

    // Get pointer to database (slots)
    dtSlotsChunk = dtFS->open_chunk(2);
    dtSlots = static_cast<const DetailSlot*>(dtSlotsChunk->pointer());
    const auto stranger = [this](const DetailSlot& slot) {
        for (u32 i = 0; i < dm_obj_in_slot; ++i)
        {
            if (slot.r_id(i) != DetailSlot::ID_Empty && slot.r_id(i) >= objects.size())
                return true;
        }
        return false;
    };
    if (const auto strangers = std::count_if(dtSlots, dtSlots + dtH.slot_count(), stranger))
        Msg("! level.details: %u slots name a model the level does not have, nothing grows of it", u32(strangers));

    // Initialize 'vis' and 'cache'
    for (u32 i = 0; i < 3; ++i)
        m_visibles[i].resize(objects.size());
    cache_Initialize();

    // Make dither matrix
    bwdithermap(2, dither);

    // Hardware specific optimizations
    hw_Load();
    u32 vertexOffset = 0;
    u32 indexOffset = 0;
    for (const CDetail* object : objects)
    {
        m_objectVertexOffsets.push_back(vertexOffset);
        m_objectIndexOffsets.push_back(indexOffset);
        vertexOffset += u32(hw_GeometryCopies()) * object->number_vertices;
        indexOffset += u32(hw_GeometryCopies()) * object->number_indices;
    }
    // [gpu] line: the grass passes' CPU time per frame, every context.
    CGpuTimers::RegisterField("grass_cpu", [] {
        CDetailManager* details = RImplementation.Details;
        if (!details)
            return 0.f;
        const u64 ticks = details->m_render_ticks.exchange(0, std::memory_order_relaxed);
        const u32 frames = details->m_render_frames.exchange(0, std::memory_order_relaxed);
        return frames ? float(double(ticks) * 1000.0 / double(CPU::qpc_freq) / frames) : 0.f;
    });

    // swing desc
    // normal
    swing_desc[0].amp1 = pSettings->r_float("details", "swing_normal_amp1");
    swing_desc[0].amp2 = pSettings->r_float("details", "swing_normal_amp2");
    swing_desc[0].rot1 = pSettings->r_float("details", "swing_normal_rot1");
    swing_desc[0].rot2 = pSettings->r_float("details", "swing_normal_rot2");
    swing_desc[0].speed = pSettings->r_float("details", "swing_normal_speed");
    // fast
    swing_desc[1].amp1 = pSettings->r_float("details", "swing_fast_amp1");
    swing_desc[1].amp2 = pSettings->r_float("details", "swing_fast_amp2");
    swing_desc[1].rot1 = pSettings->r_float("details", "swing_fast_rot1");
    swing_desc[1].rot2 = pSettings->r_float("details", "swing_fast_rot2");
    swing_desc[1].speed = pSettings->r_float("details", "swing_fast_speed");

    // Optional x64-pack override: system.ltx is sealed inside the base archives, and the mod's
    // authored fast-set was tuned against an engine that ignored amplitudes entirely. Retuned
    // values travel in their own data file instead of a magic constant here.
    if (FS.exist("$game_config$", "dead_air_x64_details.ltx"))
    {
        string_path fn;
        FS.update_path(fn, "$game_config$", "dead_air_x64_details.ltx");
        CInifile ini(fn, TRUE);
        const auto rd = [&ini](pcstr key, float def) {
            return ini.line_exist("details", key) ? ini.r_float("details", key) : def;
        };
        swing_desc[0].amp1 = rd("swing_normal_amp1", swing_desc[0].amp1);
        swing_desc[0].amp2 = rd("swing_normal_amp2", swing_desc[0].amp2);
        swing_desc[0].rot1 = rd("swing_normal_rot1", swing_desc[0].rot1);
        swing_desc[0].rot2 = rd("swing_normal_rot2", swing_desc[0].rot2);
        swing_desc[0].speed = rd("swing_normal_speed", swing_desc[0].speed);
        swing_desc[1].amp1 = rd("swing_fast_amp1", swing_desc[1].amp1);
        swing_desc[1].amp2 = rd("swing_fast_amp2", swing_desc[1].amp2);
        swing_desc[1].rot1 = rd("swing_fast_rot1", swing_desc[1].rot1);
        swing_desc[1].rot2 = rd("swing_fast_rot2", swing_desc[1].rot2);
        swing_desc[1].speed = rd("swing_fast_speed", swing_desc[1].speed);
        Msg("* [details] swing overridden from dead_air_x64_details.ltx");
    }
}
void CDetailManager::Unload()
{
    WaitForCalc();

    hw_Unload();

    for (CDetail* detailObject : objects)
    {
        detailObject->Unload();
        xr_delete(detailObject);
    }

    objects.clear();
    m_objectRadiusSquared.clear();
    m_objectVertexOffsets.clear();
    m_objectIndexOffsets.clear();
    for (int visibleGroup = 0; visibleGroup != 3; ++visibleGroup)
    {
        m_visibles[visibleGroup].clear();
        m_visibleObjectIds[visibleGroup].clear();
    }
    dtSlots = nullptr;
    if (dtSlotsChunk)
        dtSlotsChunk->close();
    dtSlotsChunk = nullptr;
    FS.r_close(dtFS);
}

extern float r_ssaDISCARD;

// What is drawn of a slot for the next frames, by its distance and the fade across the draw radius.
void CDetailManager::RefreshSlot(Slot& slot, const float dist_sq, const float fade, const float fade_flat)
{
    slot.frame = Device.dwFrame + Random.randI(15, 30);
    slot.drawn = 0;

    // r__grass_fade_flat splits the fade between uniform shrink and height-only: `uniform` is what the footprint
    // loses, and the height takes what is left of the fade, so the total vertical shrink stays the fade.
    const float uniform = 1.f - (1.f - fade) * fade_flat;
    const float height = uniform > 1e-4f ? fade / uniform : 1.f;
    const float cheap = 16.f * r_ssaDISCARD;

    for (u32 index = 0; index < dm_obj_in_slot; ++index)
    {
        SlotPart& part = slot.G[index];
        if (part.id == DetailSlot::ID_Empty)
            continue;

        for (InstanceRowVec& rows : part.r_rows)
            rows.clear();
        // A class the season keeps out for the next days draws nothing: nothing to pack.
        if (m_season_skip[SeasonClass(part.id)])
            continue;

        const float size = m_objectRadiusSquared[part.id] / dist_sq;
        for (const SlotItem& item : part.items)
        {
            const float scale = item.scale * uniform;
            const float ssa = scale * scale * size;
            if (ssa < r_ssaDISCARD)
                continue;

            // The local height is the second element of every row: scaled apart, it lays the plant flat without
            // touching its footprint. The fourth is the position.
            const __m128 factor = _mm_setr_ps(scale, scale * height, scale, 1.f);
            InstanceRows& rows = part.r_rows[ssa > cheap ? item.wave : 0].emplace_back();
            for (u32 i = 0; i < 3; ++i)
                _mm_storeu_ps(&rows.row[i].x, _mm_mul_ps(_mm_load_ps(&item.row[i].x), factor));
            rows.row[3].set(item.sun, item.sun, item.sun, item.hemi);
        }
        for (u32 group = 0; group < 3; ++group)
            slot.drawn |= u16(!part.r_rows[group].empty()) << (index * 3 + group);
    }
}

void CDetailManager::UpdateVisibleM()
{
    for (int visibleGroup = 0; visibleGroup != 3; ++visibleGroup)
    {
        for (const u8 objectId : m_visibleObjectIds[visibleGroup])
            m_visibles[visibleGroup][objectId].clear();
        m_visibleObjectIds[visibleGroup].clear();
    }

    CFrustum View;
    View.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);

    float fade_limit = dm_fade;
    fade_limit = fade_limit * fade_limit;
    // Fade onset as a share of the draw radius (r__grass_fade_start); 0 keeps the stock
    // shrink-from-one-metre. Whatever the share, the band keeps at least twelve metres: the
    // 0.95 of the high presets left four to five metres of an 80-100 m radius, and with the
    // slot cadence of 15-30 frames a bush or a sapling shrank away in three or four visible
    // steps - the "pop" players reported. Grass at twelve metres from the edge is a few
    // pixels tall, so the longer band costs it nothing.
    constexpr float fade_band_min = 12.f;
    const float fade_share_cap = dm_fade > fade_band_min + 1.f ? 1.f - fade_band_min / (dm_fade - 1.f) : 0.f;
    const float fade_share = std::min(ps_r__grass_fade_start, fade_share_cap);
    float fade_start = 1.f + (dm_fade - 1.f) * fade_share;
    fade_start = fade_start * fade_start;
    float fade_range = fade_limit - fade_start;

    const float fade_flat = 1.f - ps_r__grass_fade_flat;

    RImplementation.BasicStats.DetailVisibility.Begin();
    const u32 frame = Device.dwFrame;
    const int across = dm_cache1_line;
    u32 groups_seen = 0;
    for (int group = 0; group < across * across; ++group, groups_seen >>= 1)
    {
        if (group % CullBoxes::COUNT == 0)
            groups_seen = View.see(m_group_boxes[group / CullBoxes::COUNT]);
        const SlotGroup& cells = m_groups[group];
        if (!cells.filled || !(groups_seen & 1))
            continue;

        Slot* const* const first = &cell(group % across * dm_cache1_count, group / across * dm_cache1_count);
        for (u32 slots = View.see(cells.boxes) & cells.filled; slots; slots &= slots - 1)
        {
            const u32 place = std::countr_zero(slots);
            Slot& S = *first[place / dm_cache1_count * dm_cache_line + place % dm_cache1_count];
            if (frame > S.frame)
            {
                const float dist_sq = EYE.distance_to_sqr(S.vis.sphere.P);
                if (dist_sq > fade_limit || !RImplementation.HOM.visible(S.vis.box, S.hom_frame))
                    continue;
                const float alpha = dist_sq < fade_start ? 0.f : (dist_sq - fade_start) / fade_range;
                RefreshSlot(S, dist_sq, ps_detail_scale_on_fade ? 1.f : 1.f - alpha, fade_flat);
            }
            else if (!S.drawn || !RImplementation.HOM.visible(S.vis.box, S.hom_frame))
                continue;

            for (u32 lists = S.drawn; lists; lists &= lists - 1)
            {
                const u32 list = std::countr_zero(lists);
                SlotPart& part = S.G[list / 3];
                VisiblePartVec& visible = m_visibles[list % 3][part.id];
                if (visible.empty())
                    m_visibleObjectIds[list % 3].push_back(static_cast<u8>(part.id));
                visible.push_back({ &part.r_rows[list % 3], &S });
            }
        }
    }
    for (auto& visibleObjectIds : m_visibleObjectIds)
        std::sort(visibleObjectIds.begin(), visibleObjectIds.end());
    RImplementation.BasicStats.DetailVisibility.End();
}

bool CDetailManager::HasRenderableDetails() const
{
    return dtFS && psDeviceFlags.is(rsDrawDetails);
}

bool CDetailManager::IsPartVisible(const VisiblePart& part, const CFrustum* frustum, u32 context_id)
{
    if (!frustum)
        return true;

    SlotGroup& cells = m_groups[part.slot->group];
    if (cells.stamp[context_id] != m_vis_stamp[context_id])
    {
        cells.stamp[context_id] = m_vis_stamp[context_id];
        cells.seen[context_id] = u16(frustum->see(cells.boxes));
    }
    return cells.seen[context_id] >> part.slot->place & 1;
}

void CDetailManager::UpdateRenderState()
{
    if (m_render_state_frame == Device.dwFrame)
        return;
    WaitForCalc();
    // What the previous frame drew with, for the motion vectors. After a frame without an
    // update (the menu, a load) or on a history reset there is nothing to reproject from: the
    // new values below stand for both.
    const bool continuous = m_render_state_frame + 1 == Device.dwFrame && !detail_history_reset();
    m_render_state_frame = Device.dwFrame;
    m_render_frames.fetch_add(1, std::memory_order_relaxed);
    m_time_pos_prev = m_time_pos;
    m_wind_dir1_prev = m_wind_dir1;
    m_wind_dir2_prev = m_wind_dir2;

    const env::WindFrame& air = env::frame().wind;
    // The effective-wind service supplies the real-life variability (minute trends, waves,
    // discrete gusts) inside the weather envelope; the slope here is deliberately steep,
    // because a storm read as near-calm through three multiplied moderating layers.
    //
    // The floors are the part that had to go. At 0.28 and 0.70 a meadow in a literal dead calm
    // still ran at a third of its storm amplitude with the oscillator turning at three quarters
    // speed - the whole range from nothing to a gale bought a 35 per cent change, and tall marsh
    // reed, whose tip travels with its real height, looked stormy in every weather.
    const float wind_norm = 0.03f + 1.50f * air.norm;
    const float whip = 0.30f + 1.20f * air.norm;

    float delta = Device.fTimeGlobal - m_global_time_old;
    if (delta < 0.f || delta > 1.f)
        delta = 0.03f;
    m_global_time_old = Device.fTimeGlobal;
    // Frozen wind holds the grass as well; a wind reseed (its clock jumps back) restarts the
    // phase, so reseed + freeze gives the same meadow in every run (QA frame parity).
    static float wind_time_seen = 0.f;
    if (air.time < wind_time_seen)
        m_time_rot_1 = m_time_rot_2 = m_time_pos = m_time_pos_prev = 0.f;
    wind_time_seen = air.time;
    if (air.frozen)
        delta = 0.f;

    // The swing preset (calm vs storm set) follows the smoothed gustiness from the wind service.
    swing_current.lerp(swing_desc[0], swing_desc[1], air.gust_smooth);

    // Phase advances FASTER in strong wind (grass whips, not just leans): the factor scales the
    // accumulator increments, so a changing wind never jumps the phase.
    m_time_rot_1 += PI_MUL_2 * delta * whip / swing_current.rot1;
    m_time_rot_2 += PI_MUL_2 * delta * whip / swing_current.rot2;
    m_time_pos += delta * swing_current.speed * whip;

    // Direction comes from the service (weather heading + its own bounded wander); the two wave
    // groups get a small fixed split so the field does not move as one sheet.
    constexpr float group_split = deg2rad(4.f);
    const float dir1 = air.dir + group_split;
    const float dir2 = air.dir - group_split;

    m_wind_dir1.set(_sin(dir1), 0.f, _cos(dir1), 0.f).normalize().mul(swing_current.amp1 * wind_norm);
    m_wind_dir2.set(_sin(dir2), 0.f, _cos(dir2), 0.f).normalize().mul(swing_current.amp2 * wind_norm);
    if (!continuous)
    {
        m_time_pos_prev = m_time_pos;
        m_wind_dir1_prev = m_wind_dir1;
        m_wind_dir2_prev = m_wind_dir2;
    }
    // The season of the stock classes and the blades' frame state, before the calc task and the
    // passes of this frame read them.
    StockSeasonUpdate();
    if (m_blades)
        da_grass_frame_latch();

    // Publish "how much green is around" for the vegetation-audio layer: the visible stock parts
    // (~600 read as a full meadow) weighted by what the season keeps of their class, plus the share of
    // blade grass around the camera the calc task measured.
    float visible_count = 0.f;
    for (const auto& list : m_visibles)
        for (u32 object = 0; object < list.size(); ++object)
            visible_count += float(list[object].size()) * m_stock_season[SeasonClass(object)].x;
    const float blades = m_blades ? da_grass_green() : 0.f;
    env::feedback().green.store(clampr(visible_count / 600.f + blades, 0.f, 1.f), std::memory_order_relaxed);
}

void CDetailManager::Render(CBackend& cmd_list, const bool collectStats, const CFrustum* frustum, const u32 dumps)
{
    if (!HasRenderableDetails())
        return;
    const u64 started = CPU::QPC();

    // A new frustum invalidates every cached slot answer at once, without touching them -
    // this context's answers, and only this context's.
    ++m_vis_stamp[cmd_list.context_id];

    WaitForCalc();

    if (collectStats)
    {
        RImplementation.BasicStats.DetailRender.Begin();
        RImplementation.BasicStats.DetailCount = 0;
    }

    cmd_list.set_CullMode(CULL_NONE);
    cmd_list.set_xform_world(Fidentity);
    const bool previousDetailRendering = cmd_list.detailRendering;
    cmd_list.detailRendering = true;
    hw_Render(cmd_list, collectStats, frustum, dumps);
    cmd_list.detailRendering = previousDetailRendering;
    cmd_list.set_CullMode(CULL_CCW);

    if (collectStats)
        RImplementation.BasicStats.DetailRender.End();
    m_render_ticks.fetch_add(CPU::QPC() - started, std::memory_order_relaxed);
}

void CDetailManager::WaitForCalc() { TaskScheduler->Wait(m_calc); }

namespace
{
// How far around a presser to look for a tuft: a boot's reach, matching the press motor's
// own footprint (Actor.cpp).
constexpr float k_veg_probe_r = 0.55f;
// Minimum WORLD height of a detail instance for it to count as something you brush through.
// Below this it is ground clutter - gravel, twigs, moss patches - which a road is full of
// and which must not rustle. Picked off the level's own model heights (-wvdbg dumps them).
constexpr float k_veg_min_height = 0.25f;
// How far below the feet a tuft's top may be and still be brushed. The shader fades a press
// out over the metre below the presser (da_wind_motors.h); the sound is one bit, so it stops
// at the half-way point of that fade - which is what tells a boot in the grass from a boot on
// a crate standing in it.
constexpr float k_veg_below_feet = 0.5f;
// And how far ABOVE the feet a tuft's ROOT may sit and still be brushed. A boot brushes what
// grows at the height it walks on; grass rooted well over your head grows on whatever you are
// walking UNDER - a ledge, a roof, the terrain above an interior - and you are not touching it.
// Reported from the field as a rustle at every step inside a windowless concrete room with the
// map's grass overhead: only the tuft's TOP was tested, so anything high enough passed.
// A step's worth of slack, so a verge above a kerb still counts.
constexpr float k_veg_above_feet = 0.5f;
} // namespace

void CDetailManager::DispatchMTCalc()
{
    if (!dtFS || !psDeviceFlags.is(rsDrawDetails))
        return;

    if (m_calc_scheduled_frame == Device.dwFrame || !TaskScheduler->IsFinished(m_calc))
        return;

    m_calc_scheduled_frame = Device.dwFrame;
    const Fvector eye = Device.vCameraPosition;
    const env::WindFrame& air = env::frame().wind;
    std::copy(std::begin(air.presses), std::end(air.presses), m_wind_probes);

    if (!da_voxel_changed(m_voxel_serial, m_dug))
        m_dug.invalidate();

    m_calc = TaskScheduler->AddTask("grass: cells", [this, eye]
    {
        EYE = eye;

        const int s_x = iFloor(EYE.x / dm_slot_size + .5f);
        const int s_z = iFloor(EYE.z / dm_slot_size + .5f);

        RImplementation.BasicStats.DetailCache.Begin();
        cache_Update(s_x, s_z, EYE);
        RImplementation.BasicStats.DetailCache.End();

        UpdateVisibleM();
        // The blades' tiles of this frame (da_grass_blades.cpp).
        if (m_blades)
            da_grass_calc(EYE);

        // Whether there is grass under each walker, for the rustle of its steps (WindVegSound). The tufts near the feet
        // are walked and judged each by its own height: what a boot brushes through is tall, and a slot, two metres
        // wide, straddles the verge of a road and holds gravel and litter as well.
        {
            static const bool wvdbg = !!strstr(Core.Params, "-wvdbg");
            for (u32 i = 0; i < std::size(m_wind_probes); ++i)
            {
                const auto& m = m_wind_probes[i];
                if (!m.bends)
                    continue;

                float vegetation = 0.f;
                // -wvdbg: the nearest tall tuft the disc saw, whether or not it was accepted -
                // the answer to "why does this room rustle" is its height against the feet.
                float dbg_root = 0.f, dbg_top = 0.f, dbg_d2 = flt_max;
                // Only the slots the search disc actually touches (it is smaller than a cell,
                // so at most four), each clamped into the cache the same way as before.
                const int lo_x = iFloor((m.pos.x - k_veg_probe_r) / dm_slot_size + .5f) - s_x;
                const int hi_x = iFloor((m.pos.x + k_veg_probe_r) / dm_slot_size + .5f) - s_x;
                const int lo_z = iFloor((m.pos.z - k_veg_probe_r) / dm_slot_size + .5f) - s_z;
                const int hi_z = iFloor((m.pos.z + k_veg_probe_r) / dm_slot_size + .5f) - s_z;
                for (int cz = lo_z; cz <= hi_z && vegetation == 0.f; ++cz)
                {
                    for (int cx = lo_x; cx <= hi_x && vegetation == 0.f; ++cx)
                    {
                        if (abs(cx) >= int(dm_size) || abs(cz) >= int(dm_size))
                            continue;
                        Slot* s = cache_Query(cx, cz);
                        // A slot still queued for decompression carries no items yet.
                        if (!s || s->empty || s->type != stReady)
                            continue;
                        for (const auto& part : s->G)
                        {
                            if (part.items.empty() || part.id >= objects.size())
                                continue;
                            // Model height scales with the instance, so this is the tuft's
                            // real height in the world.
                            const CDetail* obj = objects[part.id];
                            if (!obj)
                                continue;
                            // What the season leaves of the class: the shaders' keep, height and
                            // burial, on the CPU (a buried or wintered-away tuft does not rustle).
                            const u32 season_class = SeasonClass(part.id);
                            const Fvector4& season = m_stock_season[season_class];
                            if (season.x <= 0.f)
                                continue;
                            const float model_h = (obj->bv_bb.vMax.y - obj->bv_bb.vMin.y) * season.y;
                            for (const SlotItem& it : part.items)
                            {
                                const Fvector at = it.position();
                                if (model_h * it.scale < k_veg_min_height)
                                    continue;
                                if (detail_stock_u(at.x, at.z) >= season.x)
                                    continue;
                                // The tuft has to straddle the height the feet are at: its top
                                // above them (grass a storey down is not brushed) AND its root
                                // not above them (grass a storey up is not brushed either).
                                const float root = at.y;
                                const float top = root + model_h * it.scale;
                                if (m_stock_snow > 0.f)
                                {
                                    const float h_top = obj->bv_bb.vMax.y * it.scale * season.y;
                                    const float hide = std::max(m_stock_hide_abs[season_class], season.z * h_top - season.w);
                                    if (da_snow_depth_at(at.x, at.z) >= hide)
                                        continue;
                                }
                                if (wvdbg)
                                {
                                    const float sx = at.x - m.pos.x;
                                    const float sz = at.z - m.pos.z;
                                    const float s_d2 = sx * sx + sz * sz;
                                    if (s_d2 <= k_veg_probe_r * k_veg_probe_r && s_d2 < dbg_d2)
                                    {
                                        dbg_d2 = s_d2;
                                        dbg_root = root;
                                        dbg_top = top;
                                    }
                                }
                                if (top < m.pos.y - k_veg_below_feet)
                                    continue;
                                if (root > m.pos.y + k_veg_above_feet)
                                    continue;
                                const float dx = at.x - m.pos.x;
                                const float dz = at.z - m.pos.z;
                                if (dx * dx + dz * dz <= k_veg_probe_r * k_veg_probe_r)
                                {
                                    vegetation = 1.f;
                                    break;
                                }
                            }
                            if (vegetation > 0.f)
                                break;
                        }
                    }
                }
                // The blades: no tufts to walk, the slot's grass, the season and the snow decide.
                if (vegetation == 0.f && m_blades && da_grass_brushes(m.pos, k_veg_probe_r, k_veg_min_height,
                                                         k_veg_below_feet, k_veg_above_feet))
                    vegetation = 1.f;
                if (wvdbg && dbg_d2 < flt_max)
                    Msg("* [wind-veg] probe[%u]: feet=%.2f nearest tuft root=%.2f top=%.2f -> veg=%.0f", i,
                        m.pos.y, dbg_root, dbg_top, vegetation);
                env::feedback().press_grass[i].store(vegetation, std::memory_order_relaxed);
            }
        }
    });
}
} // namespace xray::render

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The lamp shadow cache (da_smap_cache.h). A stock face walks the level and draws every static caster in its frustum each
// frame: an indoor hall's chandelier alone costs the game thread a quarter of the frame. A face whose transform and size
// have held keeps its statics' depth in a slot of a page; the frame copies that into the light's rect of the live map and
// draws what moves on top. A face costs the game thread per draw, whatever its size, so the small faces take the slots
// first. The copy is texel for texel: the slot is drawn at the face's own size with the same bias, so the shadow cannot
// differ from the stock one.

#include "stdafx.h"

#include "da_smap_cache.h"
#include "Layers/Vulkan/Render/SquarePages.h"
#include "Layers/Vulkan/Render/blenders/blender_da_smap_cache.h"
#include "Layers/Vulkan/Render/light.h"
#include "xrCore/Threading/TaskManager.hpp"
#include "xrCore/Tuning.h"

namespace xray::render
{
namespace
{
constexpr u32 kPageSide = 2048;
constexpr u32 kPages = 8; // 128 MB: a hall with a hundred faces takes 26 Mtexel of slots
constexpr u32 kMinSlot = 32;
// After a page the card had no memory for, milliseconds.
constexpr u32 kRefused = 30000;

using SlotPages = SquarePages<kPageSide, kMinSlot, kPages>;

// configs\engine\lamp_shadows.ltx
struct KeptFaces
{
    std::array<u32, 12> sizes;
    Ivector2 size_stays; // per cent
    u32 kept; // milliseconds

    void Read(const Tuning::Section& in)
    {
        in(sizes, "sizes", kMinSlot, kPageSide);
        in(size_stays, "size_stays", 1, 1000);
        in(kept, "kept");
    }
};
const Tuning::Table<KeptFaces> g_kept{"engine_lamp_shadows_kept"};

struct LampSlot
{
    light* owner = nullptr;
    SlotPages::Square square;
    u32 used = 0; // the frame it was last copied
    u32 used_at = 0; // and its time
};

struct PageImage
{
    gvk::Texture2D* texture = nullptr;
    gvk::DepthStencilView* depth = nullptr;

    void release()
    {
        _RELEASE(depth);
        _RELEASE(texture);
    }
};

struct LampPage
{
    PageImage image;
    ref_texture texture; // what its shader reads it by
    ref_shader shader;
    u32 used_at = 0;
};

// The page a job makes. A frame takes it in, or whoever ends the cache throws it away.
struct PageJob
{
    TaskHandle task;
    PageImage image;
    u32 page = kPages; // kPages: no job
};

struct LampCache
{
    LampPage pages[kPages];
    SlotPages squares;
    xr_vector<LampSlot> slots;
    xr_vector<s32> free_slots;
    PageJob job;
    gvk::Texture2DDesc page_desc{};
    gvk::DepthStencilViewDesc depth_desc{};
    u32 refused_at = 0;
    bool refused = false;
    // The quad over the viewport, its own vertices: the lamps' faces record it on worker threads (r2_R_lights.cpp),
    // where the shared dynamic stream cannot be locked.
    VertexStagingBuffer quad_vertices;
    ref_geom quad;
};
LampCache* g_cache = nullptr;

void free_slot(s32 index)
{
    LampSlot& slot = g_cache->slots[index];
    slot.owner->smap_cache.slot = -1;
    g_cache->squares.give(slot.square);
    slot = {};
    g_cache->free_slots.push_back(index);
}

void close_page(u32 page)
{
    for (s32 i = 0; i < s32(g_cache->slots.size()); ++i)
        if (g_cache->slots[i].owner && g_cache->slots[i].square.page == page)
            free_slot(i);
    g_cache->squares.close(page);
    g_cache->pages[page].texture->surface_set(nullptr);
    g_cache->pages[page].image.release();
}

// The job's page is let go of; a job that runs is waited for.
void drop_job()
{
    PageJob& job = g_cache->job;
    if (job.page == kPages)
        return;
    TaskScheduler->Wait(job.task);
    job.image.release();
    job = {};
}

// The next page, when there is one, no other is being made and the card did not just refuse one. True: the faces of
// this frame wait for it.
bool ask_page()
{
    PageJob& job = g_cache->job;
    if (job.page != kPages)
        return true;
    if (g_cache->refused && Device.dwTimeContinual - g_cache->refused_at < kRefused)
        return false;
    u32 page = 0;
    while (page < kPages && g_cache->squares.is_open(page))
        ++page;
    if (page == kPages)
        return false;
    job.page = page;
    job.task = TaskScheduler->AddJob(JobPriority::High, "lamp shadows: page",
        [&image = job.image, &desc = std::as_const(g_cache->page_desc), &depth = std::as_const(g_cache->depth_desc)] {
            if (gvk::Failed(HW.pDevice->CreateTexture2D(&desc, nullptr, &image.texture)) ||
                gvk::Failed(HW.pDevice->CreateDepthStencilView(image.texture, &depth, &image.depth)))
                image.release();
        });
    return true;
}

// The least recently copied slot, none of this frame's; -1 when all are.
s32 oldest_slot()
{
    s32 oldest = -1;
    for (s32 i = 0; i < s32(g_cache->slots.size()); ++i)
    {
        const LampSlot& s = g_cache->slots[i];
        if (s.owner && s.used != Device.dwFrame && (oldest < 0 || s.used < g_cache->slots[oldest].used))
            oldest = i;
    }
    return oldest;
}

// A slot for the light, -1 when there is none this frame. A slot no face has used for long makes way first, then the
// cache takes another page, and with all of them open the least recently used slots go.
s32 alloc_slot(light* L, u32 face)
{
    const u32 side = SlotPages::side_for(face);
    SlotPages::Square square;
    while (!g_cache->squares.take(side, square))
    {
        const s32 oldest = oldest_slot();
        const bool idle = oldest >= 0 && Device.dwTimeContinual - g_cache->slots[oldest].used_at >= g_kept->kept;
        if (!idle && ask_page())
            return -1;
        if (oldest < 0)
            return -1;
        free_slot(oldest);
    }
    s32 index;
    if (!g_cache->free_slots.empty())
    {
        index = g_cache->free_slots.back();
        g_cache->free_slots.pop_back();
    }
    else
    {
        index = s32(g_cache->slots.size());
        g_cache->slots.emplace_back();
    }
    g_cache->slots[index] = { L, square };
    return index;
}

void touch(LampSlot& slot)
{
    slot.used = Device.dwFrame;
    slot.used_at = g_cache->pages[slot.square.page].used_at = Device.dwTimeContinual;
}

bool same(const Fmatrix& a, const Fmatrix& b)
{
    const float* pa = a[0];
    const float* pb = b[0];
    for (u32 i = 0; i < 16; ++i)
        if (_abs(pa[i] - pb[i]) > 1e-5f * (1.f + _abs(pa[i])))
            return false;
    return true;
}

// Over the viewport: the face's square from the slot's corner on, or the far plane.
void draw_quad(CBackend& cmd_list, const LampSlot& slot, u32 size, bool clear)
{
    const SlotPages::Square& square = slot.square;
    cmd_list.set_CullMode(CULL_NONE);
    cmd_list.set_Element(g_cache->pages[square.page].shader->E[0]);
    cmd_list.set_c("da_smap_blit", float(square.x), float(square.y), float(size), clear ? 1.f : 0.f);
    cmd_list.set_Geometry(g_cache->quad);
    cmd_list.Render(gvk::PT_TRIANGLELIST, 0, 0, 4, 0, 2);
    cmd_list.set_CullMode(CULL_CCW);
}
} // namespace

void da_smap_cache_create(const CRT& live)
{
    // Its shader ships with the content: an archive older than the binaries has none, and the lamps keep the stock
    // faces then.
    if (!shader_file_exists("da_smap_cache.ps"))
        return;

    g_cache = xr_new<LampCache>();
    // A slot is copied into the live map texel for texel: the pages have its format.
    live.pSurface->GetDesc(&g_cache->page_desc);
    g_cache->page_desc.Width = g_cache->page_desc.Height = kPageSide;
    g_cache->page_desc.ArraySize = 1;
    gvk::DepthStencilViewDesc live_depth{};
    live.dsv_all->GetDesc(&live_depth);
    g_cache->depth_desc.Format = live_depth.Format;
    g_cache->depth_desc.ViewDimension = gvk::DSV_DIMENSION_TEXTURE2D;

    for (u32 i = 0; i < kPages; ++i)
    {
        LampPage& page = g_cache->pages[i];
        string32 name;
        xr_sprintf(name, r2_RT_smap_cache "%u", i);
        page.texture = RImplementation.Resources->_CreateTexture(name);
        CBlender_da_smap_cache blender(name);
        page.shader.create(&blender, "r2" DELIMITER "da_smap_cache");
    }

    FVF::TL quad[4];
    quad[0].set(-1.f, 1.f, 0.f, 1.f, 0u, 0.f, 0.f);
    quad[1].set(-1.f, -1.f, 0.f, 0.f, 0u, 0.f, 0.f);
    quad[2].set(1.f, 1.f, 1.f, 1.f, 0u, 0.f, 0.f);
    quad[3].set(1.f, -1.f, 1.f, 0.f, 0u, 0.f, 0.f);
    g_cache->quad_vertices.Create(sizeof(quad));
    memcpy(g_cache->quad_vertices.Map(), quad, sizeof(quad));
    g_cache->quad_vertices.Unmap(true);
    g_cache->quad.create(FVF::F_TL, g_cache->quad_vertices, RImplementation.QuadIB);
}

void da_smap_cache_destroy()
{
    if (!g_cache)
        return;
    da_smap_cache_empty();
    g_cache->quad.destroy();
    g_cache->quad_vertices.Release();
    xr_delete(g_cache);
}

void da_smap_cache_frame()
{
    if (!g_cache)
        return;
    PageJob& job = g_cache->job;
    if (job.page != kPages && TaskScheduler->IsFinished(job.task))
    {
        g_cache->refused = !job.image.texture;
        g_cache->refused_at = Device.dwTimeContinual;
        if (job.image.texture)
        {
            LampPage& page = g_cache->pages[job.page];
            page.image = job.image;
            page.image.texture->SetDebugName(page.texture->cName.c_str());
            page.texture->surface_set(page.image.texture);
            page.used_at = Device.dwTimeContinual;
            g_cache->squares.open(job.page);
        }
        job = {};
    }
    for (u32 i = 0; i < kPages; ++i)
        if (g_cache->squares.is_open(i) && Device.dwTimeContinual - g_cache->pages[i].used_at >= g_kept->kept)
            close_page(i);
}

u32 da_smap_cache_size(u32 raw, u32 previous)
{
    const std::array<u32, 12>& ladder = g_kept->sizes;
    if (!ps_r__light_shadow_cache)
        return raw;
    // Kept while the wanted size stays near it: the steps are closer to each other than that, so the bands overlap.
    const u32 from = u32(g_kept->size_stays.x), to = u32(g_kept->size_stays.y);
    for (const u32 step : ladder)
        if (step == previous && raw * 100 >= step * from && raw * 100 <= step * to)
            return step;
    u32 best = ladder[0];
    float best_d = flt_max;
    for (const u32 step : ladder)
    {
        const float d = _abs(logf(float(raw) / float(step)));
        if (d < best_d)
            best_d = d, best = step;
    }
    return best;
}

// QA (r__light_shadow_cache 2): the faces of each mode, logged every 60 frames.
static u32 g_counts[3]{}, g_counted_frame = 0, g_moving = 0, g_full = 0, g_texels = 0;
static void count(DaSmapCache mode)
{
    if (ps_r__light_shadow_cache < 2 || !g_cache)
        return;
    if (g_counted_frame != Device.dwFrame)
    {
        if (g_counted_frame % 60 == 0 && g_counted_frame)
        {
            u32 pages = 0;
            for (u32 i = 0; i < kPages; ++i)
                pages += g_cache->squares.is_open(i);
            Msg("* [smap cache] frame %u: stock %u (moving %u, no room %u), fill %u, use %u, %u Mtexel of faces, %u of %u pages",
                g_counted_frame, g_counts[0], g_moving, g_full, g_counts[1], g_counts[2], g_texels >> 20, pages, kPages);
        }
        g_counts[0] = g_counts[1] = g_counts[2] = g_moving = g_full = g_texels = 0;
        g_counted_frame = Device.dwFrame;
    }
    ++g_counts[u32(mode)];
}

static DaSmapCache decide(light* L);

DaSmapCache da_smap_cache_mode(light* L)
{
    const DaSmapCache mode = decide(L);
    count(mode);
    return mode;
}

static DaSmapCache decide(light* L)
{
    light::SmapCache& c = L->smap_cache;
    c.mode = u8(DaSmapCache::off);
    // How long the face has held still: a swinging lamp or the torch never settles and keeps the stock face.
    c.still = same(c.last, L->X.S.combine) ? c.still + 1 : 0;
    c.last = L->X.S.combine;
    if (!ps_r__light_shadow_cache || !g_cache)
        return DaSmapCache::off;

    if (c.slot >= 0 && c.size == L->X.S.size && same(c.combine, L->X.S.combine))
    {
        touch(g_cache->slots[c.slot]);
        c.mode = u8(DaSmapCache::use);
        return DaSmapCache::use;
    }
    g_texels += L->X.S.size * L->X.S.size;
    if (c.still < 2)
    {
        ++g_moving;
        return DaSmapCache::off;
    }
    if (c.slot >= 0 && g_cache->slots[c.slot].square.side < L->X.S.size)
        free_slot(c.slot);
    if (c.slot < 0)
        c.slot = alloc_slot(L, L->X.S.size);
    if (c.slot < 0)
    {
        ++g_full;
        return DaSmapCache::off;
    }
    c.size = L->X.S.size;
    c.combine = L->X.S.combine;
    touch(g_cache->slots[c.slot]);
    c.mode = u8(DaSmapCache::fill);
    return DaSmapCache::fill;
}

void da_smap_cache_fill_begin(CBackend& cmd_list, light* L)
{
    const LampSlot& slot = g_cache->slots[L->smap_cache.slot];
    const u32 size = L->X.S.size;
    RImplementation.Target->u_setrt(cmd_list, kPageSide, kPageSide, nullptr, nullptr, nullptr, g_cache->pages[slot.square.page].image.depth);
    cmd_list.SetViewport({ float(slot.square.x), float(slot.square.y), float(size), float(size), 0.f, 1.f });
    cmd_list.set_Stencil(FALSE);
    cmd_list.set_ColorWriteEnable(FALSE);
    draw_quad(cmd_list, slot, size, true);
}

void da_smap_cache_copy(CBackend& cmd_list, light* L)
{
    draw_quad(cmd_list, g_cache->slots[L->smap_cache.slot], L->X.S.size, false);
}

void da_smap_cache_release(light* L)
{
    if (L->smap_cache.slot >= 0)
        free_slot(L->smap_cache.slot);
}

void da_smap_cache_forget()
{
    if (!g_cache)
        return;
    for (s32 i = 0; i < s32(g_cache->slots.size()); ++i)
        if (g_cache->slots[i].owner)
            free_slot(i);
}

void da_smap_cache_empty()
{
    if (!g_cache)
        return;
    drop_job();
    for (u32 i = 0; i < kPages; ++i)
        if (g_cache->squares.is_open(i))
            close_page(i);
}
} // namespace xray::render

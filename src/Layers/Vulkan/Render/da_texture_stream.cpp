// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Mip streaming of the world's textures (da_texture_stream.h). The loaders (docs/dead-air/ASSETS.md) bring the files and
// the chains passes asked for; the main thread swaps them in between frames, a few frames' worth at a time, and gives the
// chains no pass has bound for long back to their tails: after a while, and sooner while the video memory is short.
#include "stdafx.h"
#include "da_texture_stream.h"
#include "Layers/Vulkan/Render/FrameAPI.h"
#include "Layers/Vulkan/Core/gvk_memory.h"
#include "da_texload.h"
#include "da_temporal.h"
#include "CameraApproach.h"
#include "xrAssets/Lane.h"
#include "xrCore/Hitches.h"
#include "xrCore/Tuning.h"
#include "xrEngine/da_media.h"

#include <bit>
#include <limits>
#include <memory>
#include <mutex>

namespace xray::render
{
namespace
{
constexpr u32 kPresets = 5;

// configs\engine\texture_streaming.ltx
struct Streaming
{
    std::array<float, kPresets> texels_per_pixel;
    u32 tail;
    Fvector2 load_time;
    float first_load_time;
    u32 bind_frames, look_frames;
    // A chain no pass bound for the first gives way to its tail; one whose level no draw needed for the second (no draw
    // nearer than half the distance it was loaded for) steps one level down. A level that came less than `held` ago stays.
    u32 unbound_kept, unneeded_kept, held;
    u32 short_unbound_kept, short_unneeded_kept;
    u32 short_at, free_to, holes_most; // megabytes
    xr_vector<xr_string> whole;

    void Read(const Tuning::Section& in)
    {
        in(texels_per_pixel, "texels_per_pixel", 0.1f, 64.f);
        in(tail, "tail", 16, 1024);
        tail = std::bit_floor(tail);
        in(load_time, "load_time", 0.f, 60.f);
        in(first_load_time, "first_load_time");
        in(bind_frames, "bind_frames");
        in(look_frames, "look_frames");
        in(unbound_kept, "unbound_kept");
        in(unneeded_kept, "unneeded_kept");
        in(held, "held");
        in(short_unbound_kept, "short_unbound_kept");
        in(short_unneeded_kept, "short_unneeded_kept");
        in(short_at, "short_at");
        in(free_to, "free_to");
        in(holes_most, "holes_most");
        in(whole, "whole");
    }
};
const Tuning::Table<Streaming> g_streaming{"engine_texture_streaming"};

// Where the camera will be when a level asked for now has come.
CameraApproach& approach()
{
    static CameraApproach ahead{g_streaming->load_time.x, g_streaming->load_time.y, g_streaming->first_load_time};
    return ahead;
}

enum class Ask : u8
{
    // The level its draws need above the bound one.
    Level,
    // One level down, for no draw needs the bound one.
    Down,
    // The bound level again, out of a block being emptied.
    Move,
    // Its file: the new season's, or the first one.
    File,
};
} // namespace

// One thing a texture waits for. The texture knows it (CTexture::m_request) from the request until it is bound, and it knows
// the texture until then or until the texture forgets it; both under the stream's lock.
struct DaTextureRequest
{
    CTexture* texture;
    shared_str name;
    Ask ask;
    // Of a batch of a level's load (the journal's).
    bool batch = false;
    // Its first file: until it comes the texture has none.
    bool first = false;
    // Known once a loader took it.
    bool begun = false;
    // The level wanted (0: whole); what came, its top mip's larger side.
    u32 level = 0;
    u32 top = 0;
    gvk::Resource* surface{};
    gvk::ShaderResourceView* view{};
    // A file: `base` its tail or whole chain, `surface` the level above its tail that was bound or is needed already
    // (`level`, the whole chain for a pinned texture). One that is no picture is the main thread's to open.
    bool pinned = false;
    bool whole = false;
    bool picture = true;
    gvk::Resource* base{};
    gvk::ShaderResourceView* baseView{};
    DaTextureTail tail;
    u32 mem = 0;
    // When it was asked for in play, by the device's continual time; behind the loading screen zero.
    u32 asked = 0;
    Assets::Ticket ticket;
};

namespace
{
struct Stream
{
    std::mutex lock;
    // Loaded, to be bound between frames.
    xr_vector<std::unique_ptr<DaTextureRequest>> done;
    // How many textures lost their files so far. A shader that was whole then is whole while it stays the same.
    std::atomic<u32> unloaded{1};
    // One came: it is bound at once, for its model waits to be drawn.
    bool first_came = false;
    u32 lastSwap = 0;
    u32 lastScan = 0;
    // A unit of an object's radius over its distance, in pixels of its diameter on the screen.
    float pxPerUnit = 0.f;
    u32 preset = kPresets - 1;
    // The scan found the video memory short.
    bool short_of_memory = false;
    // The levels of this frame are asked for by the way ahead.
    bool ahead = false;
} g;

void release(gvk::Resource*& surface, gvk::ShaderResourceView*& view)
{
    _RELEASE(view);
    _RELEASE(surface);
}

// The end of a request, bound or not.
void dispose(DaTextureRequest& job)
{
    release(job.surface, job.view);
    release(job.base, job.baseView);
    if (job.texture && job.texture->m_request == &job)
        job.texture->m_request = nullptr;
}

// The chain a texture's Load would make, from the mip whose larger side fits the level.
void load_chain(DaTextureRequest& job, u32 streamed = 1)
{
    const Hitches::Scope work(Hitches::Work::Texture, job.name.c_str());
    u32 bytes = 0;
    DaTextureTail level{job.level};
    gvk::StreamedAllocations(job.ask == Ask::Move ? 2 : streamed);
    job.surface = RImplementation.texture_load(job.name.c_str(), bytes, job.level ? &level : nullptr);
    gvk::StreamedAllocations(0);
    if (!job.surface)
        return;
    if (gvk::Failed(HW.pDevice->CreateShaderResourceView(job.surface, nullptr, &job.view)))
    {
        _RELEASE(job.surface);
        return;
    }
    gvk::Texture2DDesc d;
    static_cast<gvk::Texture2D*>(job.surface)->GetDesc(&d);
    job.top = std::max(d.Width, d.Height);
    job.surface->SetDebugName(job.name.c_str());
}

// The new season's file, or the first one, as a texture's Load makes it, and the level that is needed above its tail;
// `streamed` as for load_chain.
void load_file(DaTextureRequest& job, u32 streamed = 1)
{
    if (job.first)
    {
        string_path fn;
        const DaMediaKind media = da_media_resolve(job.name.c_str(), fn);
        job.picture = media == DaMediaKind::None || media == DaMediaKind::Image;
        if (!job.picture)
            return;
    }
    job.tail = DaTextureTail{da_texture_streams(job.name.c_str()) ? da_texture_tail_top() : 0u};
    job.tail.placeholder = true;
    {
        const Hitches::Scope work(Hitches::Work::Texture, job.name.c_str());
        job.base = RImplementation.texture_load(job.name.c_str(), job.mem, &job.tail);
        if (!job.base)
            return;
        if (gvk::Failed(HW.pDevice->CreateShaderResourceView(job.base, nullptr, &job.baseView)))
        {
            _RELEASE(job.base);
            return;
        }
        job.base->SetDebugName(job.name.c_str());
    }
    if (!job.tail.tail)
        return;
    gvk::Texture2DDesc d;
    static_cast<gvk::Texture2D*>(job.base)->GetDesc(&d);
    const u32 full = std::max(job.tail.width, job.tail.height);
    if (!job.whole && job.level <= std::max(d.Width, d.Height))
        return;
    job.level = job.whole || job.level >= full ? 0 : job.level;
    load_chain(job, job.pinned ? 0 : streamed);
}

// What the texture needs now, as its request is taken; the lock is held. False: nothing any more.
bool begin(DaTextureRequest& job)
{
    const CTexture* const t = job.texture;
    if (!t)
        return false;
    const bool streams = t->m_stream.load(std::memory_order_relaxed);
    const u32 asked = t->m_askedTop.load(std::memory_order_relaxed);
    if (job.ask == Ask::File)
    {
        job.pinned = job.whole = !streams && t->stream_has_tail();
        const u32 resident = t->m_residentTop.load(std::memory_order_relaxed);
        job.level = job.first ? asked : streams && resident > t->m_tailTop ? resident : 0;
    }
    else
    {
        if (!streams)
            return false;
        if (job.ask == Ask::Level)
            job.level = asked;
        if (!job.level)
            return false;
        if (t->m_noLevels || job.level >= t->m_fullTop)
            job.level = 0;
    }
    return true;
}

class TextureWork final : public Assets::Work
{
public:
    explicit TextureWork(std::unique_ptr<DaTextureRequest> job) : m_job(std::move(job)) {}
    ~TextureWork() override
    {
        if (!m_job)
            return;
        const std::lock_guard guard(g.lock);
        dispose(*m_job);
    }

    void load() override
    {
        {
            const std::lock_guard guard(g.lock);
            m_job->begun = begin(*m_job);
        }
        if (!m_job->begun)
            return;
        const DaTexloadScope counted(m_job->batch ? DaTexloadOf::Batch : DaTexloadOf::Stream);
        m_job->ask == Ask::File ? load_file(*m_job) : load_chain(*m_job);
    }

    bool finish() override
    {
        if (m_job->begun)
        {
            const std::lock_guard guard(g.lock);
            g.first_came |= m_job->first;
            g.done.push_back(std::move(m_job));
        }
        return true;
    }

private:
    std::unique_ptr<DaTextureRequest> m_job;
};

// Parts the texture from what it waits for; the lock is held. What is answered is to be dropped outside of it.
Assets::Ticket part(CTexture* t)
{
    DaTextureRequest* const job = std::exchange(t->m_request, nullptr);
    if (!job)
        return {};
    job->texture = nullptr;
    return job->ticket;
}

// What is left to do outside of the lock.
struct Placed
{
    Assets::Ticket stale; // to be dropped
    Assets::Ticket made; // whose file is to be read ahead,
    u32 top{}; // from this mip on
};

// The lock is held.
Placed place_request(CTexture* t, Ask ask, u32 level, Assets::Priority priority, float need, bool batch = false)
{
    // The level a pass needs comes with the file on its way and takes the place of a step down; a batch waits for a file
    // on its way. Another season's file takes the place of all.
    const DaTextureRequest* const under_way = t->m_request;
    const Assets::Order order{.priority = priority, .need = need, .owner = &g};
    const bool file_comes = under_way && under_way->ask == Ask::File;
    if (batch ? file_comes : under_way && ask != Ask::File && (ask != Ask::Level || under_way->ask == Ask::Level || file_comes))
    {
        if (ask == Ask::Level || ask == under_way->ask || batch)
            Assets::lane().raise(under_way->ticket, order);
        return {};
    }
    Placed placed;
    placed.stale = part(t);
    auto job = std::make_unique<DaTextureRequest>();
    DaTextureRequest* const made = job.get();
    made->texture = t;
    made->name = t->cName;
    made->ask = ask;
    made->level = level;
    made->batch = batch;
    made->first = ask == Ask::File && !t->flags.bLoaded;
    made->asked = Device.dwPrecacheFrame ? 0 : Device.dwTimeContinual;
    t->m_request = made;
    // (A loader that takes it at once waits for the lock.)
    made->ticket = Assets::lane().add(std::make_unique<TextureWork>(std::move(job)), order);

    placed.made = made->ticket;
    placed.top = level;
    if (ask == Ask::Level)
        placed.top = t->m_askedTop.load(std::memory_order_relaxed);
    else if (ask == Ask::File && da_texture_streams(t->cName.c_str()))
        placed.top = std::max({da_texture_tail_top(), t->m_askedTop.load(std::memory_order_relaxed),
            t->m_residentTop.load(std::memory_order_relaxed)});
    return placed;
}

// The lock is not held.
void follow(const CTexture& t, const Placed& placed)
{
    Assets::lane().drop(placed.stale);
    if (placed.made)
        texture_read_ahead(placed.made, t.cName, placed.top);
}

void request(CTexture* t, Ask ask, u32 level, Assets::Priority priority, float need = 0.f, bool batch = false)
{
    Placed placed;
    {
        const std::lock_guard guard(g.lock);
        placed = place_request(t, ask, level, priority, need, batch);
    }
    follow(*t, placed);
}

// The first file of a texture nobody asked for: by one of the threads that miss it.
void request_missing(CTexture* t)
{
    Placed placed;
    {
        const std::lock_guard guard(g.lock);
        if (t->flags.bLoaded || t->m_filePending.exchange(true, std::memory_order_relaxed))
            return;
        placed = place_request(t, Ask::File, 0, Assets::Priority::Visible, 0.f);
    }
    follow(*t, placed);
}

struct Retired
{
    xr_vector<gvk::Resource*> surfaces;
    xr_vector<gvk::ShaderResourceView*> views;

    void add(gvk::Resource* s, gvk::ShaderResourceView* v)
    {
        surfaces.push_back(s);
        views.push_back(v);
    }
    bool empty() const { return surfaces.empty(); }
    // After the ray tracing tables took the new views.
    void release_all()
    {
        for (size_t i = 0; i < surfaces.size(); ++i)
            release(surfaces[i], views[i]);
        surfaces.clear();
        views.clear();
    }
    void take(Retired& other)
    {
        surfaces.insert(surfaces.end(), other.surfaces.begin(), other.surfaces.end());
        views.insert(views.end(), other.views.begin(), other.views.end());
        other.surfaces.clear();
        other.views.clear();
    }
};

// What a synchronous load replaced in the middle of a frame, for the next frame's step; the lock is held.
Retired g_retired;

// The new season's file takes the texture's place, or the first one is the texture's; the lock is held. True when another
// picture was there before. One that did not load leaves the texture with the old season's file, or with none.
bool file_done(DaTextureRequest& job, Retired& retired)
{
    CTexture* t = job.texture;
    const bool first = !t->flags.bLoaded;
    t->m_filePending.store(false, std::memory_order_relaxed);
    if (!job.baseView && first)
    {
        Msg("! [stream] %s: its file could not be loaded", t->cName.c_str());
        t->flags.bLoaded = true;
        t->PostLoad();
        return false;
    }
    if (!job.baseView)
    {
        // Its levels load by name, which is the new season's now: the texture keeps the old file as it is bound.
        Msg("! [stream] %s: the new season's file could not be loaded, the texture keeps the old one", t->cName.c_str());
        t->m_askedTop.store(0, std::memory_order_relaxed);
        t->m_stream.store(0, std::memory_order_relaxed);
        return false;
    }
    gvk::Resource *s = nullptr, *ts = nullptr;
    gvk::ShaderResourceView *v = nullptr, *tv = nullptr;
    const bool chain = job.view;
    t->season_adopt(job.base, job.baseView, job.tail.tail, job.tail.width, job.tail.height, job.tail.whole_only, job.mem,
        job.surface, job.view, chain ? job.top : 0, job.pinned, s, v, ts, tv);
    job.base = job.surface = nullptr;
    job.baseView = job.view = nullptr;
    if (first)
    {
        t->flags.bLoaded = true;
        t->PostLoad();
    }
    if (s)
        retired.add(s, v);
    if (ts)
        retired.add(ts, tv);
    // The level it came with was asked for; a greater one is asked for again.
    if (first && t->m_askedTop.load(std::memory_order_relaxed) <= t->m_residentTop.load(std::memory_order_relaxed))
        t->m_askedTop.store(0, std::memory_order_relaxed);
    return !first;
}

// Binds what has come. A request brings its level unless one is bound already; a step down comes only while the bound level
// is still unneeded. True when a texture got its first file: the ray tracing tables hold none for it.
bool swap_done(Retired& retired)
{
    const u32 now = Device.dwTimeGlobal;
    bool season = false, first = false;
    xr_vector<CTexture*> again, not_pictures;
    std::unique_lock guard(g.lock);
    for (const std::unique_ptr<DaTextureRequest>& job : g.done)
    {
        CTexture* t = job->texture;
        const auto end = [&] { dispose(*job); };
        if (!t)
        {
            end();
            continue;
        }
        if (job->ask == Ask::File)
        {
            if (!job->picture)
                not_pictures.push_back(t);
            else
            {
                season |= file_done(*job, retired);
                first |= job->first;
                if (t->m_stream.load(std::memory_order_relaxed) && t->m_askedTop.load(std::memory_order_relaxed))
                    again.push_back(t);
            }
            end();
            continue;
        }
        const bool streams = t->m_stream.load(std::memory_order_relaxed);
        // A part of the chain that did not load is asked for whole once; a whole chain that did not load leaves the
        // texture with the mips it has.
        if (!job->view && job->ask == Ask::Level && streams)
        {
            if (job->level)
            {
                t->m_askedTop.store(t->m_fullTop, std::memory_order_relaxed);
                again.push_back(t);
            }
            else
            {
                Msg("! [stream] %s: its whole chain could not be loaded, it keeps %u texels", t->cName.c_str(),
                    t->m_residentTop.load(std::memory_order_relaxed));
                t->m_askedTop.store(0, std::memory_order_relaxed);
                t->m_stream.store(0, std::memory_order_relaxed);
            }
        }
        bool take = job->view && streams;
        if (take)
        {
            const u32 resident = t->m_residentTop.load(std::memory_order_relaxed);
            if (job->ask == Ask::Move)
                take = job->top == resident;
            else if (job->ask == Ask::Down)
                take = job->top < resident && now - t->m_needMs.load(std::memory_order_relaxed) >= g_streaming->short_unneeded_kept;
            else
            {
                take = job->top > resident;
                t->m_askedTop.store(0, std::memory_order_relaxed);
                if (job->asked && !Device.dwPrecacheFrame)
                    approach().came(job->asked, Device.dwTimeContinual);
            }
        }
        if (take)
        {
            gvk::Resource* s = nullptr;
            gvk::ShaderResourceView* v = nullptr;
            t->stream_swap(std::exchange(job->surface, nullptr), std::exchange(job->view, nullptr), job->top, s, v);
            retired.add(s, v);
        }
        end();
    }
    g.done.clear();
    g.first_came = false;
    guard.unlock();

    for (CTexture* t : not_pictures)
        t->Load();
    for (CTexture* t : again)
        da_texture_stream_ask(t);
    // TAA and the upscalers would blend the old season into the first frames of the new one.
    if (season)
        da_history_request_reset("texture season");
    return first;
}

struct Idle
{
    CTexture* texture;
    u32 idle;
    bool tail;
};

// The chains to step down: to the tail when no pass bound them, one level when no draw needed theirs; under pressure
// sooner, the longest idle first, until the relief is met. True under pressure.
bool collect_idle(xr_vector<Idle>& out)
{
    const u32 now = Device.dwTimeGlobal;
    const Streaming& rules = *g_streaming;
    u64 budget = 0, usage = 0;
    const bool pressure = gvk::QueryVideoMemory(HW.pDevice, budget, usage) && usage + (u64(rules.short_at) << 20) > budget;
    const u32 idleMs = pressure ? rules.short_unbound_kept : rules.unbound_kept;
    const u32 levelMs = pressure ? rules.short_unneeded_kept : rules.unneeded_kept;
    RImplementation.Resources->ForEachTexture([&](CTexture* t) {
        if (!t->m_stream.load(std::memory_order_relaxed))
            return;
        // The rays' floor is kept: a chain at it stays, one above it steps down level by level.
        const u32 resident = t->m_residentTop.load(std::memory_order_relaxed);
        const u32 floor = std::max(t->m_tailTop, t->m_floorTop.load(std::memory_order_relaxed));
        if (resident <= floor || now - t->m_streamSince < rules.held)
            return;
        const u32 drawn = now - t->m_drawnMs.load(std::memory_order_relaxed);
        const u32 needed = now - t->m_needMs.load(std::memory_order_relaxed);
        const bool tail = floor == t->m_tailTop;
        // A file without levels goes back to its placeholder only.
        if (drawn >= idleMs && (tail || !t->m_noLevels))
            out.push_back({t, drawn, tail});
        else if (needed >= levelMs && !t->m_noLevels)
            out.push_back({t, needed, tail && resident / 2 <= t->m_tailTop});
    });
    if (!pressure)
        return false;
    std::sort(out.begin(), out.end(), [](const Idle& a, const Idle& b) { return a.idle > b.idle; });
    u64 relief = usage + (u64(rules.free_to) << 20) - budget;
    size_t keep = 0;
    while (keep < out.size() && relief)
        relief -= std::min<u64>(relief, out[keep++].texture->VideoBytes() * 3 / 4);
    out.resize(keep);
    return true;
}
} // namespace

bool da_texture_streams(pcstr name)
{
    if (!name || name[0] == '$' || strstr(name, "lmap#"))
        return false;
    for (const xr_string& beginning : g_streaming->whole)
        if (!strncmp(name, beginning.c_str(), beginning.size()))
            return false;
    return true;
}

u32 da_texture_tail_top() { return g_streaming->tail; }

namespace
{
// The level that gives an object its texels.
u32 top_for(float radius, float dist_sq)
{
    const float px = da_screen_pixels(radius, dist_sq) * g_streaming->texels_per_pixel[g.preset];
    return px >= 65536.f ? 65536u : std::max(da_texture_tail_top(), u32(1) << u32(std::ceil(std::log2(std::max(px, 1.f)))));
}

// The least square of the distance until what is asked for now has come.
float dist_sq_ahead(const Fvector& place, float dist_sq)
{
    return g.ahead ? std::min(dist_sq, approach().nearest_square(place)) : dist_sq;
}
} // namespace

float da_screen_pixels(float radius, float dist_sq) { return radius * g.pxPerUnit / _sqrt(std::max(dist_sq, EPS_S)); }

void da_texture_stream_apply_preset(u32 preset) { g.preset = std::min(preset, kPresets - 1); }

void da_texture_stream_want(const ShaderElement& sh, float radius, const Fvector& place, float dist_sq)
{
    if (!g.pxPerUnit)
        return;
    const u32 top = top_for(radius, dist_sq_ahead(place, dist_sq));
    each_texture(sh, [top](const CTexture& texture) {
        if (texture.m_stream.load(std::memory_order_relaxed))
            texture.stream_want(top);
    });
}

bool da_texture_stream_there(const Shader& shader, float radius, const Fvector& place, float dist_sq, bool seen)
{
    const u32 unloaded = g.unloaded.load(std::memory_order_relaxed);
    std::atomic_ref whole_at(shader.whole_at);
    if (whole_at.load(std::memory_order_relaxed) == unloaded)
        return true;
    bool there = true;
    each_texture(shader, [&](CTexture& texture) {
        // (What the engine makes itself, or was handed a surface for, has no file.)
        if (texture.flags.bLoaded || texture.cName[0] == '$' || texture.get_SRView())
            return;
        there = false;
        if (!texture.m_filePending.load(std::memory_order_relaxed))
            request_missing(&texture);
        if (seen)
            texture.stream_ask(top_for(radius, dist_sq_ahead(place, dist_sq)), Assets::Priority::Missing);
    });
    if (there)
        whole_at.store(unloaded, std::memory_order_relaxed);
    return there;
}

bool da_texture_stream_comes(const Shader& shader)
{
    bool comes = false;
    each_texture(shader, [&](const CTexture& texture) { comes |= texture.m_filePending.load(std::memory_order_relaxed); });
    return comes;
}

void da_texture_stream_unloaded() { g.unloaded.fetch_add(1, std::memory_order_relaxed); }

void da_texture_stream_ask(CTexture* t, Assets::Priority priority)
{
    const u32 asked = t->m_askedTop.load(std::memory_order_relaxed);
    const u32 resident = std::max(t->m_residentTop.load(std::memory_order_relaxed), 1u);
    // Of what stands in for itself, the texels that are missing on the screen: what is large there and coarse comes first.
    const float need = priority == Assets::Priority::Missing ?
        float(asked) / g_streaming->texels_per_pixel[g.preset] :
        float(std::bit_width(asked / resident)) * float(std::min(asked, 8192u));
    request(t, Ask::Level, 0, priority, need);
}

void da_texture_stream_file(CTexture* t, Assets::Priority priority)
{
    // (A load that began before the season's switch may bring the old season's file: it is forgotten.)
    t->m_filePending.store(true, std::memory_order_relaxed);
    request(t, Ask::File, 0, priority);
}

void da_texture_stream_forget(CTexture* t)
{
    Assets::Ticket stale;
    {
        const std::lock_guard guard(g.lock);
        stale = part(t);
    }
    Assets::lane().drop(stale);
}

namespace
{
// The whole chain now; `streamed`: in the blocks of the chains the stream lets go of again.
void whole_now(CTexture* t, bool streamed)
{
    da_texture_stream_forget(t);
    // The new season's file now, with its whole chain.
    if (t->m_filePending.load(std::memory_order_relaxed))
    {
        DaTextureRequest job{.texture = t, .name = t->cName, .ask = Ask::File, .whole = true};
        load_file(job, streamed ? 1 : 0);
        std::lock_guard guard(g.lock);
        if (file_done(job, g_retired))
            da_history_request_reset("texture season");
        release(job.surface, job.view);
        release(job.base, job.baseView);
    }
    if (t->m_stream.load(std::memory_order_relaxed) && t->m_residentTop.load(std::memory_order_relaxed) < t->m_fullTop)
    {
        DaTextureRequest job{.texture = t, .name = t->cName, .ask = Ask::Level};
        load_chain(job, streamed ? 1 : 0);
        std::lock_guard guard(g.lock);
        if (job.view && t->m_stream.load(std::memory_order_relaxed))
        {
            gvk::Resource* s = nullptr;
            gvk::ShaderResourceView* v = nullptr;
            t->stream_swap(job.surface, job.view, job.top, s, v);
            // The ray tracing tables may hold the old view: it goes once they took the new one.
            g_retired.add(s, v);
        }
        else
            release(job.surface, job.view);
    }
    t->m_askedTop.store(0, std::memory_order_relaxed);
}
} // namespace

void da_texture_stream_ready(CTexture* t) { whole_now(t, true); }

void da_texture_stream_pin(CTexture* t)
{
    whole_now(t, false);
    t->m_stream.store(0, std::memory_order_relaxed);
}

namespace
{
void let_go(Retired& retired, bool first)
{
    {
        const std::lock_guard guard(g.lock);
        retired.take(g_retired);
    }
    if (retired.empty() && !first)
        return;
    // The ray tracing tables take the new views before the old ones go.
    da_rt_textures_replaced();
    retired.release_all();
}

// The chains idle for long step down, the emptiest block of the streamed ones is emptied.
void scan(Retired& retired)
{
    xr_vector<Idle> idle;
    // What gives memory back: when it is short, before every larger level.
    g.short_of_memory = collect_idle(idle);
    const Assets::Priority priority = g.short_of_memory ? Assets::Priority::Visible : Assets::Priority::Announced;
    const float need = g.short_of_memory ? std::numeric_limits<float>::max() : 0.f;
    xr_vector<std::pair<CTexture*, u32>> down;
    {
        const std::lock_guard guard(g.lock);
        for (const Idle& i : idle)
        {
            CTexture* t = i.texture;
            if (!t->m_stream.load(std::memory_order_relaxed) || t->m_askedTop.load(std::memory_order_relaxed))
                continue;
            if (i.tail)
            {
                gvk::Resource* s = nullptr;
                gvk::ShaderResourceView* v = nullptr;
                t->stream_to_tail(s, v);
                retired.add(s, v);
            }
            else
                down.emplace_back(t, t->m_residentTop.load(std::memory_order_relaxed) / 2);
        }
    }
    for (const auto& [t, level] : down)
        request(t, Ask::Down, level, priority, need);

    // The streamed chains' blocks keep the holes of the chains that went: the emptiest block's chains are loaded
    // again elsewhere, and the empty block goes back to the driver.
    u64 block = gvk::StreamedEvacuation(HW.pDevice);
    if (const u64 candidate = block ? 0 : gvk::StreamedEvacuationCandidate(HW.pDevice, u64(g_streaming->holes_most) << 20))
    {
        xr_vector<u64> sizes;
        RImplementation.Resources->ForEachTexture([&](CTexture* t) {
            if (t->m_stream.load(std::memory_order_relaxed) && gvk::ResourceBlock(t->stream_surface()) == candidate)
                sizes.push_back(gvk::ResourceBytes(t->stream_surface()));
        });
        if (gvk::StartStreamedEvacuation(HW.pDevice, candidate, sizes.data(), u32(sizes.size())))
            block = candidate;
    }
    if (!block)
        return;
    RImplementation.Resources->ForEachTexture([&](CTexture* t) {
        if (t->m_stream.load(std::memory_order_relaxed) && !t->m_askedTop.load(std::memory_order_relaxed) &&
            gvk::ResourceBlock(t->stream_surface()) == block)
        {
            request(t, Ask::Move, t->m_residentTop.load(std::memory_order_relaxed), priority, need);
        }
    });
}
} // namespace

void da_texture_stream_frame()
{
    // Behind the loading screen a frame has everything the one before it asked for.
    if (Device.dwPrecacheFrame)
        da_texture_stream_join();

    g.pxPerUnit = float(Device.dwHeight) / std::tan(deg2rad(Device.fFOV) * 0.5f);
    Retired retired;
    bool first = false;
    const u32 frame = Device.dwFrame;
    if (g.first_came || frame - g.lastSwap >= g_streaming->bind_frames)
    {
        g.lastSwap = frame;
        first = swap_done(retired);
    }
    if (frame - g.lastScan >= g_streaming->look_frames)
    {
        g.lastScan = frame;
        scan(retired);
    }
    approach().look(Device.vCameraPosition, Device.dwTimeContinual);
    g.ahead = approach().moves() && !g.short_of_memory;
    let_go(retired, first);
}

void da_texture_stream_batch(const xr_vector<CTexture*>& textures, pcstr label)
{
    da_texload_batch_begin(label, textures.size());
    for (CTexture* t : textures)
    {
        if (t->cName[0] == '$')
        {
            t->Load();
            continue;
        }
        t->m_filePending.store(true, std::memory_order_relaxed);
        request(t, Ask::File, 0, Assets::Priority::Blocking, 0.f, true);
    }
}

void da_texture_stream_join()
{
    const u64 began = da_texload_ticks();
    Assets::lane().finish_all_of(&g);
    da_texload_batch_joined(da_texload_ms_since(began));
    Retired retired;
    const bool first = swap_done(retired);
    let_go(retired, first);
}

void da_texture_stream_flush()
{
    // Within the frame the precache ends with the loaders are not waited for: their loads may need that frame to end. What
    // they hold comes a few frames later.
    Assets::lane().finish_all_of(&g, false);
    Retired retired;
    const bool first = swap_done(retired);
    let_go(retired, first);
}

void da_texture_stream_shutdown()
{
    Assets::lane().drop_of(&g);
    const std::lock_guard guard(g.lock);
    g_retired.release_all();
    for (const std::unique_ptr<DaTextureRequest>& job : g.done)
    {
        if (job->texture && job->ask == Ask::File)
            job->texture->m_filePending.store(false, std::memory_order_relaxed);
        dispose(*job);
    }
    g.done.clear();
}
} // namespace xray::render

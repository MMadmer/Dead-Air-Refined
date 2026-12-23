// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Mip streaming of the world's textures (da_texture_stream.h). Two workers load the whole chains passes asked for; the
// main thread swaps them in between frames, a few frames' worth at a time, and gives the chains no pass has bound for
// long back to their tails: after two minutes, or after fifteen seconds while the video memory is short.
#include "stdafx.h"
#include "da_texture_stream.h"
#include "Layers/Vulkan/Deferred/da_rt.h"
#include "Layers/Vulkan/Core/vk_api.h"
#include "Layers/Vulkan/Deferred/da_texload.h"
#include "da_temporal.h"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace xray::render
{
namespace
{
// A chain no pass bound for kIdleMs gives way to its tail; one whose level no draw needed for kLevelIdleMs (no draw
// nearer than half the distance it was loaded for) steps one level down. A level that came less than kHoldMs ago stays.
constexpr u32 kIdleMs = 120000;
constexpr u32 kLevelIdleMs = 20000;
constexpr u32 kHoldMs = 10000;
// While the video memory's use is within kPressureMb of its budget the waits shorten to these, the longest idle
// first, until kReliefMb is free.
constexpr u32 kPressureIdleMs = 15000;
constexpr u32 kPressureLevelIdleMs = 5000;
constexpr u64 kPressureMb = 1024;
constexpr u64 kReliefMb = 1536;
// Finished loads are swapped in every kSwapFrames frames; the idle scan runs every kScanFrames.
constexpr u32 kSwapFrames = 4;
constexpr u32 kScanFrames = 60;
constexpr u32 kWorkers = 2;
// The holes in the streamed chains' blocks past which the emptiest block is emptied.
constexpr u64 kEvacuateSlackMb = 48;
// The texels a draw is given per pixel of its object's screen size: the room an atlas or a stretched mapping needs.
constexpr float kTexelsPerPixel = 4.0f;

struct Job
{
    CTexture* texture;
    shared_str name;
    // The level asked for (0: whole); what came, its top mip's larger side.
    u32 ask = 0;
    u32 top = 0;
    // A step down, not a request of a pass; a move of the bound level out of a block being emptied.
    bool down = false;
    bool move = false;
    gvk::Resource* surface{};
    gvk::ShaderResourceView* view{};
    // The texture's file of the new season, or its first one (da_texture_stream_file): `base` its tail or whole chain,
    // `surface` the level that was bound (`ask`, the whole chain for a pinned texture) when the tail is the base.
    bool season = false;
    bool pinned = false;
    bool whole = false;
    gvk::Resource* base{};
    gvk::ShaderResourceView* baseView{};
    DaTextureTail tail;
    u32 mem = 0;
};

struct Request
{
    CTexture* texture;
    // 0: the level the texture asks for when the request is taken; else a step down to this level, or the level to
    // load again elsewhere (`move`).
    u32 down;
    bool move = false;
    bool season = false;
};

struct Stream
{
    std::mutex lock;
    std::condition_variable wake;
    std::deque<Request> asked;
    xr_vector<Job*> running;
    xr_vector<Job*> done;
    std::thread workers[kWorkers];
    bool started = false;
    bool stopping = false;
    u32 lastSwap = 0;
    u32 lastScan = 0;
    // A unit of an object's radius over its distance, in pixels of its diameter on the screen.
    float pxPerUnit = 0.f;
} g;

void release(gvk::Resource*& surface, gvk::ShaderResourceView*& view)
{
    _RELEASE(view);
    _RELEASE(surface);
}

void release(Job& job)
{
    release(job.surface, job.view);
    release(job.base, job.baseView);
}

// The chain a texture's Load would make, from the mip whose larger side fits the job's level.
void load_chain(Job& job, UINT streamed = 1)
{
    u32 bytes = 0;
    DaTextureTail level{job.ask};
    gvk::StreamedAllocations(job.move ? 2 : streamed);
    job.surface = RImplementation.texture_load(job.name.c_str(), bytes, job.ask ? &level : nullptr);
    gvk::StreamedAllocations(0);
    if (!job.surface)
        return;
    if (FAILED(HW.pDevice->CreateShaderResourceView(job.surface, nullptr, &job.view)))
    {
        _RELEASE(job.surface);
        return;
    }
    gvk::Texture2DDesc d;
    static_cast<gvk::Texture2D*>(job.surface)->GetDesc(&d);
    job.top = std::max(d.Width, d.Height);
    job.surface->SetDebugName(job.name.c_str());
}

// The new season's file, or the first one, as a texture's Load makes it, and the level that was bound above its tail;
// `streamed` as for load_chain.
void load_season(Job& job, UINT streamed = 1)
{
    job.tail = DaTextureTail{da_texture_streams(job.name.c_str()) ? da_texture_tail_top : 0u};
    job.tail.placeholder = true;
    job.base = RImplementation.texture_load(job.name.c_str(), job.mem, &job.tail);
    if (!job.base)
        return;
    if (FAILED(HW.pDevice->CreateShaderResourceView(job.base, nullptr, &job.baseView)))
    {
        _RELEASE(job.base);
        return;
    }
    job.base->SetDebugName(job.name.c_str());
    if (!job.tail.tail)
        return;
    gvk::Texture2DDesc d;
    static_cast<gvk::Texture2D*>(job.base)->GetDesc(&d);
    const u32 full = std::max(job.tail.width, job.tail.height);
    if (!job.whole && job.ask <= std::max(d.Width, d.Height))
        return;
    job.ask = job.whole || job.ask >= full ? 0 : job.ask;
    load_chain(job, job.pinned ? 0 : streamed);
}

// Takes the next request off the queue as a running job; the lock is held.
Job* take_job()
{
    while (!g.asked.empty())
    {
        const Request r = g.asked.front();
        g.asked.pop_front();
        CTexture* t = r.texture;
        if (r.season)
        {
            Job* job = xr_new<Job>();
            job->texture = t;
            job->name = t->cName;
            job->season = true;
            job->pinned = job->whole = !t->m_stream.load(std::memory_order_relaxed) && t->stream_has_tail();
            const u32 resident = t->m_residentTop.load(std::memory_order_relaxed);
            job->ask = t->m_stream.load(std::memory_order_relaxed) && resident > t->m_tailTop ? resident : 0;
            g.running.push_back(job);
            return job;
        }
        // A texture whose new season is on its way takes what it asked for after it (swap_done).
        if (!t->m_stream.load(std::memory_order_relaxed) || t->m_filePending.load(std::memory_order_relaxed))
            continue;
        const u32 ask = r.down ? r.down : t->m_askedTop.load(std::memory_order_relaxed);
        if (!ask)
            continue;
        Job* job = xr_new<Job>();
        job->texture = t;
        job->name = t->cName;
        job->ask = t->m_noLevels || ask >= t->m_fullTop ? 0 : ask;
        job->down = r.down != 0 && !r.move;
        job->move = r.move;
        g.running.push_back(job);
        return job;
    }
    return nullptr;
}

void finish_job(Job* job)
{
    std::lock_guard guard(g.lock);
    g.running.erase(std::find(g.running.begin(), g.running.end(), job));
    g.done.push_back(job);
}

void worker()
{
    for (;;)
    {
        Job* job;
        {
            std::unique_lock guard(g.lock);
            g.wake.wait(guard, [] { return g.stopping || !g.asked.empty(); });
            if (g.stopping)
                return;
            job = take_job();
        }
        if (job)
        {
            job->season ? load_season(*job) : load_chain(*job);
            finish_job(job);
        }
    }
}

void start()
{
    if (g.started)
        return;
    g.started = true;
    g.stopping = false;
    for (std::thread& w : g.workers)
        w = std::thread([] {
            SetThreadDescription(GetCurrentThread(), L"Texture stream");
            da_texload_stream_worker();
            worker();
        });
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

// The new season's file takes the texture's place, or the first one is the texture's; the lock is held. What the texture
// asked for meanwhile is asked again. True when another picture was there before. One that did not load leaves the texture
// with the old season's file, or with none.
bool season_done(Job& job, Retired& retired)
{
    CTexture* t = job.texture;
    const bool first = !t->flags.bLoaded;
    t->m_filePending.store(false, std::memory_order_relaxed);
    if (!job.baseView && first)
    {
        Msg("! [stream] %s: its file could not be loaded", t->cName.c_str());
        t->flags.bLoaded = true;
        t->PostLoad();
        release(job);
        return false;
    }
    if (!job.baseView)
    {
        // Its levels load by name, which is the new season's now: the texture keeps the old file as it is bound.
        Msg("! [stream] %s: the new season's file could not be loaded, the texture keeps the old one", t->cName.c_str());
        t->m_askedTop.store(0, std::memory_order_relaxed);
        t->m_stream.store(0, std::memory_order_relaxed);
        release(job);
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
    if (t->m_stream.load(std::memory_order_relaxed) && t->m_askedTop.load(std::memory_order_relaxed))
    {
        g.asked.push_back({t, 0});
        g.wake.notify_one();
    }
    return !first;
}

// Swaps the finished chains in; the lock is held. A request brings its level unless one is bound already; a step down
// comes only while the bound level is still unneeded.
void swap_done(Retired& retired)
{
    const u32 now = Device.dwTimeGlobal;
    bool season = false;
    for (Job* job : g.done)
    {
        CTexture* t = job->texture;
        if (job->season)
        {
            if (t)
                season |= season_done(*job, retired);
            release(*job);
            xr_delete(job);
            continue;
        }
        // A part of the chain that did not load is asked for whole once; a whole chain that did not load leaves the
        // texture with the mips it has.
        if (t && !job->view && !job->down && !job->move && t->m_stream.load(std::memory_order_relaxed))
        {
            if (job->ask)
            {
                t->m_askedTop.store(t->m_fullTop, std::memory_order_relaxed);
                g.asked.push_back({t, 0});
                g.wake.notify_one();
            }
            else
            {
                Msg("! [stream] %s: its whole chain could not be loaded, it keeps %u texels", t->cName.c_str(),
                    t->m_residentTop.load(std::memory_order_relaxed));
                t->m_askedTop.store(0, std::memory_order_relaxed);
                t->m_stream.store(0, std::memory_order_relaxed);
            }
        }
        bool take = t && job->view && t->m_stream.load(std::memory_order_relaxed);
        if (take)
        {
            const u32 resident = t->m_residentTop.load(std::memory_order_relaxed);
            if (job->move)
                take = job->top == resident;
            else if (job->down)
                take = job->top < resident && now - t->m_needMs.load(std::memory_order_relaxed) >= kPressureLevelIdleMs;
            else
            {
                take = job->top > resident;
                t->m_askedTop.store(0, std::memory_order_relaxed);
            }
        }
        if (take)
        {
            gvk::Resource* s = nullptr;
            gvk::ShaderResourceView* v = nullptr;
            t->stream_swap(job->surface, job->view, job->top, s, v);
            retired.add(s, v);
        }
        else
            release(job->surface, job->view);
        xr_delete(job);
    }
    g.done.clear();
    // TAA and the upscalers would blend the old season into the first frames of the new one.
    if (season)
        da_history_request_reset("texture season");
}

void drop_job_texture(xr_vector<Job*>& jobs, const CTexture* t)
{
    for (Job* job : jobs)
        if (job->texture == t)
            job->texture = nullptr;
}

struct Idle
{
    CTexture* texture;
    u32 idle;
    bool tail;
};

// The chains to step down: to the tail when no pass bound them, one level when no draw needed theirs; under pressure
// sooner, the longest idle first, until the relief is met.
void collect_idle(xr_vector<Idle>& out)
{
    const u32 now = Device.dwTimeGlobal;
    UINT64 budget = 0, usage = 0;
    const bool pressure = gvk::QueryVideoMemory(HW.pDevice, budget, usage) && usage + (kPressureMb << 20) > budget;
    const u32 idleMs = pressure ? kPressureIdleMs : kIdleMs;
    const u32 levelMs = pressure ? kPressureLevelIdleMs : kLevelIdleMs;
    RImplementation.Resources->ForEachTexture([&](CTexture* t) {
        if (!t->m_stream.load(std::memory_order_relaxed))
            return;
        // The rays' floor is kept: a chain at it stays, one above it steps down level by level.
        const u32 resident = t->m_residentTop.load(std::memory_order_relaxed);
        const u32 floor = std::max(t->m_tailTop, t->m_floorTop.load(std::memory_order_relaxed));
        if (resident <= floor || now - t->m_streamSince < kHoldMs)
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
        return;
    std::sort(out.begin(), out.end(), [](const Idle& a, const Idle& b) { return a.idle > b.idle; });
    u64 relief = usage + (kReliefMb << 20) - budget;
    size_t keep = 0;
    while (keep < out.size() && relief)
        relief -= std::min<u64>(relief, out[keep++].texture->VideoBytes() * 3 / 4);
    out.resize(keep);
}
} // namespace

bool da_texture_streams(pcstr name)
{
    if (!name || name[0] == '$' || strstr(name, "lmap#"))
        return false;
    static constexpr pcstr kept[] = {"ui\\", "ui_", "fonts\\", "intro\\", "sky\\", "detail\\", "details\\", "terrain\\",
        "internal\\", "shaders\\", "lights\\", "color_grading\\", "pda\\"};
    for (pcstr prefix : kept)
        if (!strncmp(name, prefix, xr_strlen(prefix)))
            return false;
    return true;
}

void da_texture_stream_want(const ShaderElement& sh, float radius, float dist_sq)
{
    if (!g.pxPerUnit)
        return;
    const float px = dist_sq > 0.f ? radius * g.pxPerUnit / _sqrt(dist_sq) * kTexelsPerPixel : 65536.f;
    const u32 top = px >= 65536.f ? 65536u : std::max(da_texture_tail_top, u32(1) << u32(std::ceil(std::log2(std::max(px, 1.f)))));
    for (const auto& pass : sh.passes)
    {
        if (!pass || !pass->T)
            continue;
        for (const auto& [stage, texture] : *pass->T)
            if (texture && texture->m_stream.load(std::memory_order_relaxed))
                texture->stream_want(top);
    }
}

void da_texture_stream_ask(CTexture* t)
{
    {
        std::lock_guard guard(g.lock);
        start();
        g.asked.push_back({t, 0});
    }
    g.wake.notify_one();
}

void da_texture_stream_file(CTexture* t)
{
    // A load that began before the season's switch may bring the old season's file.
    da_texture_stream_forget(t);
    t->m_filePending.store(true, std::memory_order_relaxed);
    {
        std::lock_guard guard(g.lock);
        start();
        g.asked.push_front({t, 0, false, true});
    }
    g.wake.notify_one();
}

void da_texture_stream_forget(CTexture* t)
{
    std::lock_guard guard(g.lock);
    g.asked.erase(std::remove_if(g.asked.begin(), g.asked.end(), [t](const Request& r) { return r.texture == t; }),
        g.asked.end());
    drop_job_texture(g.running, t);
    drop_job_texture(g.done, t);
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
        Job job{t, t->cName};
        job.season = true;
        job.whole = true;
        load_season(job, streamed ? 1 : 0);
        std::lock_guard guard(g.lock);
        if (season_done(job, g_retired))
            da_history_request_reset("texture season");
        release(job);
    }
    if (t->m_stream.load(std::memory_order_relaxed) && t->m_residentTop.load(std::memory_order_relaxed) < t->m_fullTop)
    {
        Job job{t, t->cName};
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

void da_texture_stream_frame()
{
    g.pxPerUnit = float(Device.dwHeight) / std::tan(deg2rad(Device.fFOV) * 0.5f);
    Retired retired;
    {
        std::lock_guard guard(g.lock);
        retired.take(g_retired);
    }
    const u32 frame = Device.dwFrame;
    if (g.started && frame - g.lastSwap >= kSwapFrames)
    {
        g.lastSwap = frame;
        std::lock_guard guard(g.lock);
        swap_done(retired);
    }
    if (g.started && frame - g.lastScan >= kScanFrames)
    {
        g.lastScan = frame;
        xr_vector<Idle> idle;
        collect_idle(idle);
        bool queued = false;
        std::lock_guard guard(g.lock);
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
            else if (std::none_of(g.asked.begin(), g.asked.end(), [t](const Request& r) { return r.texture == t; }))
            {
                g.asked.push_back({t, t->m_residentTop.load(std::memory_order_relaxed) / 2});
                queued = true;
            }
        }
        // The streamed chains' blocks keep the holes of the chains that went: the emptiest block's chains are loaded
        // again elsewhere, and the empty block goes back to the driver.
        UINT64 block = gvk::StreamedEvacuation(HW.pDevice);
        if (const UINT64 candidate = block ? 0 : gvk::StreamedEvacuationCandidate(HW.pDevice, kEvacuateSlackMb << 20))
        {
            xr_vector<UINT64> sizes;
            RImplementation.Resources->ForEachTexture([&](CTexture* t) {
                if (t->m_stream.load(std::memory_order_relaxed) && gvk::ResourceBlock(t->stream_surface()) == candidate)
                    sizes.push_back(gvk::ResourceBytes(t->stream_surface()));
            });
            if (gvk::StartStreamedEvacuation(HW.pDevice, candidate, sizes.data(), UINT(sizes.size())))
                block = candidate;
        }
        if (block)
        {
            RImplementation.Resources->ForEachTexture([&](CTexture* t) {
                if (!t->m_stream.load(std::memory_order_relaxed) || t->m_askedTop.load(std::memory_order_relaxed) ||
                    gvk::ResourceBlock(t->stream_surface()) != block ||
                    std::any_of(g.asked.begin(), g.asked.end(), [t](const Request& r) { return r.texture == t; }) ||
                    std::any_of(g.running.begin(), g.running.end(), [t](const Job* j) { return j->texture == t; }))
                    return;
                g.asked.push_back({t, t->m_residentTop.load(std::memory_order_relaxed), true});
                queued = true;
            });
        }
        if (queued)
            g.wake.notify_all();
    }
    if (retired.empty())
        return;
    // The ray tracing tables take the new views before the old ones go.
    da_rt_textures_replaced();
    retired.release_all();
}

void da_texture_stream_flush()
{
    if (!g.started)
        return;
    // The main thread loads what is queued itself, inside the frame the precache ends with: the workers are not waited
    // for, their loads may need that frame to end. What they hold comes a few frames later.
    for (;;)
    {
        Job* job;
        {
            std::lock_guard guard(g.lock);
            job = take_job();
        }
        if (!job)
            break;
        job->season ? load_season(*job) : load_chain(*job);
        finish_job(job);
    }
    Retired retired;
    {
        std::lock_guard guard(g.lock);
        swap_done(retired);
        retired.take(g_retired);
    }
    if (retired.empty())
        return;
    da_rt_textures_replaced();
    retired.release_all();
}

void da_texture_stream_shutdown()
{
    {
        std::lock_guard guard(g.lock);
        g_retired.release_all();
        if (!g.started)
            return;
        g.stopping = true;
        g.asked.clear();
    }
    g.wake.notify_all();
    for (std::thread& w : g.workers)
        if (w.joinable())
            w.join();
    std::lock_guard guard(g.lock);
    for (Job* job : g.done)
    {
        if (job->texture && job->season)
            job->texture->m_filePending.store(false, std::memory_order_relaxed);
        release(*job);
        xr_delete(job);
    }
    g.done.clear();
    g.started = false;
}
} // namespace xray::render

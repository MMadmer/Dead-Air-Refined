// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The [texload] numbers (da_texload.h).

#include "stdafx.h"

#include "da_texload.h"

#include <mutex>


namespace xray::render::RENDER_NAMESPACE
{
namespace
{
constexpr size_t kKeptBatchLines = 4;

struct TexloadGroup
{
    u32 count{};
    double total_ms{};
    float max_ms{};
    // Every load's time, for the p95 of the synchronous groups.
    xr_vector<float> times;
    u32 errors{};
    u64 bytes{};
    double read_ms{};
    double create_ms{};
    double codec_ms{};

    void add(const DaTexloadSample& sample, bool keep_times)
    {
        ++count;
        total_ms += sample.total_ms;
        max_ms = std::max(max_ms, sample.total_ms);
        if (keep_times)
            times.push_back(sample.total_ms);
        errors += sample.error ? 1 : 0;
        bytes += sample.bytes;
        read_ms += sample.read_ms;
        create_ms += sample.create_ms;
        codec_ms += sample.codec_ms;
    }
};

struct TexloadState
{
    std::mutex lock;

    TexloadGroup batch;
    string32 batch_label{};
    size_t batch_textures{};
    size_t batch_workers{};
    u64 batch_start{};
    u64 batch_end{};
    bool batch_running{};
    bool batch_unreported{};
    xr_vector<xr_string> batch_lines;

    // Synchronous loads (outside the pool) while a level loads and once it is in play; level_open from
    // the level's final upload to its unload.
    TexloadGroup load;
    TexloadGroup game;
    bool level_open{};
};

TexloadState& texload()
{
    static TexloadState state;
    return state;
}

thread_local bool t_batch_worker = false;
// A texture stream worker (da_texture_stream.cpp): its loads block no frame.
thread_local bool t_stream_worker = false;

double qpc_ticks_per_ms()
{
    static const double ticks = []
    {
        LARGE_INTEGER frequency;
        QueryPerformanceFrequency(&frequency);
        return double(frequency.QuadPart) / 1000.0;
    }();
    return ticks;
}

float ticks_to_ms(u64 ticks) { return float(double(ticks) / qpc_ticks_per_ms()); }

float p95(xr_vector<float> times)
{
    if (times.empty())
        return 0.f;
    const size_t k = std::min(times.size() - 1, (times.size() * 95 + 99) / 100 - 1);
    std::nth_element(times.begin(), times.begin() + k, times.end());
    return times[k];
}

// "35: 120.5 ms, max 12.3, p95 8.1" for the synchronous groups.
xr_string sync_paths(const TexloadGroup& g)
{
    string128 text;
    xr_sprintf(text, "%u: %.1f ms, max %.1f, p95 %.1f", g.count, g.total_ms, g.max_ms, p95(g.times));
    xr_string result = text;
    if (g.errors)
    {
        string32 part;
        xr_sprintf(part, "; errors %u", g.errors);
        result += part;
    }
    return result;
}

// Caller holds the lock.
void report_batch(TexloadState& s, float wait_ms)
{
    const TexloadGroup& g = s.batch;
    string32 errors{};
    if (g.errors)
        xr_sprintf(errors, ", errors %u", g.errors);
    string512 line;
    xr_sprintf(line,
        "batch %s: %zu textures queued, %u loads, %.0f MB, wall %.0f ms, "
        "wait %.0f ms, create %.0f ms, read %.0f ms, codec %.0f ms cpu, %zu workers%s",
        s.batch_label, s.batch_textures, g.count, double(g.bytes) / 1048576.0, ticks_to_ms(s.batch_end - s.batch_start),
        wait_ms, g.create_ms, g.read_ms, g.codec_ms, s.batch_workers, errors);
    Msg("* [texload] %s", line);
    if (s.batch_lines.size() == kKeptBatchLines)
        s.batch_lines.erase(s.batch_lines.begin());
    s.batch_lines.emplace_back(line);
    s.batch_unreported = false;
}

void report_sync(const TexloadGroup& g, pcstr when)
{
    Msg("* [texload] %s: %u sync loads, %.0f MB, %.0f ms (%s)", when, g.count, double(g.bytes) / 1048576.0,
        g.total_ms, sync_paths(g).c_str());
}

// The level is in play: loaded, and its precache frames are over.
bool level_in_play() { return g_pGameLevel && g_pGameLevel->bReady && !Device.dwPrecacheFrame; }

// CPU the codec threads spent on the running batch.
void texload_add_codec(double ms)
{
    TexloadState& s = texload();
    std::lock_guard guard(s.lock);
    if (s.batch_running)
        s.batch.codec_ms += ms;
}
} // namespace


void da_texload_log_stats()
{
    Msg("* [texload] live textures: %u", da_texload_live_textures());
    TexloadState& s = texload();
    std::lock_guard guard(s.lock);
    for (const xr_string& line : s.batch_lines)
        Msg("* [texload] %s", line.c_str());
    if (s.level_open)
    {
        report_sync(s.load, "level load so far");
        report_sync(s.game, "in game so far");
    }
    else
        Msg("* [texload] no level loaded");
}

DaGeometryTimer::DaGeometryTimer(bool alternative) : m_start(da_texload_ticks()), m_alternative(alternative) {}

DaGeometryTimer::~DaGeometryTimer()
{
    const float ms = da_texload_ms_since(m_start);
    const pcstr file = m_alternative ? "level.geomx" : "level.geom";
    Msg("* [texload] geometry %s: %.0f ms (cpu)", file, ms);
}

u64 da_texload_ticks()
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return u64(now.QuadPart);
}

float da_texload_ms_since(u64 ticks) { return ticks_to_ms(da_texload_ticks() - ticks); }

void da_texload_note(const DaTexloadSample& sample)
{
    if (t_stream_worker)
        return;
    TexloadState& s = texload();
    std::lock_guard guard(s.lock);
    if (t_batch_worker)
        s.batch.add(sample, false);
    else if (s.level_open && level_in_play())
        s.game.add(sample, true);
    else
        s.load.add(sample, true);
}

void da_texload_batch_worker() { t_batch_worker = true; }

void da_texload_stream_worker() { t_stream_worker = true; }

void da_texload_batch_begin(pcstr label, size_t textures, size_t workers)
{
    TexloadState& s = texload();
    std::lock_guard guard(s.lock);
    // A batch that finished while nobody joined it.
    if (s.batch_unreported && !s.batch_running)
        report_batch(s, 0.f);
    s.batch = {};
    xr_strcpy(s.batch_label, label);
    s.batch_textures = textures;
    s.batch_workers = workers;
    s.batch_start = da_texload_ticks();
    s.batch_end = s.batch_start;
    s.batch_running = true;
    s.batch_unreported = true;
}

void da_texload_batch_end()
{
    TexloadState& s = texload();
    std::lock_guard guard(s.lock);
    s.batch_end = da_texload_ticks();
    s.batch_running = false;
}

void da_texload_batch_joined(float wait_ms)
{
    TexloadState& s = texload();
    std::lock_guard guard(s.lock);
    if (s.batch_unreported && !s.batch_running)
        report_batch(s, wait_ms);
}

void da_texload_game_begin(float upload_ms)
{
    TexloadState& s = texload();
    std::lock_guard guard(s.lock);
    if (s.level_open)
        return;
    Msg("* [texload] final upload call %.0f ms", upload_ms);
    report_sync(s.load, "level load until the final upload");
    s.level_open = true;
}

void da_texload_game_end()
{
    TexloadState& s = texload();
    std::lock_guard guard(s.lock);
    if (s.level_open)
    {
        report_sync(s.load, "level unload: while loading");
        report_sync(s.game, "level unload: in game");
    }
    s.level_open = false;
    s.game = {};
    s.load = {};
}
} // namespace xray::render::RENDER_NAMESPACE

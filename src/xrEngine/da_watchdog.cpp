// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "da_watchdog.h"

#include "xrCore/Debug/CrashReport.h"
#include "xrCore/Platform/Fault.h"
#include "xrCore/Platform/System.h"
#include "xrCore/Platform/Thread.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

int g_dar_watchdog = 1;

namespace
{
constexpr u64 kHangMs = 15000;

std::atomic<u64> g_last_beat{0};
std::thread g_thread;
std::mutex g_lock;
std::condition_variable g_wake;
bool g_stop = false;
u32 g_main_thread = 0;
struct Watched
{
    u32 id;
    string64 name;
};
xr_vector<Watched> g_watched; // under g_lock

u64 now_ms()
{
    return duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void on_hang(u64 silent_ms)
{
    Msg("! [watchdog] no frame for %llu s: the game has stopped (main thread's stack below, a hang report is written)",
        silent_ms / 1000);
    xr_vector<Watched> watched;
    {
        std::lock_guard lock(g_lock);
        watched = g_watched;
    }
    for (Watched& w : watched)
        Platform::look_at_thread(w.id, [](const Platform::ThreadState& state, u64 instruction, void* name) {
            string128 title;
            xr_sprintf(title, "! [watchdog] %s:", static_cast<pcstr>(name));
            Msg("! [watchdog] %s at 0x%016llx", static_cast<pcstr>(name), instruction);
            xrDebug::LogStackTrace(title, state);
        }, w.name);

    const bool seen = Platform::look_at_thread(g_main_thread, [](const Platform::ThreadState& state, u64 instruction, void*) {
        // The instruction first: code without unwind data (the script JIT's) ends the walk before its first frame.
        Msg("! [watchdog] main thread at 0x%016llx", instruction);
        xrDebug::LogStackTrace("! [watchdog] main thread:", state);
        FlushLog();
        CrashReporter::WriteHang(state);
    }, nullptr);
    if (!seen)
    {
        Msg("! [watchdog] the main thread could not be read (error %d)", Platform::last_error());
        FlushLog();
    }
}

void run()
{
    bool reported = false;
    std::unique_lock lock(g_lock);
    while (!g_stop)
    {
        g_wake.wait_for(lock, std::chrono::milliseconds(500));
        if (g_stop)
            break;
        const u64 last = g_last_beat.load(std::memory_order_relaxed);
        const u64 now = now_ms();
        if (!last || now - last < kHangMs)
        {
            reported = false;
            continue;
        }
        // Nothing to report: someone is in the debugger, an error is being reported, or the switch is off.
        if (reported || !g_dar_watchdog || Platform::debugger_present() || xrDebug::ProcessingFailure())
            continue;
        reported = true;
        lock.unlock();
        on_hang(now - last);
        lock.lock();
    }
}
} // namespace

void da_watchdog_start()
{
    if (g_thread.joinable())
        return;
    g_main_thread = Platform::thread_id();
    g_last_beat.store(now_ms(), std::memory_order_relaxed);
    g_stop = false;
    g_thread = std::thread([] {
        Platform::set_thread_name("X-RAY Watchdog");
        run();
    });
}

void da_watchdog_stop()
{
    if (!g_thread.joinable())
        return;
    {
        std::lock_guard lock(g_lock);
        g_stop = true;
    }
    g_wake.notify_all();
    g_thread.join();
}

void da_watchdog_beat() { g_last_beat.store(now_ms(), std::memory_order_relaxed); }

void da_watchdog_watch(pcstr name)
{
    Watched w{ Platform::thread_id() };
    xr_strcpy(w.name, name);
    std::lock_guard lock(g_lock);
    g_watched.push_back(w);
}

void da_watchdog_unwatch()
{
    const u32 id = Platform::thread_id();
    std::lock_guard lock(g_lock);
    g_watched.erase(std::remove_if(g_watched.begin(), g_watched.end(), [&](const Watched& w) { return w.id == id; }),
        g_watched.end());
}

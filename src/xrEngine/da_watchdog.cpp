// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "da_watchdog.h"

#include "xrCore/Debug/CrashReport.h"
#include "xrCore/Debug/StackTrace.h"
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

u64 now_ms()
{
    return duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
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
        if (!CrashReporter::WriteHang(g_main_thread, now - last))
        {
            Msg("! [watchdog] no frame for %llu s: the game has stopped. No diagnostic report: nobody runs who could write one",
                (now - last) / 1000);
            // (To read a stack may wait for a lock that the thread holds: what is known is in the file before.)
            FlushLog();
            if (!LogStackTrace(g_main_thread, "[watchdog] main thread"))
                Msg("! [watchdog] what the main thread is at cannot be read");
        }
        FlushLog();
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

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Debug/CrashReport.h"
#include "xrCore/Threading/Lock.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <string_view>

// The memory the game shares with its reporter (docs/dead-air/DIAGNOSTIC_REPORTS.md, "The reporter"). The game writes into
// it what it is at while it runs, so that nothing has to be found out in a program that has just failed. Both are the same
// program: the form is nobody else's. It starts as zeros, and an address in it is one of the game.
namespace Report
{
enum class Kind : u32
{
    Session,
    Crash,
    Hang, // no frame for a long time: the engine's watchdog, da_watchdog.cpp
};

struct SessionLoad
{
    u64 samples;
    double systemCpuTotal;
    double processCpuTotal;
    double fpsTotal;
    double frameMillisecondsTotal;
    double renderMillisecondsTotal;
    u64 readBytesPerSecondTotal;
    u64 writeBytesPerSecondTotal;
    float systemCpuMaximum;
    float processCpuMaximum;
    float fpsMinimum;
    float fpsMaximum;
    float frameMillisecondsMaximum;
    float renderMillisecondsMaximum;
    u64 readBytesPerSecondMaximum;
    u64 writeBytesPerSecondMaximum;
};

struct AttachedDevice
{
    string32 kind;
    string128 state;
    bool used;
    float readings;
    u32 events;
    float age_ms;
    float oldest_ms;
};

struct RuntimeContext
{
    string32 renderer;
    string128 location;
    string64 activity;
    string64 lastOperation;
    string_path savePath;
    string256 gpuName;
    u32 gpuVendorId;
    u32 gpuDeviceId;
    u32 gpuFeatureLevel;
    u64 gpuDedicatedBytes;
    u64 gpuSharedBytes;
    u64 gpuDriverVersion;
    float systemCpuPercent;
    float processCpuPercent;
    u64 processReadBytesPerSecond;
    u64 processWriteBytesPerSecond;
    SessionLoad sessionLoad;
    CrashRuntimeTelemetry telemetry;
    u32 devices;
    AttachedDevice device[16];
};

// The files a report is made of, named the engine's way. Each is said once, as soon as it is known.
struct Places
{
    string_path reports;
    string_path log;
    string_path user_config;
    string_path fs_config;
    string_path working_folder;
    string_path app_data;
    string_path game_data;
    string_path content_state; // the folder of the content's manifest
};

struct Archive
{
    string128 name;
    u64 size;
    u32 time;
};

struct Content
{
    std::atomic<u32> archives;
    Archive archive[1024];
    std::atomic<u32> skipped;
    string256 skipped_bundle[64];
    bool manifest;
};

struct Question
{
    Kind kind;
    u32 thread;      // that failed, or that makes no frames
    u32 asker;       // that asks
    int last_error;  // of the thread that failed
    bool tell_stack; // the log has not told it yet
    u64 silent_ms;
    const LockWait* lock_waits;
    // What failed and the registers of its thread, in the system's own form (Report/Game.h of its platform).
    alignas(16) std::byte failure[4096];
};

// What a frozen game tells of its threads where no other process can walk their stacks, in the system's own form.
struct Threads
{
    alignas(16) std::byte told[256 * 1024];
};

struct Answer
{
    bool written;
    string_path path;
    char told[256 * 1024]; // for the log
};

struct Block
{
    std::atomic<u32> context_version; // odd while the context is written
    RuntimeContext context;
    CrashGpuMemory gpu_memory;
    Places places;
    Content content;
    LogEnd log; // the file lacks what the game had no time to write
    u64 session_start; // now_ms

    // One question at a time. The answer is there when it has the number of the question.
    std::atomic<u32> asked;
    std::atomic<u32> answered;
    std::atomic<bool> leave;
    Question question;
    Threads threads;
    Answer answer;
};

// What does not fit is cut: half a name says more than none.
inline void copy_text(pstr to, const size_t size, pcstr from)
{
    const size_t length = from ? std::min(std::strlen(from), size - 1) : 0;
    std::memcpy(to, from, length);
    to[length] = 0;
}
template <size_t Size>
void copy_text(char (&to)[Size], pcstr from) { copy_text(to, Size, from); }

// The steady clock, which both processes read alike.
inline u64 now_ms()
{
    return static_cast<u64>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

// The first word of a reporter's command line; the rest is what it inherits, as Link.h of the system has it.
constexpr pcstr REPORTER_KEY = "-report_for";

// The names of the reports in their folder.
constexpr pcstr REPORT_PREFIX = "dar-report-";
constexpr pcstr CRASH_PREFIX = "dar-report-crash-";
constexpr pcstr HANG_PREFIX = "dar-report-hang-";
constexpr pcstr SESSION_PREFIX = "dar-report-session-";
// The engine's name of a file in a folder it names, and the disk's for what opens a file by itself.
xr_string in_folder(pcstr folder, std::string_view name);
} // namespace Report

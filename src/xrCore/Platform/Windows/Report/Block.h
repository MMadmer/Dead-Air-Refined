// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Debug/CrashReport.h"
#include "xrCore/Threading/Lock.hpp"

#include <windows.h>

#include <algorithm>
#include <atomic>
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
};

// The files a report is made of. Each is said once, as soon as it is known.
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
    EXCEPTION_RECORD exception;
    CONTEXT registers;
};

struct Answer
{
    bool written;
    string_path path;
    char told[256 * 1024]; // for the log
};

// The end of the log, which the file lacks as long as the stream has not written it.
struct LogEnd
{
    std::atomic<u64> written; // bytes since the start
    char bytes[256 * 1024];
};

struct Block
{
    std::atomic<u32> context_version; // odd while the context is written
    RuntimeContext context;
    CrashGpuMemory gpu_memory;
    Places places;
    Content content;
    LogEnd log;
    u64 session_start; // GetTickCount64

    // One question at a time. The answer is there when it has the number of the question.
    std::atomic<u32> asked;
    std::atomic<u32> answered;
    std::atomic<bool> leave;
    Question question;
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

// The first word of a reporter's command line; the rest are the handles it inherits: the block, the event of a question, the
// event of an answer, the game.
constexpr pcstr REPORTER_KEY = "-report_for";

// The program as a reporter. Returns when the game has ended or let it go.
int serve(HANDLE block, HANDLE question, HANDLE answer, HANDLE game);

// The names of the reports in their folder.
constexpr pcstr REPORT_PREFIX = "dar-report-";
constexpr pcstr CRASH_PREFIX = "dar-report-crash-";
constexpr pcstr HANG_PREFIX = "dar-report-hang-";
constexpr pcstr SESSION_PREFIX = "dar-report-session-";
xr_string in_folder(pcstr folder, std::string_view name);
} // namespace Report

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <atomic>
#include <span>

struct CrashRuntimeTelemetry
{
    size_t textureBytes{};
    size_t modelBytes{};
    size_t soundBytes{};
    size_t luaBytes{};
    u32 alifeObjects{};
    u32 onlineObjects{};
    u32 pendingReleaseObjects{};
    float fps{};
    float frameMilliseconds{};
    float renderMilliseconds{};
};

// A device a person holds or wears: what it is and how soon it is heard. Never its name, which may hold its owner's.
struct CrashDevice
{
    pcstr kind;
    pcstr state;
    bool used;
    float readings; // a second, 0: it speaks by itself
    u32 events; // of the last seconds, and how old they were when they were heard, on average and at most
    float age_ms;
    float oldest_ms;
};

// The adapter's video memory: on the card (local) and in system memory (non-local), each the budget the system gives
// the process and what it uses of it.
struct CrashGpuMemory
{
    u64 localBudget{};
    u64 localUsage{};
    u64 nonLocalBudget{};
    u64 nonLocalUsage{};
};

// The active renderer's figures for the adapter of these ids (0: whichever it uses), false when it has none. Called once a
// second and by a thread that has failed: it takes no lock and makes no call that may wait on the graphics driver.
using CrashGpuMemoryProvider = bool (*)(u32 vendorId, u32 deviceId, CrashGpuMemory& figures);

// The end of the log, whatever its file has of it: the bytes since the start of the program, each at its number modulo the
// size.
struct LogEnd
{
    std::atomic<u64> written;
    std::atomic<u64> file_start; // the number of the file's first byte
    char bytes[256 * 1024];
};

namespace Platform
{
struct Fault;
} // namespace Platform

// The reports of a failure, of a freeze and of a running game (docs/dead-air/DIAGNOSTIC_REPORTS.md). A process of its own
// makes them, the same program started with a switch: what has failed only says that it has.
namespace CrashReporter
{
// The first thing in a program that has a reporter. True in the reporter itself: its work is done, it ends with `code`.
[[nodiscard]] bool Serve(int& code);

void Initialize();
// Starts the reporter ahead: it also tells of an end that asks for no report. A failure without one starts it first.
void Start();
// Ends it: of a game that has ended nothing runs.
void Finalize();

// The renderer that runs says where the report's video memory lines come from; without one a report has none.
void SetGpuMemoryProvider(CrashGpuMemoryProvider provider);
void OnFilesystemInitialized();
// The player's configuration, a full path or a name in the folder of the app data.
void SetUserConfig(pcstr name);
void SetLogFile(pcstr path);
// The log writes itself here, where the reporter sees it too.
LogEnd& LogMemory();

// The content's state as the mount gate found it. What was noted of archives before is forgotten.
void SetContent(pcstr state_folder, bool manifest);
void NoteArchive(pcstr path, u64 size, u32 time);
void NoteSkippedBundle(pcstr name);

void SetRenderer(pcstr renderer);
void SetGpuInfo(pcstr name, u32 vendorId, u32 deviceId, u64 dedicatedBytes, u64 sharedBytes,
    u32 featureLevel, u64 driverVersion);
void SetDevices(std::span<const CrashDevice> devices);
void SetLocation(pcstr location);
void SetSavePath(pcstr path);
void BeginOperation(pcstr operation);
void EndOperation();
void UpdateTelemetry(const CrashRuntimeTelemetry& telemetry);
void SamplePerformance(float fps, float frameMilliseconds, float renderMilliseconds);

// Of the calling thread, which waits for it; the log is told what was found out. `tell_stack`: it has not told the stack of
// the failure. False when there was no reporter to ask.
bool WriteCrash(Platform::Fault& fault, bool tell_stack);
// Of a game that has made no frame for so long: what every thread is at and who waits for whom, `thread` (which makes the
// frames) first. The caller waits for it, and the log is told.
bool WriteHang(u32 thread, u64 silent_ms);

// Of the running game, which goes on meanwhile. False when none can be made now.
bool BeginSession();
enum class Session : u8
{
    None,
    Writing,
    Written, // LatestReportPath
    Failed,
};
// What became of it: the frames ask, and the log is told the first time.
Session GetSession();

pcstr LatestReportPath();
pcstr PendingCrashReportPath();
bool MarkCrashReportHandled(pcstr reportPath);
} // namespace CrashReporter

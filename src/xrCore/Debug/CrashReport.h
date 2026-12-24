// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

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

// The adapter's video memory: on the card (local) and in system memory (non-local), each the budget the system gives
// the process and what it uses of it.
struct CrashGpuMemory
{
    u64 localBudget{};
    u64 localUsage{};
    u64 nonLocalBudget{};
    u64 nonLocalUsage{};
};

// The active renderer's figures for the adapter of these ids (0: whichever it uses), false when it has none. Called while
// a report is written, in a crashed process too: it takes no lock and makes no call that may wait on the graphics driver.
using CrashGpuMemoryProvider = bool (*)(u32 vendorId, u32 deviceId, CrashGpuMemory& figures);

namespace Platform
{
struct Fault;
struct ThreadState;
} // namespace Platform

namespace CrashReporter
{
void Initialize();
// The renderer that runs says where the report's video memory lines come from; without one a report has none.
void SetGpuMemoryProvider(CrashGpuMemoryProvider provider);
void OnFilesystemInitialized();
void SetRenderer(pcstr renderer);
void SetGpuInfo(pcstr name, u32 vendorId, u32 deviceId, u64 dedicatedBytes, u64 sharedBytes,
    u32 featureLevel, u64 driverVersion);
void SetLocation(pcstr location);
void SetSavePath(pcstr path);
void BeginOperation(pcstr operation);
void EndOperation();
void UpdateTelemetry(const CrashRuntimeTelemetry& telemetry);
void SamplePerformance(float fps, float frameMilliseconds, float renderMilliseconds);
bool WriteCrash(Platform::Fault& fault);
bool WriteSession();
// A report of a game that stopped drawing, the stack of the frozen thread's context (the engine's watchdog).
bool WriteHang(const Platform::ThreadState& frozenThread);
pcstr LatestReportPath();
pcstr PendingCrashReportPath();
bool MarkCrashReportHandled(pcstr reportPath);
}

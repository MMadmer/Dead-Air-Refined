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

struct _EXCEPTION_POINTERS;
struct _CONTEXT;

namespace CrashReporter
{
XRCORE_API void Initialize();
// The renderer that runs says where the report's video memory lines come from; without one a report has none.
XRCORE_API void SetGpuMemoryProvider(CrashGpuMemoryProvider provider);
XRCORE_API void OnFilesystemInitialized();
XRCORE_API void SetRenderer(pcstr renderer);
XRCORE_API void SetGpuInfo(pcstr name, u32 vendorId, u32 deviceId, u64 dedicatedBytes, u64 sharedBytes,
    u32 featureLevel, u64 driverVersion);
XRCORE_API void SetLocation(pcstr location);
XRCORE_API void SetSavePath(pcstr path);
XRCORE_API void BeginOperation(pcstr operation);
XRCORE_API void EndOperation();
XRCORE_API void UpdateTelemetry(const CrashRuntimeTelemetry& telemetry);
XRCORE_API void SamplePerformance(float fps, float frameMilliseconds, float renderMilliseconds);
XRCORE_API bool WriteCrash(_EXCEPTION_POINTERS* exceptionPointers);
XRCORE_API bool WriteSession();
// A report of a game that stopped drawing, the stack of the frozen thread's context (the engine's watchdog).
XRCORE_API bool WriteHang(const _CONTEXT& frozenThread);
XRCORE_API pcstr LatestReportPath();
XRCORE_API pcstr PendingCrashReportPath();
XRCORE_API bool MarkCrashReportHandled(pcstr reportPath);
}

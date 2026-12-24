// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Debug/CrashReport.h"

// Here a failure is told by the log and by the system's own dump: there is no report to write and none to send.
namespace CrashReporter
{
void Initialize() {}
void SetGpuMemoryProvider(CrashGpuMemoryProvider) {}
void OnFilesystemInitialized() {}
void SetRenderer(pcstr) {}
void SetGpuInfo(pcstr, u32, u32, u64, u64, u32, u64) {}
void SetLocation(pcstr) {}
void SetSavePath(pcstr) {}
void BeginOperation(pcstr) {}
void EndOperation() {}
void UpdateTelemetry(const CrashRuntimeTelemetry&) {}
void SamplePerformance(float, float, float) {}
bool WriteCrash(Platform::Fault&) { return false; }
bool WriteSession() { return false; }
bool WriteHang(const Platform::ThreadState&) { return false; }
pcstr LatestReportPath() { return ""; }
pcstr PendingCrashReportPath() { return ""; }
bool MarkCrashReportHandled(pcstr) { return false; }
} // namespace CrashReporter

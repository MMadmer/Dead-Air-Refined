// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Debug/CrashReport.h"

#include "ThreadState.h"

#include "xrCore/Debug/StackTrace.h"
#include "xrCore/Platform/Thread.h"
#include "xrCore/log.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

// Here a failure is told by the log and by the system's own dump: there is no report to write and none to send.
namespace CrashReporter
{
bool Serve(int&) { return false; }
void Initialize() {}
void Start() {}
void Finalize() {}
void SetGpuMemoryProvider(CrashGpuMemoryProvider) {}
void OnFilesystemInitialized() {}
void SetUserConfig(pcstr) {}
void SetLogFile(pcstr) {}
LogEnd& LogMemory()
{
    static constinit LogEnd s_end{};
    return s_end;
}
void SetContent(pcstr, bool) {}
void NoteArchive(pcstr, u64, u32) {}
void NoteSkippedBundle(pcstr) {}
void SetRenderer(pcstr) {}
void SetGpuInfo(pcstr, u32, u32, u64, u64, u32, u64) {}
void SetLocation(pcstr) {}
void SetSavePath(pcstr) {}
void BeginOperation(pcstr) {}
void EndOperation() {}
void UpdateTelemetry(const CrashRuntimeTelemetry&) {}
void SamplePerformance(float, float, float) {}
bool WriteCrash(Platform::Fault&, bool) { return false; }

bool WriteHang(const u32 thread, const u64 silent_ms)
{
    Msg("! [watchdog] no frame for %llu s: the game has stopped (every thread's stack below)", silent_ms / 1000);
    const auto tell = [](const u32 id, std::string name)
    {
        Platform::look_at_thread(id, [](const Platform::ThreadState& state, const u64 instruction, void* const title)
        {
            Msg("! [watchdog] %s at 0x%016llx:", static_cast<const std::string*>(title)->c_str(), instruction);
            for (const xr_string& frame : BuildStackTrace(state, 64))
                Log(frame.c_str());
        }, &name);
    };
    tell(thread, "main thread");
    const u32 self = Platform::thread_id();
    std::error_code error;
    for (const auto& task : std::filesystem::directory_iterator("/proc/self/task", error))
    {
        const u32 id = static_cast<u32>(std::strtoul(task.path().filename().c_str(), nullptr, 10));
        std::string name;
        std::getline(std::ifstream(task.path() / "comm"), name);
        if (id != thread && id != self)
            tell(id, "thread \"" + name + '"');
    }
    return true;
}

bool BeginSession() { return false; }
Session GetSession() { return Session::None; }
pcstr LatestReportPath() { return ""; }
pcstr PendingCrashReportPath() { return ""; }
bool MarkCrashReportHandled(pcstr) { return false; }
} // namespace CrashReporter

#include "stdafx.h"

#include "xrEngine/Start/StartupProfile.h"
#include "xrEngine/x_ray.h"
#include "xrContentSync/ContentPaths.h"
#include "xrContentSync/UpdateJournal.h"
#include "xrCore/Debug/CrashReport.h"

// Always request high performance GPU
extern "C"
{
// https://docs.nvidia.com/gameworks/content/technologies/desktop/optimus.htm
__declspec(dllexport) u32 NvOptimusEnablement = 0x00000001; // NVIDIA Optimus

// https://gpuopen.com/amdpowerxpressrequesthighperformance/
__declspec(dllexport) u32 AmdPowerXpressRequestHighPerformance = 0x00000001; // PowerXpress or Hybrid Graphics
}

namespace
{
std::filesystem::path installation()
{
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return std::filesystem::path(path).parent_path();
}
} // namespace

int entry_point(pcstr commandLine)
{
    StartupProfileBegin();

    // An update that was cut off left files of two versions: the updater puts the old ones back and
    // starts the game again.
    if (const std::filesystem::path root = installation();
        UpdateJournal::Unfinished(root) && UpdateJournal::StartRecovery(root, GetCommandLineW()))
        return 0;

    CApplication app{ commandLine };
    return app.Run();
}

int APIENTRY WinMain(HINSTANCE inst, HINSTANCE prevInst, char* commandLine, int cmdShow)
{
    // The installer and the uninstaller watch this name (AppMutex / CheckForMutexes) and refuse
    // to run while it exists, which is what stops either of them from replacing or deleting
    // files the running game has open. It is NOT a single-instance guard: an existing mutex is
    // fine, the handle simply has to live as long as the process does.
    const HANDLE running = CreateMutexW(nullptr, FALSE, ContentPaths::GameMutexName);

    // The game's reporter is the same program: it does nothing else.
    int result = 0;
    if (!CrashReporter::Serve(result))
        result = entry_point(commandLine);

    if (running)
        CloseHandle(running);
    return result;
}

#include "stdafx.h"

#include "xrEngine/Start/StartupProfile.h"
#include "xrEngine/x_ray.h"
#include "xrContentSync/ContentPaths.h"
#include "xrServices/UpdaterProgram.h"

// Always request high performance GPU
extern "C"
{
// https://docs.nvidia.com/gameworks/content/technologies/desktop/optimus.htm
__declspec(dllexport) u32 NvOptimusEnablement = 0x00000001; // NVIDIA Optimus

// https://gpuopen.com/amdpowerxpressrequesthighperformance/
__declspec(dllexport) u32 AmdPowerXpressRequestHighPerformance = 0x00000001; // PowerXpress or Hybrid Graphics
}

int entry_point(pcstr commandLine)
{
    StartupProfileBegin();

    if (UpdaterProgram::Recover())
        return 0;

    // The installer and the uninstaller watch this name (AppMutex / CheckForMutexes) and refuse
    // to run while it exists, which is what stops either of them from replacing or deleting
    // files the running game has open. It is NOT a single-instance guard: an existing mutex is
    // fine, the handle simply has to live as long as the process does.
    const HANDLE running = CreateMutexW(nullptr, FALSE, ContentPaths::GameMutexName);

    CApplication app{ commandLine };

    const int result = app.Run();

    if (running)
        CloseHandle(running);

    return result;
}

int StackoverflowFilter(const int exceptionCode)
{
    if (exceptionCode == EXCEPTION_STACK_OVERFLOW)
        return EXCEPTION_EXECUTE_HANDLER;
    return EXCEPTION_CONTINUE_SEARCH;
}

int APIENTRY WinMain(HINSTANCE inst, HINSTANCE prevInst, char* commandLine, int cmdShow)
{
    int result = 0;
    // Recover enough stack space before entering the regular fatal-error path.
    __try
    {
        result = entry_point(commandLine);
    }
    __except (StackoverflowFilter(GetExceptionCode()))
    {
        _resetstkoflw();
        FATAL("stack overflow");
    }

    return result;
}

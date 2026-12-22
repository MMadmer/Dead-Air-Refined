#include "stdafx.h"

#include "xrEngine/x_ray.h"
#include "xrGame/xrGame.h"
#include "xrContentSync/ContentPaths.h"

// Always request high performance GPU
extern "C"
{
// https://docs.nvidia.com/gameworks/content/technologies/desktop/optimus.htm
XR_EXPORT u32 NvOptimusEnablement = 0x00000001; // NVIDIA Optimus

// https://gpuopen.com/amdpowerxpressrequesthighperformance/
XR_EXPORT u32 AmdPowerXpressRequestHighPerformance = 0x00000001; // PowerXpress or Hybrid Graphics
}

// A whole word of the command line: -nogame is no part of -nogameintro.
static bool has_key(pcstr line, pcstr key)
{
    const size_t length = strlen(key);
    for (pcstr at = strstr(line, key); at; at = strstr(at + length, key))
    {
        if (!at[length] || isspace(static_cast<unsigned char>(at[length])))
            return true;
    }
    return false;
}

int entry_point(pcstr commandLine)
{
    StartupProfileBegin();

    // The installer and the uninstaller watch this name (AppMutex / CheckForMutexes) and refuse
    // to run while it exists, which is what stops either of them from replacing or deleting
    // files the running game has open. It is NOT a single-instance guard: an existing mutex is
    // fine, the handle simply has to live as long as the process does.
    const HANDLE running = CreateMutexW(nullptr, FALSE, ContentPaths::GameMutexName);

    auto* game = has_key(commandLine, "-nogame") ? nullptr : &xrGame;

    // The renderer modules are loaded by the engine, the chosen one first (CEngineAPI::SelectRenderer).
    CApplication app{ commandLine, game };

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

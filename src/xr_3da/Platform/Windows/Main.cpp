// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xr_3da/Program.h"

#include "xrContentSync/ContentPaths.h"

#include <windows.h>

// The drivers of a laptop with two graphics cards look for these names in the program and give it the fast one.
extern "C"
{
__declspec(dllexport) u32 NvOptimusEnablement = 1;
__declspec(dllexport) u32 AmdPowerXpressRequestHighPerformance = 1;
}

int APIENTRY WinMain(HINSTANCE, HINSTANCE, char* const command_line, int)
{
    // The installer and the uninstaller watch this name (AppMutex / CheckForMutexes) and refuse
    // to run while it exists, which is what stops either of them from replacing or deleting
    // files the running game has open. It is NOT a single-instance guard: an existing mutex is
    // fine, the handle simply has to live as long as the process does.
    const HANDLE running = CreateMutexW(nullptr, FALSE, ContentPaths::GameMutexName);
    const int result = run_program(command_line);
    if (running)
        CloseHandle(running);
    return result;
}

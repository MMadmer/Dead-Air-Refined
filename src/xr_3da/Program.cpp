// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "Common/Common.hpp"
#include "xrCore/xrCore.h"
#include "xrEngine/Engine.h"

#include "Program.h"

#include "xrCore/Debug/CrashReport.h"
#include "xrEngine/Start/StartupProfile.h"
#include "xrEngine/x_ray.h"
#include "xrServices/UpdaterProgram.h"

int run_program(const pcstr command_line)
{
    // The game's reporter is the same program: it does nothing else.
    if (int result = 0; CrashReporter::Serve(result))
        return result;

    StartupProfileBegin();
    if (UpdaterProgram::Recover())
        return 0;

    CApplication app{command_line};
    return app.Run();
}

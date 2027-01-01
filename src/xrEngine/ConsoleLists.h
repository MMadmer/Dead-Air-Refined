// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// configs\engine\console_window.ltx: the lists the console keeps.
struct ConsoleLists
{
    u32 history, longest;
    int shown;
    u32 looked_every;

    void Read(const Tuning::Section& in)
    {
        in(history, "history", 1);
        in(longest, "longest", 1);
        in(shown, "shown", 1);
        in(looked_every, "looked_every", 1);
    }
};
inline const Tuning::Table<ConsoleLists> g_console_lists{"engine_console_lists"};

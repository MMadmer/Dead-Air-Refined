// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

namespace ui
{
// configs\engine\window_gamepad.ltx
struct StickStep
{
    float along, across;

    void Read(const Tuning::Section& in)
    {
        in(along, "along");
        in(across, "across");
    }
};
inline const Tuning::Table<StickStep> g_stick_step{"engine_stick_steps"};
} // namespace ui

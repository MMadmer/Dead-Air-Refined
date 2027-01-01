// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// What the drives of a creature have in common (configs\engine\creature_drives.ltx).
struct DrivesData
{
    u32 looks_again; // ms
    float speed_by_real;

    // The speed that is shown of the one it wanted and the one it went with.
    [[nodiscard]] float shown(const float wanted, const float real) const
    {
        return (1.f - speed_by_real) * wanted + speed_by_real * real;
    }

    void Read(const Tuning::Section& in)
    {
        in(looks_again, "looks_again");
        in(speed_by_real, "speed_by_real", 0.f, 1.f);
    }
};
inline const Tuning::Table<DrivesData> g_drives{"engine_drives"};

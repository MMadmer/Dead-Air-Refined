// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// The highest rank of an artefact each kind of detector finds (configs\engine\detectors.ltx).
struct DetectorRanks
{
    u8 simple, advanced, elite;

    void Read(const Tuning::Section& in)
    {
        in(simple, "simple");
        in(advanced, "advanced");
        in(elite, "elite");
    }
};
inline const Tuning::Table<DetectorRanks> g_detector_ranks{"engine_detector_ranks"};

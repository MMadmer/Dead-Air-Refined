// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// What blows and falls do to things (configs\engine\struck_things.ltx).
struct StruckThings
{
    float hurts_from, breaks_from, sounds_from, let_go;
    shared_str piece;
    u32 piece_stays;

    void Read(const Tuning::Section& in)
    {
        in(hurts_from, "hurts_from");
        in(breaks_from, "breaks_from");
        in(sounds_from, "sounds_from");
        in(piece, "piece");
        in(piece_stays, "piece_stays");
        in(let_go, "let_go");
    }
};
inline const Tuning::Table<StruckThings> g_struck_things{"engine_struck_things"};

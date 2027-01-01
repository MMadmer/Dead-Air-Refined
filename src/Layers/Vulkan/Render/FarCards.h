// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How the picture that stands for a far plant is placed and how it leaves: those of a level, of the trees and of the reeds
// alike.
#pragma once

#include "xrCore/Tuning.h"

namespace xray::render
{
// configs\engine\far_cards.ltx.
struct FarCards
{
    float thins_over, gone_at, dissolves_over, nearer;

    void Read(const Tuning::Section& in)
    {
        in(thins_over, "thins_over");
        in(gone_at, "gone_at");
        in(dissolves_over, "dissolves_over", EPS);
        in(nearer, "nearer");
    }
};
inline const Tuning::Table<FarCards> g_far_cards{"engine_far_cards"};
} // namespace xray::render

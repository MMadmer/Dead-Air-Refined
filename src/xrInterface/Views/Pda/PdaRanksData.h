// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// The page of the ranks, pda_look.ltx.
struct PdaRanksData
{
    float faction_gap, money_gap, deed_gap, card_room;
    void Read(const Tuning::Section& in)
    {
        in(faction_gap, "faction_gap");
        in(money_gap, "money_gap");
        in(deed_gap, "deed_gap");
        in(card_room, "card_room");
    }
};
inline const Tuning::Table<PdaRanksData> g_pda_ranks{"engine_pda_ranks"};

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What one who is offline is about on the game graph, as numbers: for whoever shows it and changes nothing.
#pragma once

#include "xrAICore/Navigation/game_graph_space.h"

struct OfflineLeg
{
    bool walks = false; // to `next`; else he stays
    bool ends = false;  // what he goes to lies at the point he walks to, or at the one he is at
    GameGraph::_GRAPH_ID next = GameGraph::_GRAPH_ID(-1);
    u32 end_node = u32(-1);
    Fvector end{};
    float walked = 0; // metres from the point he is at
    float speed = 0;  // metres in a second at the usual pace of time
};

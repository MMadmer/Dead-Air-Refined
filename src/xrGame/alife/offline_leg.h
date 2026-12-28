// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What one who is offline is about on the game graph, as numbers: for whoever shows it and changes nothing. And the one way
// to put a squad that is offline somewhere else.
#pragma once

#include "xrAICore/Navigation/game_graph_space.h"

class CSE_ALifeOnlineOfflineGroup;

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

// The squad and everybody in it stand at `place`, on the level's node `node`, at a vertex of the game graph from now on. Not
// for one that is online (src/xrGame/alife/alife_online_offline_group.cpp).
void StandAt(CSE_ALifeOnlineOfflineGroup& squad, GameGraph::_GRAPH_ID vertex, u32 node, const Fvector& place);

// Where a squad becomes real that the life has in a fight: each side on its own half of the ground, facing the other.
// False when it is in none. For a squad of the level that is up.
bool SideOfFight(const CSE_ALifeOnlineOfflineGroup& squad, Fvector& place, u32& node, float& yaw);

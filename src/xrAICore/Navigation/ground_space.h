// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ground of a level as a space of the navigation: the nodes of its graph.
#pragma once

#include "xrNav/Space.h"

class AISpaceBase;

namespace LevelGraph
{
class CPieces;
}

class CGroundSpace final : public Nav::Space
{
    const AISpaceBase& m_ai;

    bool search_nodes(const Nav::Query& query, xr_vector<u32>& way) const;
    bool search_pieces(const LevelGraph::CPieces& pieces, const Nav::Query& query, xr_vector<u32>& way) const;

public:
    explicit CGroundSpace(const AISpaceBase& ai) : m_ai(ai) {}

    // Node by node, and over the pieces of the ground (ground_pieces.h) when the goal is farther than one search may see.
    bool search(const Nav::Query& query, xr_vector<u32>& way) const override;
};

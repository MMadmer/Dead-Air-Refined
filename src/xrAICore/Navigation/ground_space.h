// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ground of a level as a space of the navigation: the nodes of its graph.
#pragma once

#include "xrNav/Space.h"

class AISpaceBase;
class CLevelGraph;

namespace LevelGraph
{
struct SLongWay;
}

class CGroundSpace final : public Nav::Space
{
    const AISpaceBase& m_ai;

public:
    explicit CGroundSpace(const AISpaceBase& ai) : m_ai(ai) {}

    bool search(const Nav::Query& query, u32 visits, xr_vector<u32>& way) const override;
    // Node by node, and over the pieces of the ground (ground_pieces.h) when the goal is farther than a slice sees.
    std::unique_ptr<Nav::Search> make_search() const override;

    // ---- What searches are made of ----

    struct Look
    {
        bool found;
        u32 seen; // nodes
    };

    const CLevelGraph& graph() const;
    // Both ends are nodes of the level, and as far as the pieces know, some way leads there.
    bool may_lead(const Nav::Query& query) const;
    Look look(const Nav::Query& query, u32 visits, xr_vector<u32>& way) const;
    // By the nodes of one leg of a long way, whose clusters `clusters` has room to mark.
    Look look_along(const LevelGraph::SLongWay& plan, u32 leg, u32 from, u32 links, xr_vector<bool>& clusters, xr_vector<u32>& way) const;
};

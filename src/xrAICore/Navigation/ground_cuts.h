// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What closed nodes make of the pieces of a level's ground (ground_pieces.h).
#pragma once

#include "xrAICore/Navigation/level_graph_node_set.h"
#include "xrCore/Threading/Lock.hpp"

#include <memory>

namespace LevelGraph
{
class CPieces;

// Where one gets from a piece to another: over the border of two clusters, or by a step that leads one way.
struct SCrossing
{
    u32 from, to;
    u16 piece; // of `from`
};

// The pieces of one cluster with some of its nodes closed.
struct SClusterCut
{
    u32 pieces{};
    xr_vector<u16> first; // of every cell: the nodes in the cells before it
    xr_vector<u16> of_nodes; // the piece of every node, in the order of the cells
};

// Nodes that are closed to one search after another, such as the border of where a creature may be. What they make of a
// cluster is found when the first long way comes there and is there for all the others.
class CBorder
{
public:
    explicit CBorder(CNodeSet nodes) : m_nodes(std::move(nodes)) {}

    const CNodeSet& nodes() const { return m_nodes; }

private:
    friend class CPieces;

    struct SCluster
    {
        bool touched{}; // some of the nodes are its own
        u32 version{};
        std::unique_ptr<const SClusterCut> cut;
        std::unique_ptr<const xr_vector<SCrossing>> crossings;
    };

    const CNodeSet m_nodes;
    // Held while a cluster is looked up or cut, which takes some tens of microseconds.
    mutable Lock m_lock;
    mutable u32 m_version{}; // of the pieces
    mutable xr_vector<SCluster> m_clusters; // all of the level's, since the first long way
};
} // namespace LevelGraph

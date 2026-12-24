// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The nodes of a level in pieces, for the ways too long to be found node by node. The grid is cut into clusters of
// 32 x 32 cells; a piece is the nodes of a cluster that reach each other inside of it. What leads from piece to piece -
// over the border of two clusters, or by a step that goes one way - is kept as one crossing for every two of them. So a
// search over the pieces sees thousands of places where the nodes are a million, and it finds a way exactly when there
// is one.
#pragma once

#include "xrAICore/Navigation/level_graph_mask.h"

class CLevelGraph;

namespace LevelGraph
{
// A way over the pieces, as legs a search by nodes takes one after another: a leg stays in clusters a slice of the search
// can see whole. The last node of a leg leads straight to the first one of the next.
struct SLongWay
{
    struct SLeg
    {
        u32 from, to;
        u32 first, end; // of its clusters
        u32 nodes; // of them all
    };
    xr_vector<SLeg> legs;
    xr_vector<u32> clusters;
};

class CPieces
{
    static constexpr u32 ClusterCells = 32;
    static constexpr u16 Nowhere = u16(-1); // the piece of a node nobody can stand on

    struct SCluster
    {
        u32 nodes{}, pieces{};
        u32 version{}; // of the pieces when it or one beside it was made
        bool changed{};
        xr_vector<SCrossing> crossings; // by the piece they lead from
    };
    class CPlan;

    const CLevelGraph* m_graph{};
    u32 m_columns{}, m_rows{}; // clusters along x and z
    xr_vector<u16> m_pieces; // of every node, counted in its cluster
    xr_vector<SCluster> m_clusters;
    xr_vector<u32> m_first; // the pieces of the clusters before this one; one more entry than there are clusters
    xr_vector<u32> m_islands; // of every piece: equal where neighbours lead from one to the other, whichever way
    xr_vector<u32> m_changed;
    u32 m_version{};

    template <typename F>
    void for_nodes(u32 cluster, const F& found) const;
    template <typename Open, typename Piece>
    u32 split(u32 cluster, const Open& open, const Piece& piece_of) const;
    template <typename Piece>
    void join(u32 cluster, const Piece& piece_of, xr_vector<SCrossing>& crossings) const;
    template <typename F>
    void for_neighbours(u32 cluster, const F& found) const;
    void split(u32 cluster);
    void join(u32 cluster);
    void count_islands();

    // ---- What closed nodes make of a cluster ----

    template <typename Open>
    std::unique_ptr<const SClusterCut> cut(u32 cluster, const Open& open) const;
    u32 place_in(const SClusterCut& cut, u32 vertex_id) const;
    // Of a border: null where it closes nothing, and the level's own crossings where it is not near. The first who asks
    // for a cluster cuts it, with the border's lock held.
    void open_cuts(const CBorder& border) const;
    const SClusterCut* cut_by(const CBorder& border, u32 cluster) const;
    const xr_vector<SCrossing>& crossings_by(const CBorder& border, u32 cluster) const;

public:
    void build(const CLevelGraph& graph);
    // A link of the node is another one now.
    void change(u32 vertex_id);
    // Takes in what changed. The main thread's, after the changes and before the next search.
    void refresh();

    u32 cluster_count() const { return u32(m_clusters.size()); }
    u32 cluster_of(u32 vertex_id) const;
    // Whether the node lies in one of the clusters.
    bool lies_in(const xr_vector<bool>& clusters, u32 vertex_id) const
    {
        return m_pieces[vertex_id] != Nowhere && clusters[cluster_of(vertex_id)];
    }

    // No neighbours lead from one to the other, whatever is open.
    bool apart(u32 from, u32 to) const;
    // Finds a way over the nodes that are open - the first one is, whatever the mask says - and the links of these kinds.
    bool find(const CNodeMask& open, u32 from, u32 to, u32 links, SLongWay& way) const;
};
} // namespace LevelGraph

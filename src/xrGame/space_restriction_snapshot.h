// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where a creature may be by the restrictors it minds. It is made once and stays as it is, so any thread asks it. Two
// things are found out for the first who needs them, and whoever needs them meanwhile waits: which nodes of the border lie
// beside accessible ones, and what the border makes of a cluster of the ground (LevelGraph::CBorder).
#pragma once

#include "ai_space.h"
#include "xrAICore/Navigation/ground_cuts.h"
#include "xrAICore/Navigation/level_graph.h"

#include <mutex>
#include <span>
#include "xrEngine/Feel_Touch.h"

// Whether the corners and the middle of a node are inside: all of them, or with `partially` any.
template <typename Region>
bool is_node_inside(const Region& region, const u32 node, const bool partially)
{
    const CLevelGraph& graph = ai().level_graph();
    const float reach = graph.header().cell_size() * .5f - EPS_L;
    const Fvector middle = graph.vertex_position(node);
    for (const float along_x : {reach, -reach})
        for (const float along_z : {reach, -reach})
        {
            const float x = middle.x + along_x, z = middle.z + along_z;
            const Fvector corner{x, graph.vertex_plane_y(node, x, z), z};
            if (region.inside(Fsphere{corner, EPS_L}) == partially)
                return partially;
        }
    return region.inside(Fsphere{middle, EPS_L});
}

// The nodes a region of the level covers.
struct CRegionNodes
{
    LevelGraph::CNodeSet touched; // any part of the node is inside
    LevelGraph::CNodeSet whole;   // all of it is
    LevelGraph::CNodeSet border;  // the edge of the region goes through it

    // Finds out what the node is to the region.
    template <typename Region>
    void take(const Region& region, const u32 node)
    {
        if (touched[node] || !is_node_inside(region, node, true))
            return;
        touched.add(node);
        (is_node_inside(region, node, false) ? whole : border).add(node);
    }
};

// A restrictor, as who reads it sees it. Any thread asks.
class IRestrictor
{
public:
    virtual ~IRestrictor() = default;

    // Whether a ball touches it.
    virtual bool inside(const Fsphere& ball) const = 0;
    virtual Fsphere bounds() const = 0;
    virtual const CRegionNodes& nodes() const = 0;
};

class CRestrictionSnapshot
{
public:
    using Restrictors = std::span<const IRestrictor* const>;

    // Those it may not leave and those it may not enter. They outlive it.
    CRestrictionSnapshot(Restrictors out, Restrictors in);

    bool accessible(const Fsphere& ball) const;
    // The whole node is inside the first ones and nothing of it inside the others.
    bool accessible(u32 node) const
    {
        return (!m_out || m_out.nodes().whole[node]) && !m_in.nodes().touched[node];
    }
    // The accessible place nearest to one that is not, and its node. No node, when none is by the border.
    u32 accessible_nearest(const Fvector& position, Fvector& result) const;
    // The nodes no way may go over.
    const LevelGraph::CBorder& border() const { return m_border; }

private:
    // Several restrictors as one.
    class Region
    {
    public:
        explicit Region(Restrictors restrictors);
        Region(const Region&) = delete;

        explicit operator bool() const { return !m_members.empty(); }
        bool inside(const Fsphere& ball) const;
        const CRegionNodes& nodes() const { return *m_nodes; }

    private:
        struct Member
        {
            Fsphere bounds;
            const IRestrictor* restrictor;
        };

        xr_vector<Member> m_members;
        CRegionNodes m_joined;
        const CRegionNodes* m_nodes{ &m_joined }; // the restrictor's own, when there is one
    };

    const Region m_out;
    const Region m_in;
    const LevelGraph::CBorder m_border;
    // Few are ever asked for the nearest place.
    mutable std::once_flag m_shore_is_known;
    mutable xr_vector<u32> m_shore; // the nodes of the border beside an accessible one

    static LevelGraph::CNodeSet border_of(const Region& out, const Region& in);
    const xr_vector<u32>& shore() const;
};

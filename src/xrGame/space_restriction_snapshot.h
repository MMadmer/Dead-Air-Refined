// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where a creature may be by the restrictors it minds. It is made once, whole, and does not change after that: any thread
// asks it, and nobody waits for anybody.
#pragma once

#include "ai_space.h"
#include "xrAICore/Navigation/level_graph.h"

#include <mutex>
#include <span>

// A restrictor, as who reads it sees it. Any thread asks.
class IRestrictor
{
public:
    virtual ~IRestrictor() = default;

    // Whether a ball touches it.
    virtual bool inside(const Fsphere& ball) const = 0;
    virtual Fsphere bounds() const = 0;
    // The nodes its edge goes through, each once, by their place.
    virtual const xr_vector<u32>& border() const = 0;
};

// Whether the corners and the middle of a node are inside: all of them, or with `partially` any.
template <typename Region>
bool is_node_inside(const Region& region, const u32 node, const bool partially, const float radius = EPS_L)
{
    const CLevelGraph& graph = ai().level_graph();
    const float reach = graph.header().cell_size() * .5f - EPS_L;
    const Fvector middle = graph.vertex_position(node);
    for (const float along_x : {reach, -reach})
        for (const float along_z : {reach, -reach})
        {
            const float x = middle.x + along_x, z = middle.z + along_z;
            const Fvector corner{x, graph.vertex_plane_y(node, x, z), z};
            if (region.inside(Fsphere{corner, radius}) == partially)
                return partially;
        }
    return region.inside(Fsphere{middle, radius});
}

// Each once, by their place on the level.
void sort_border(xr_vector<u32>& nodes);

class CRestrictionSnapshot
{
public:
    using Restrictors = std::span<const IRestrictor* const>;

    // Those it may not leave and those it may not enter. They outlive it.
    CRestrictionSnapshot(Restrictors out, Restrictors in);

    bool accessible(const Fsphere& ball) const;
    // The whole node is inside the first ones and nothing of it inside the others.
    bool accessible(u32 node, float radius) const;
    // The accessible place nearest to one that is not, and its node. No node, when none is by the border.
    u32 accessible_nearest(const Fvector& position, Fvector& result) const;
    // The nodes no way may go over.
    const xr_vector<u32>& border() const { return m_border; }

private:
    // Several restrictors as one.
    class Region
    {
    public:
        explicit Region(Restrictors restrictors);

        explicit operator bool() const { return !m_restrictors.empty(); }
        bool inside(const Fsphere& ball) const;
        const xr_vector<u32>& border() const { return m_border; }
        bool on_border(u32 node) const;

    private:
        const xr_vector<const IRestrictor*> m_restrictors;
        Fsphere m_bounds{};
        xr_vector<u32> m_border;
    };

    const Region m_out;
    const Region m_in;
    xr_vector<u32> m_border;
    // Few are ever asked for the nearest place.
    mutable std::once_flag m_shore_is_known;
    mutable xr_vector<u32> m_shore; // the nodes of the border beside an accessible one

    const xr_vector<u32>& shore() const;
};

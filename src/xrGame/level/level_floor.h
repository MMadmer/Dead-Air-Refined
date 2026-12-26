// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The graph of the level that is up as the floor of a search: what every kind of floor has of it.
#pragma once

#include "base/ai_space.h"

#include "xrAICore/Navigation/level_graph.h"
#include "xrNav/Floor.h"

#include <concepts>

template <std::derived_from<Nav::Floor> Kind>
class CLevelFloor : public Kind
{
public:
    bool holds(const u32 node) const override { return ai().level_graph().valid_vertex_id(node); }

    u32 node_under(const Fvector& place) const override
    {
        const CLevelGraph& graph = ai().level_graph();
        return graph.valid_vertex_position(place) ? graph.vertex_id(place) : Nav::Floor::None;
    }

    Fvector place_of(const u32 node) const override { return ai().level_graph().vertex_position(node); }

    float height(const u32 node, const Fvector& place) const override
    {
        return ai().level_graph().vertex_plane_y(node, place.x, place.z);
    }

    Nav::Floor::Neighbours neighbours(const u32 node) const override
    {
        const CLevelGraph& graph = ai().level_graph();
        const CLevelGraph::CLevelVertex& vertex = *graph.vertex(node);
        Nav::Floor::Neighbours result;
        for (u32 side = 0; side < 4; ++side)
        {
            const u32 there = vertex.link(int(side));
            result[side] = graph.valid_vertex_id(there) ? there : Nav::Floor::None;
        }
        return result;
    }

    float cell() const override { return ai().level_graph().header().cell_size(); }

    // The borders of the restrictors this worker has put up count.
    bool is_open(const u32 node) const override { return ai().level_graph().is_accessible(node); }
};

class CDrivenFloor final : public CLevelFloor<Nav::Floor>
{
};

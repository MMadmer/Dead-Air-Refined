// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "level_roads.h"

#include "ai_space.h"
#include "Level.h"
#include "level_faces.h"

#include "xrAICore/Navigation/level_graph.h"
#include "xrAssets/Lane.h"

#include <memory>

namespace LevelRoads
{
namespace
{
xr_vector<std::unique_ptr<Nav::RoadSpace>> spaces;
xr_vector<u32> wanted;

xr_vector<Nav::RoadNode> nodes_in(const Fbox& box)
{
    const CLevelGraph& graph = ai().level_graph();
    xr_vector<Nav::RoadNode> nodes;
    graph.iterate_vertices(box.vMin, box.vMax, [&](const CLevelGraph::CLevelVertex& vertex) {
        Nav::RoadNode node{.id = graph.vertex_id(&vertex), .place = graph.vertex_position(vertex)};
        pvDecompress(node.normal, vertex.plane());
        for (u32 side = 0; side < 4; ++side)
        {
            const u32 next = vertex.link(int(side));
            node.next[side] = graph.valid_vertex_id(next) ? next : Nav::RoadNode::None;
        }
        nodes.push_back(node);
    });
    return nodes;
}

class TileWork final : public Assets::Work
{
    Nav::RoadSpace& m_space;
    const CDB::MODEL& m_level;
    const u32 m_tile;
    // The graph is the game thread's.
    const xr_vector<Nav::RoadNode> m_nodes;
    Nav::RoadSpace::Rooms m_rooms;

public:
    TileWork(Nav::RoadSpace& space, const CDB::MODEL& level, const u32 tile)
        : m_space(space), m_level(level), m_tile(tile), m_nodes(nodes_in(space.box_of(tile)))
    {
    }

    void load() override
    {
        m_rooms = m_space.make(m_tile, m_nodes, LevelFaces::in(m_level, m_space.box_of(m_tile), LevelFaces::Water::LetsThrough));
    }

    bool finish() override
    {
        m_space.adopt(m_tile, m_rooms);
        return true;
    }
};
} // namespace

const Nav::RoadSpace& of(const Nav::RoadBody& body)
{
    for (const auto& space : spaces)
        if (space->body() == body)
            return *space;
    const CLevelGraph::CHeader& header = ai().level_graph().header();
    return *spaces.emplace_back(
        std::make_unique<Nav::RoadSpace>(header.box(), header.cell_size(), header.vertex_count(), body));
}

void changed(const Fbox2& box)
{
    for (const auto& space : spaces)
        space->changed(box);
}

void update()
{
    for (const auto& space : spaces)
    {
        space->take_wanted(wanted);
        for (const u32 tile : wanted)
            Assets::lane().add(std::make_unique<TileWork>(*space, *Level().ObjectSpace.GetStaticModel(), tile),
                {.priority = Assets::Priority::Announced, .owner = &spaces});
    }
}

void unload()
{
    if (spaces.empty())
        return;
    Assets::lane().drop_of(&spaces);
    {
        // What a loader holds reads the level and its space.
        const Assets::Lane::Pause idle(Assets::lane());
    }
    for (const auto& space : spaces)
        Msg("* Roads of the level: a body %.1f m high, %u tiles, %zu KB", space->body().height, space->known(),
            space->memory() >> 10);
    spaces.clear();
}
} // namespace LevelRoads

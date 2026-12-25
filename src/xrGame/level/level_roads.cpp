// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "level/level_roads.h"

#include "base/ai_space.h"
#include "level/level_tiles.h"

#include "xrAICore/Navigation/level_graph.h"

#include <memory>
#include "level/level_faces.h"
#include "xrNav/RoadSpace.h"
#include "xrNav/Vehicle.h"

namespace LevelRoads
{
namespace
{
// The nodes of a tile are read on the game thread, a few thousand each: digging moves them.
constexpr u32 TilesInFrame = 4;

CLevelTiles<Nav::RoadSpace> spaces(LevelFaces::Water::LetsThrough, TilesInFrame);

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
} // namespace

const Nav::RoadSpace& of(const Nav::RoadBody& body)
{
    return spaces.of([&](const Nav::RoadSpace& space) { return space.body() == body; },
        [&] {
            const CLevelGraph::CHeader& header = ai().level_graph().header();
            return std::make_unique<Nav::RoadSpace>(header.box(), header.cell_size(), header.vertex_count(), body);
        });
}

void changed(const Fbox2& box) { spaces.changed(box); }

void update()
{
    spaces.update([](const Nav::RoadSpace& space, const u32 tile) {
        return [&space, tile, nodes = nodes_in(space.box_of(tile))](const auto& faces) { return space.make(tile, nodes, faces); };
    });
}

void unload()
{
    spaces.unload([](const Nav::RoadSpace& space) {
        Msg("* Roads of the level: a body %.1f m high, %u tiles, %zu KB", space.body().height, space.known(),
            space.memory() >> 10);
    });
}
} // namespace LevelRoads

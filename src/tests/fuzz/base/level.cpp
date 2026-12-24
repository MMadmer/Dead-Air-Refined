// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a level is made of beside its picture: the AI map, the game graph, the ways and the collision.
#include "../fuzz.h"

#include "Common/LevelGameDef.h"
#include "Common/LevelStructure.hpp"
#include "xrAICore/Navigation/PatrolPath/patrol_path_storage.h"
#include "xrAICore/Navigation/game_graph.h"
#include "xrAICore/Navigation/game_level_cross_table.h"
#include "xrAICore/Navigation/level_graph.h"
#include "xrCDB/xr_area.h"
#include "xrServerEntities/gametype_chooser.h"

#include <filesystem>

namespace
{
constexpr u32 row = 4;

// The level's folder, whose "level.*" the loaders open by themselves.
std::string level_folder()
{
    const std::string folder = fuzz::game_folder() + "gamedata\\levels\\place\\";
    static const bool made = [&] {
        std::filesystem::create_directories(Platform::native_path(folder.c_str()));
        FS.get_path("$level$")->_set("place\\");
        return true;
    }();
    return made ? folder : std::string();
}

void put(const char* name, fuzz::Bytes bytes)
{
    const std::string folder = level_folder();
    fuzz::write(folder + name, bytes);
    FS.rescan_path(folder.c_str(), true);
}

template <typename Node>
void ai_map(fuzz::Seeds& seeds, u32 version)
{
    CMemoryWriter file;
    file.w_u32(version);
    file.w_u32(row * row);
    file.w_float(.7f);
    file.w_float(1.f);
    Fbox box;
    box.set(0.f, 0.f, 0.f, (row - 1) * .7f, 1.f, (row - 1) * .7f);
    file.w(&box, sizeof(box));
    const xrGUID guid{};
    file.w(&guid, sizeof(guid));
    const xr_vector<u8> nodes(row * row * sizeof(Node));
    file.w(nodes.data(), nodes.size());
    seeds.add(file);
}
} // namespace

// The map is opened and every node's neighbours are asked for, as a search does.
FUZZ(ai_map)
{
    // The nodes a map claims and lacks are read as empty ones: millions of them take a search its time and tell nothing.
    if (u32 nodes; bytes.size() >= 2 * sizeof(u32) && (std::memcpy(&nodes, bytes.data() + sizeof(u32), sizeof(u32)), nodes > 100000))
        return;
    put("level.ai", bytes);
    const CLevelGraph graph(level_folder().c_str());
    // (The fewer the more nodes there are: a broken map has all in one cell, which a search of a place looks through.)
    const u32 count = std::min(graph.header().vertex_count(), 1 + 200000 / (graph.header().vertex_count() + 1));
    for (u32 node = 0; node < count; ++node)
    {
        const Fvector place = graph.vertex_position(node);
        graph.valid_vertex_position(place);
        graph.vertex_id(place);
        CLevelGraph::const_iterator i, e;
        graph.begin(node, i, e);
        for (; i != e; ++i)
            if (const u32 next = graph.value(node, i); graph.valid_vertex_id(next))
                graph.distance(node, next);
    }
}
SEEDS(ai_map)
{
    ai_map<NodeCompressed13>(seeds, XRAI_CURRENT_VERSION);
    ai_map<NodeCompressed12>(seeds, XRAI_VERSION_BORSHT_BIG);
    ai_map<NodeCompressed11>(seeds, XRAI_VERSION_BORSHT);
    ai_map<NodeCompressed10>(seeds, XRAI_VERSION_CS_COP);
    ai_map<NodeCompressed7>(seeds, XRAI_VERSION_SOC);
}

FUZZ(game_graph)
{
    fuzz::Stream file(bytes);
    const CGameGraph graph(file, [&](u32 level) {
        fuzz::Stream again(bytes);
        return CGameGraph::read_cross_table(again, level);
    });
    for (u32 vertex = 0; vertex < std::min<u32>(graph.header().vertex_count(), 1000); ++vertex)
    {
        CGameGraph::const_iterator i, e;
        graph.begin(vertex, i, e);
        for (; i != e; ++i)
            if (graph.valid_vertex_id(graph.value(vertex, i)))
                graph.distance(GameGraph::_GRAPH_ID(vertex), graph.value(vertex, i));
        CGameGraph::const_spawn_iterator point, last;
        graph.begin_spawn(vertex, point, last);
        for ([[maybe_unused]] volatile float sum = 0.f; point != last; ++point)
            sum = sum + point->level_point().x;
    }
    for (const auto& [id, level] : graph.header().levels())
    {
        fuzz::Stream again(bytes);
        const CGameLevelCrossTable table(CGameGraph::read_cross_table(again, id));
        for (u32 node = 0; node < std::min(table.header().level_vertex_count(), 1000u); ++node)
            table.vertex(node).game_vertex_id();
    }
}
SEEDS(game_graph)
{
    // A vertex on each of two levels, an edge from each to the other, a point of the first; then the levels' tables.
    constexpr u16 count = 2;
    constexpr u32 edges = count * sizeof(GameGraph::CGameVertex), points = edges + count * sizeof(GameGraph::CEdge);
    const xrGUID guid{};
    CMemoryWriter file;
    file.w_u8(XRAI_CURRENT_VERSION);
    file.w_u16(count);
    file.w_u32(count);
    file.w_u32(1);
    file.w(&guid, sizeof(guid));
    file.w_u8(count);
    for (const u8 level : {1, 2})
    {
        file.w_stringZ(level == 1 ? "first" : "second");
        file.w_fvector3({100.f * level, 0.f, 0.f});
        file.w_u8(level);
        file.w_stringZ("a_level");
        file.w(&guid, sizeof(guid));
    }
    for (u32 vertex = 0; vertex < count; ++vertex)
    {
        file.w_fvector3({0.f, 0.f, 0.f});
        file.w_fvector3({100.f * vertex, 0.f, 0.f});
        file.w_u32(vertex + 1);
        file.w_u32(0);
        file.w_u32(edges + vertex * sizeof(GameGraph::CEdge));
        file.w_u32(points);
        file.w_u8(1);
        file.w_u8(vertex ? 0 : 1);
    }
    for (u32 vertex = 0; vertex < count; ++vertex)
    {
        file.w_u16(u16(1 - vertex));
        file.w_float(100.f);
    }
    file.w_fvector3({1.f, 0.f, 1.f});
    file.w_u32(0);
    file.w_float(1.f);
    for (u32 level = 0; level < count; ++level)
    {
        file.w_u32(sizeof(u32) + sizeof(CGameLevelCrossTable::CHeader) + sizeof(CGameLevelCrossTable::CCell));
        file.w_u32(XRAI_CURRENT_VERSION);
        file.w_u32(1);
        file.w_u32(count);
        file.w(&guid, sizeof(guid));
        file.w(&guid, sizeof(guid));
        file.w_u16(u16(level));
        file.w_float(0.f);
    }
    seeds.add(file);
}

FUZZ(ways)
{
    fuzz::Stream file(bytes);
    CPatrolPathStorage ways;
    ways.load_raw(nullptr, nullptr, nullptr, file);
}
static void write_ways(CMemoryWriter& file)
{
    file.open_chunk(WAY_PATROLPATH_CHUNK);
    file.open_chunk(0);
    file.open_chunk(WAYOBJECT_CHUNK_VERSION);
    file.w_u16(WAYOBJECT_VERSION);
    file.close_chunk();
    file.open_chunk(WAYOBJECT_CHUNK_NAME);
    file.w_stringZ("a_way");
    file.close_chunk();
    file.open_chunk(WAYOBJECT_CHUNK_POINTS);
    file.w_u16(2);
    for (int point = 0; point < 2; ++point)
    {
        file.w_fvector3({float(point), 0.f, 0.f});
        file.w_u32(0);
        file.w_stringZ(point ? "second|a=wait" : "first");
    }
    file.close_chunk();
    file.open_chunk(WAYOBJECT_CHUNK_LINKS);
    file.w_u16(1);
    file.w_u16(0);
    file.w_u16(1);
    file.w_float(1.f);
    file.close_chunk();
    file.close_chunk();
    file.close_chunk();
}
SEEDS(ways)
{
    CMemoryWriter file;
    write_ways(file);
    seeds.add(file);
}

// The ways of the game's all.spawn, in the form the storage itself writes.
FUZZ(spawn_ways)
{
    fuzz::Stream file(bytes);
    CPatrolPathStorage ways;
    ways.load(file);
}
SEEDS(spawn_ways)
{
    CMemoryWriter raw, file;
    write_ways(raw);
    fuzz::Stream stream({raw.pointer(), raw.size()});
    CPatrolPathStorage ways;
    ways.load_raw(nullptr, nullptr, nullptr, stream);
    ways.save(file);
    seeds.add(file);
}

FUZZ(collision)
{
    put("level.cform", bytes);
    CObjectSpace space(nullptr);
    space.Load([](Fvector*, u32, CDB::TRI*, u32, void*) {}, [](CDB::TRI*, u32, xr_map<u16, shared_str>&) {});
}
SEEDS(collision)
{
    CMemoryWriter file;
    hdrCFORM header;
    header.version = CFORM_CURRENT_VERSION;
    header.vertcount = 4;
    header.facecount = 2;
    header.aabb.set(0.f, 0.f, 0.f, 1.f, 1.f, 1.f);
    file.w(&header, sizeof(header));
    for (const Fvector vertex : {Fvector{0.f, 0.f, 0.f}, Fvector{1.f, 0.f, 0.f}, Fvector{1.f, 0.f, 1.f}, Fvector{0.f, 1.f, 1.f}})
        file.w_fvector3(vertex);
    for (u32 face = 0; face < 2; ++face)
    {
        CDB::TRI tri{};
        tri.verts[0] = 0;
        tri.verts[1] = 1 + face;
        tri.verts[2] = 2 + face;
        file.w(&tri, sizeof(tri));
    }
    seeds.add(file);
}

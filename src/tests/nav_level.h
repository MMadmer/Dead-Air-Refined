// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A level under the tests of navigation - one of the game or one made here: its level.ai, a search engine and its covers,
// without a game graph, scripts or objects.
#pragma once

#include "check.h"

#include "xrAICore/Navigation/level_graph.h"
#include "xrAICore/Navigation/graph_engine.h"
#include "xrAICore/Navigation/path_query_log.h"
#include "xrGame/base/ai_space.h"
#include "xrGame/creature/cover_manager.h"
#include "xrGame/creature/cover_point.h"
#include "xrGame/creature/doors_manager.h"
#include "xrGame/alife/ef_storage.h"
#include "xrGame/object/moving_objects.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

// Who may write the place of a node.
struct CNodePositionCompressor
{
    static void place(NodePosition& position, u32 xz, u16 y)
    {
        position.xz(xz);
        position.y(y);
    }
};

namespace nav
{
class Hash
{
    u64 m_value{14695981039346656037ull};

public:
    void add(const void* data, size_t size)
    {
        for (const u8 *at = static_cast<const u8*>(data), *end = at + size; at != end; ++at)
            m_value = (m_value ^ *at) * 1099511628211ull;
    }
    void add(u32 value) { add(&value, sizeof(value)); }
    std::string text() const { return std::format("{:016x}", m_value); }
};

using Query = Nav::Query;

struct Distance
{
    const char* name;
    float low, high;
    u32 count;
};
inline constexpr Distance Distances[] = {
    {"10-30", 10.f, 30.f, 400}, {"80-200", 80.f, 200.f, 200}, {"200-600", 200.f, 600.f, 80}, {"1000-2000", 1000.f, 2000.f, 20}};

// The AI space with one level's graph in it.
class Level final : public CAI_Space
{
    CCoverManager* m_covers{};

public:
    const std::string name;

    explicit Level(const char* name_) : name(name_)
    {
        g_ai_space = this;
        FS_Path* data = FS.get_path("$game_data$");
        m_level_graph = xr_new<CLevelGraph>((std::string(data->m_Path) + "levels\\" + name + "\\").c_str());
        CreateGraphEngines(m_level_graph->header().vertex_count());
    }

    // The graph keeps the level's file open.
    void close() { AISpaceBase::Unload(true); }

    CLevelGraph& graph() const { return *m_level_graph; }

    CCoverManager& covers()
    {
        if (!m_covers)
        {
            m_covers = xr_new<CCoverManager>();
            m_covers->compute_static_cover();
        }
        return *m_covers;
    }

    // Pairs of nodes that far from each other, as the crow flies. Fewer on a level too small for them.
    std::vector<Query> queries(const Distance& distance, unsigned seed) const
    {
        std::vector<Query> result;
        tests::Random random{seed};
        for (u32 tries = 0; result.size() < distance.count && tries < distance.count * 60; ++tries)
        {
            const u32 from = random.below(graph().header().vertex_count());
            const float yaw = random(0.f, PI_MUL_2), away = random(distance.low, distance.high);
            const Fvector at = Fvector().mad(graph().vertex_position(from), Fvector().setHP(yaw, 0.f), away);
            if (!graph().valid_vertex_position(at))
                continue;
            if (const u32 to = graph().vertex_id(at); graph().valid_vertex_id(to))
                result.push_back({from, to});
        }
        return result;
    }

    // As a creature's way is searched, a slice after the other.
    struct Cost
    {
        u32 slices{};
        double worst{}, whole{}; // ms
    };
    bool search(const Query& query, xr_vector<u32>& path, Cost* cost = nullptr) const
    {
        const std::unique_ptr<Nav::Search> search = ground().make_search();
        search->begin(query);
        Cost spent;
        Nav::Outcome outcome;
        do
        {
            const tests::Stopwatch watch;
            u32 visits = Nav::g_ground_ways->slice;
            outcome = search->go_on(query.from, visits, path);
            const double took = watch.ms();
            ++spent.slices;
            spent.worst = std::max(spent.worst, took);
            spent.whole += took;
        } while (outcome == Nav::Outcome::More);
        if (cost)
            *cost = spent;
        return outcome == Nav::Outcome::Found;
    }
    // Node by node alone, which gives up a goal that is too far.
    bool search_nodes(const Query& query, xr_vector<u32>& path) const
    {
        const GraphEngineSpace::CBaseParameters parameters;
        return graph_engine().search(graph(), query.from, query.to, &path, parameters);
    }
};

// The queries a log of a game holds (path_query_log.h).
struct QueryLog
{
    std::string level;
    u32 vertex_count{};
    std::vector<PathQueryLog::Query> queries;
    std::map<u32, xr_vector<u32>> closed;

    bool load(const std::string& path)
    {
        std::ifstream file(tests::on_disk(path), std::ios::binary);
        PathQueryLog::Header header{};
        const auto read = [&](void* data, size_t size) { return bool(file.read(static_cast<char*>(data), std::streamsize(size))); };
        if (!read(&header, sizeof(header)) || header.magic != header.Magic || header.version != header.Version || header.queries > PathQueryLog::Capacity)
            return false;
        level = header.level;
        vertex_count = header.vertex_count;
        queries.resize(header.queries);
        if (!read(queries.data(), queries.size() * sizeof(queries[0])))
            return false;
        for (u32 i = 0; i < header.closed_sets; ++i)
        {
            u32 set[2]; // its hash, its size
            if (!read(set, sizeof(set)) || set[1] > vertex_count)
                return false;
            xr_vector<u32>& ids = closed[set[0]];
            ids.resize(set[1]);
            if (!read(ids.data(), ids.size() * sizeof(u32)))
                return false;
        }
        return true;
    }
    // Whether it can be asked again: nothing changed while it was answered, and the log had room for what was closed.
    bool known(const PathQueryLog::Query& query) const { return !query.moved && (!query.closed || closed.contains(query.closed)); }

    // The hash of today's answer, on the engine and the mask of the calling worker.
    u32 ask(const Level& level, const PathQueryLog::Query& query) const
    {
        static const xr_vector<u32> none;
        const xr_vector<u32>& shut = query.closed ? closed.at(query.closed) : none;
        LevelGraph::CNodeMask& open = level.graph().access_mask();
        for (const u32 id : shut)
            open.close(id);
        xr_vector<u32> path;
        const Query asked{query.start, query.goal, query.links};
        const bool found = query.visited_limit ? level.ground().search(asked, query.visited_limit, path) : level.search(asked, path);
        for (const u32 id : shut)
            open.open(id);
        return found ? PathQueryLog::hash_of(path) : 0;
    }
};

// Writes a level.ai of size x size cells: hills, holes, a second floor over a part of it. The last `late` share of its
// nodes stands at the end of the array in no order, as nodes a module adds do.
inline void make_level(const char* name, u32 size, float late, unsigned seed)
{
    struct Place
    {
        u32 x, z, floor;
        float y;
    };
    constexpr float cell = .7f, high = 40.f;
    tests::Random random{seed};
    std::vector<Place> places;
    for (u32 x = 0; x < size; ++x)
        for (u32 z = 0; z < size; ++z)
        {
            if ((x / 9 * 7 + z / 6 * 5) % 11 == 0 || random.below(40) == 0)
                continue;
            const float y = 6.f + 4.f * std::sin(float(x) * .07f) * std::cos(float(z) * .05f);
            places.push_back({x, z, 0, y});
            if (x % 50 > 20 && z % 40 > 22)
                places.push_back({x, z, 1, y + 3.f});
        }
    const size_t added = size_t(float(places.size()) * late);
    for (size_t i = places.size(); i > places.size() - added; --i)
        std::swap(places[i - 1], places[random.below(u32(i))]);
    std::sort(places.begin(), places.end() - added,
        [](const Place& a, const Place& b) { return std::tie(a.x, a.z, a.floor) < std::tie(b.x, b.z, b.floor); });

    std::vector<u32> ids(size_t(size) * size * 2, u32(-1));
    for (u32 id = 0; id < places.size(); ++id)
        ids[(size_t(places[id].x) * size + places[id].z) * 2 + places[id].floor] = id;
    hdrNODES header{};
    header.version = XRAI_CURRENT_VERSION;
    header.count = u32(places.size());
    header.size = cell;
    header.size_y = high;
    header.aabb.set(-20.f, 0.f, 10.f, -20.f + float(size - 1) * cell, high, 10.f + float(size - 1) * cell);
    IWriter* file = FS.w_open("$game_data$", (std::string("levels\\") + name + "\\level.ai").c_str());
    R_ASSERT(file);
    file->w(&header, sizeof(header));
    for (const Place& place : places)
    {
        NodeCompressed node{};
        constexpr int sides[4][2] = {{-1, 0}, {0, 1}, {1, 0}, {0, -1}};
        for (u8 side = 0; side < 4; ++side)
        {
            const int x = int(place.x) + sides[side][0], z = int(place.z) + sides[side][1];
            const bool in = x >= 0 && z >= 0 && x < int(size) && z < int(size);
            node.link(side, in ? ids[(size_t(x) * size + z) * 2 + place.floor] : u32(-1));
        }
        node.high.cover0 = node.low.cover0 = u16(random.below(16));
        node.high.cover1 = node.low.cover1 = u16(random.below(16));
        node.high.cover2 = node.low.cover2 = u16(random.below(16));
        node.high.cover3 = node.low.cover3 = u16(random.below(16));
        node.plane = pvCompress(Fvector().set(random(-.2f, .2f), 1.f, random(-.2f, .2f)).normalize());
        CNodePositionCompressor::place(node.p, place.x * size + place.z, u16(place.y / high * 65535.f));
        file->w(&node, sizeof(node));
    }
    FS.w_close(file);
}

// The level, opened on the first request and kept until another is asked for; null (and the test skipped) without it.
inline Level* open_level(const char* name)
{
    static Level* open;
    static const auto close = [] {
        if (open)
            open->close();
        open = nullptr;
    };
    [[maybe_unused]] static const bool closed_at_end = (tests::at_end(close), true);
    if (open && open->name == name)
    {
        g_ai_space = open;
        return open;
    }
    string_path file;
    if (!FS.exist(file, "$game_data$", (std::string("levels\\") + name + "\\level.ai").c_str()))
        return tests::skip("the game has no such level"), nullptr;
    close();
    return open = xr_new<Level>(name);
}

// Holds a text to a golden of the level, unless the golden was recorded from another level.ai.
inline void golden(const Level& level, const char* what, const std::string& text)
{
    const CLevelGraph& graph = level.graph();
    const u32 count = graph.header().vertex_count();
    const std::string head = std::format("{} {} nodes {:08x}\n", level.name, count, crc32(graph.vertex(u32(0)), count * sizeof(CLevelGraph::CLevelVertex)));
    const std::string name = std::format("nav/{}.{}.txt", level.name, what);
    if (!tests::recording())
    {
        std::ifstream file(tests::golden_folder() + "/" + name, std::ios::binary);
        std::string recorded(head.size(), ' ');
        if (file && (!file.read(recorded.data(), recorded.size()) || recorded != head))
            return tests::skip("the golden is of another level.ai");
    }
    tests::golden(name.c_str(), head + text);
}

// A point of a box. (The recorded answers are to points whose z was drawn first.)
inline Fvector somewhere(tests::Random& random, const Fvector& low, const Fvector& high)
{
    const float z = random(low.z, high.z), y = random(low.y, high.y);
    return {random(low.x, high.x), y, z};
}

// The nodes that touch a sphere, in the order the level graph gives them: what a restrictor's border is made from.
template <typename F>
void for_nodes_of(const CLevelGraph& graph, const Fsphere& sphere, F&& found)
{
    const float offset = graph.header().cell_size() * .5f - EPS_L;
    const auto touches = [&](u32 id) {
        const Fvector at = graph.vertex_position(id);
        const auto corner = [&](float x, float z) {
            return sphere.P.distance_to_sqr(Fvector{x, graph.vertex_plane_y(id, x, z), z}) <= _sqr(sphere.R + EPS_L);
        };
        return corner(at.x + offset, at.z + offset) || corner(at.x + offset, at.z - offset) || corner(at.x - offset, at.z + offset) ||
            corner(at.x - offset, at.z - offset) || sphere.P.distance_to_sqr(at) <= _sqr(sphere.R + EPS_L);
    };
    const Fvector reach = {sphere.R, 0.f, sphere.R};
    graph.iterate_vertices(Fvector().sub(sphere.P, reach), Fvector().add(sphere.P, reach), [&](const CLevelGraph::CLevelVertex& vertex) {
        if (const u32 id = graph.vertex_id(&vertex); touches(id))
            found(id);
    });
}

// An evaluator that keeps the first of equal covers, as those of the game do: the order of the candidates decides.
class FirstBest
{
    const CLevelGraph& m_graph;
    const int m_kind;
    const CCoverPoint* m_best{};
    float m_value{};
    Fvector m_from{};

public:
    FirstBest(const CLevelGraph& graph, int kind) : m_graph(graph), m_kind(kind) {}
    bool inertia(const Fvector&, float) const { return false; }
    const CCoverPoint* selected() const { return m_best; }
    void initialize(const Fvector& position)
    {
        m_from = position;
        m_best = nullptr;
        m_value = flt_max;
    }
    bool accessible(const Fvector&) const { return true; }
    void evaluate(const CCoverPoint* point, float weight)
    {
        const u32 id = point->level_vertex_id();
        // Coarse values: many covers are equal.
        const float value = m_kind == 0 ? _min(m_graph.vertex_high_cover(id), m_graph.vertex_low_cover(id)) :
            m_kind == 1                 ? std::floor(m_from.distance_to(point->position()) * .5f) :
                                          float(m_graph.vertex(id)->high_cover(0));
        if (value / weight >= m_value)
            return;
        m_value = value / weight;
        m_best = point;
    }
    void finalize() {}
};
} // namespace nav

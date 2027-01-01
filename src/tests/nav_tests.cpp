// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Navigation over levels of the game (--game): lookups of nodes, searches, detail paths and covers against answers
// recorded from the engine of the release 1.6.8. A golden holds for the very level.ai it was recorded from. And over levels
// made here: what the game's own have none of.
#include "xrGame/StdAfx.h"

#include "check.h"
#include "nav_level.h"

#include "xrGame/creature/detail_path_builder.h"
#include "xrGame/creature/detail_path_manager.h"

#include <array>
#include <atomic>
#include <format>
#include <memory>
#include <thread>

namespace
{
constexpr const char* Levels[] = {"l01_escape", "zaton", "l03u_agr_underground"};

// Runs a check over every level the game has, and holds the text it makes to the level's golden.
template <typename F>
void over_levels(const char* golden, F&& make)
{
    if (!tests::mount_game())
        return;
    for (const char* name : Levels)
    {
        nav::Level* level = nav::open_level(name);
        if (!level)
            return;
        nav::golden(*level, golden, make(*level));
    }
}
} // namespace

TEST(nav, lookups_answer_as_recorded)
{
    over_levels("lookups", [](nav::Level& level) {
        const CLevelGraph& graph = level.graph();
        const u32 count = graph.header().vertex_count();
        const Fbox& box = graph.header().box();
        tests::Random random{7};
        std::string text;
        for (int part = 0; part < 20; ++part)
        {
            nav::Hash nearest, known, exact;
            for (int i = 0; i < 500; ++i)
            {
                const u32 near_to = random.below(count);
                Fvector at = graph.vertex_position(near_to);
                // Near a node, off the graph's edge, over and under the floors, and anywhere in the level's box.
                const float spread = part < 10 ? 0.6f : part < 15 ? 4.f : part < 18 ? 40.f : 0.f;
                if (spread)
                {
                    Fvector aside = nav::somewhere(random, {-spread, -spread, -spread}, {spread, spread, spread});
                    aside.y *= .3f;
                    at.add(aside);
                }
                else
                    at = nav::somewhere(random, {box.vMin.x - 30.f, box.vMin.y, box.vMin.z - 30.f}, {box.vMax.x + 30.f, box.vMax.y, box.vMax.z + 30.f});
                nearest.add(graph.vertex(u32(-1), at));
                known.add(graph.vertex(near_to, at));
                exact.add(graph.valid_vertex_position(at) ? graph.vertex_id(at) : u32(-2));
            }
            text += std::format("{:2} nearest {} known {} exact {}\n", part, nearest.text(), known.text(), exact.text());
        }
        return text;
    });
}

TEST(nav, the_nodes_of_a_shape_come_as_recorded)
{
    over_levels("shapes", [](nav::Level& level) {
        const CLevelGraph& graph = level.graph();
        tests::Random random{11};
        std::string text;
        for (int part = 0; part < 12; ++part)
        {
            nav::Hash hash;
            u32 found = 0;
            for (int i = 0; i < 40; ++i)
            {
                Fsphere sphere;
                sphere.P = graph.vertex_position(random.below(graph.header().vertex_count()));
                sphere.P.add(nav::somewhere(random, {-3.f, -1.f, -3.f}, {3.f, 2.f, 3.f}));
                sphere.R = random(.3f, part < 6 ? 8.f : 60.f);
                nav::for_nodes_of(graph, sphere, [&](u32 id) {
                    hash.add(id);
                    ++found;
                });
                hash.add(u32(-1));
            }
            text += std::format("{:2} nodes {} {}\n", part, found, hash.text());
        }
        return text;
    });
}

TEST(nav, paths_are_as_recorded)
{
    over_levels("paths", [](nav::Level& level) {
        std::string text;
        for (const nav::Distance& distance : nav::Distances)
        {
            const std::vector<nav::Query> queries = level.queries(distance, 21);
            for (size_t first = 0; first < queries.size(); first += 20)
            {
                nav::Hash hash;
                u32 found = 0, nodes = 0, visited = 0;
                xr_vector<u32> path;
                for (size_t i = first; i < std::min(first + 20, queries.size()); ++i)
                {
                    const bool ok = level.search_nodes(queries[i], path);
                    visited += ai().graph_engine().algorithm().data_storage().get_visited_node_count();
                    found += ok;
                    hash.add(ok);
                    if (!ok)
                        continue;
                    nodes += u32(path.size());
                    hash.add(path.data(), path.size() * sizeof(u32));
                }
                text += std::format("{} #{:02} found {} nodes {} visited {} {}\n", distance.name, first / 20, found, nodes, visited, hash.text());
            }
        }
        return text;
    });
}

TEST(nav, floods_and_nearest_nodes_are_as_recorded)
{
    over_levels("floods", [](nav::Level& level) {
        const CLevelGraph& graph = level.graph();
        tests::Random random{29};
        std::string text;
        xr_vector<u32> nodes;
        for (int part = 0; part < 8; ++part)
        {
            nav::Hash flood, nearest;
            size_t found = 0;
            for (int i = 0; i < 25; ++i)
            {
                const u32 from = random.below(graph.header().vertex_count());
                nodes.clear();
                ai().graph_engine().search(graph, from, from, &nodes, GraphEngineSpace::CFlooder(random(2.f, 40.f), u32(-1), 65000));
                found += nodes.size();
                flood.add(nodes.data(), nodes.size() * sizeof(u32));
                nodes.clear();
                const float z = random(-30.f, 30.f), x = random(-30.f, 30.f);
                const Fvector target = Fvector().add(graph.vertex_position(from), {x, 0.f, z});
                ai().graph_engine().search(graph, from, from, &nodes, GraphEngineSpace::CNearestVertexParameters(target, random(5.f, 40.f)));
                nearest.add(nodes.empty() ? u32(-1) : nodes.front());
            }
            text += std::format("{:2} flood {} {} nearest {}\n", part, found, flood.text(), nearest.text());
        }
        return text;
    });
}

namespace
{
class DetailPath final : public CDetailPathManager
{
public:
    DetailPath() : CDetailPathManager(nullptr) { reinit(); }

    void set_start_position(const Fvector& position) { m_start_position = position; }
    void set_start_direction(const Fvector& direction) { m_start_direction = direction; }
    void build_path(const xr_vector<u32>& corridor)
    {
        CDetailPathBuilder builder;
        builder.wish() = wish();
        builder.build(nullptr, corridor);
        adopt(builder.shape(), false, true);
    }
};

enum : u32
{
    Stand = 1,
    Walk = 2,
    Run = 4,
    Back = 8,
};

std::string detail_paths(nav::Level& level, u32 velocities, u32 desirable, bool turn_at_the_end)
{
    const CLevelGraph& graph = level.graph();
    std::string text;
    for (const int which : {0, 1})
    {
        const std::vector<nav::Query> queries = level.queries(nav::Distances[which], 33);
        tests::Random random{5};
        for (size_t first = 0; first < queries.size(); first += 20)
        {
            nav::Hash hash;
            size_t built = 0, points = 0;
            for (size_t i = first; i < std::min(first + 20, queries.size()); ++i)
            {
                xr_vector<u32> path;
                const float yaw = random(0.f, PI_MUL_2), end_yaw = random(0.f, PI_MUL_2);
                const Fvector shift = {random(-.3f, .3f), 0.f, random(-.3f, .3f)};
                if (!level.search_nodes(queries[i], path))
                    continue;
                DetailPath detail;
                detail.add_velocity(Stand, {0.f, PI_MUL_2});
                detail.add_velocity(Walk, {1.8f, PI_MUL_2 * .5f});
                detail.add_velocity(Run, {4.6f, PI_MUL_2 * .6f});
                detail.add_velocity(Back, {-1.6f, PI_MUL_2 * .5f});
                detail.set_velocity_mask(velocities);
                detail.set_desirable_mask(desirable);
                detail.set_try_min_time(i % 2);
                detail.set_path_type(DetailPathManager::eDetailPathTypeSmooth);
                detail.set_start_position(Fvector().add(graph.vertex_position(path.front()), shift));
                detail.set_start_direction(Fvector().setHP(yaw, 0.f));
                detail.set_dest_position(Fvector().sub(graph.vertex_position(path.back()), shift));
                detail.set_use_dest_orientation(turn_at_the_end);
                detail.set_dest_direction(Fvector().setHP(end_yaw, 0.f));
                detail.set_state_patrol_path(i % 3 == 0);
                detail.build_path(path);
                hash.add(detail.failed());
                built += !detail.failed();
                points += detail.path().size();
                for (const DetailPathManager::STravelPathPoint& point : detail.path())
                {
                    hash.add(&point.position, sizeof(point.position));
                    hash.add(point.vertex_id);
                    hash.add(point.velocity);
                }
            }
            text += std::format("{} #{:02} built {} points {} ~{}\n", nav::Distances[which].name, first / 20, built, points, hash.text());
        }
    }
    return text;
}
} // namespace

TEST(nav, detail_paths_forward_are_as_recorded)
{
    over_levels("detail_forward", [](nav::Level& level) { return detail_paths(level, Stand | Walk | Run, Run | Stand, false); });
}

TEST(nav, detail_paths_with_a_turn_are_as_recorded)
{
    over_levels("detail_turn", [](nav::Level& level) { return detail_paths(level, Stand | Walk | Run, Walk | Stand, true); });
}

TEST(nav, detail_paths_that_may_back_are_as_recorded)
{
    over_levels("detail_back", [](nav::Level& level) {
        return detail_paths(level, Stand | Walk | Back, Walk | Stand, true) + detail_paths(level, Back, Back, true);
    });
}

// Of the ways a creature may take the quickest is chosen, whatever order its velocities stand in: an end met walking
// backwards says nothing of the ends tried after it.
TEST(nav, the_order_of_velocities_changes_no_detail_path)
{
    using DetailPathManager::STravelPathPoint;
    tests::start_file_system();
    nav::make_level("velocities", 160, 0.f, 3);
    nav::Level* level = nav::open_level("velocities");
    if (!level)
        return;
    const CLevelGraph& graph = level->graph();
    tests::Random random{13};
    u32 built = 0, wrong = 0;
    for (const nav::Query& query : level->queries({"5-40", 5.f, 40.f, 400}, 8))
    {
        xr_vector<u32> path;
        const Fvector direction = Fvector().setHP(random(0.f, PI_MUL_2), 0.f), end = Fvector().setHP(random(0.f, PI_MUL_2), 0.f);
        if (!level->search(query, path))
            continue;
        const auto build = [&](u32 stand, u32 walk, u32 back) {
            DetailPath detail;
            detail.add_velocity(stand, {0.f, PI_MUL_2});
            detail.add_velocity(walk, {1.8f, PI_MUL_2 * .5f});
            detail.add_velocity(back, {-1.6f, PI_MUL_2 * .4f});
            detail.set_velocity_mask(stand | walk | back);
            detail.set_desirable_mask(stand | walk | back);
            detail.set_try_min_time(true);
            detail.set_path_type(DetailPathManager::eDetailPathTypeSmooth);
            detail.set_start_position(graph.vertex_position(path.front()));
            detail.set_start_direction(direction);
            detail.set_dest_position(graph.vertex_position(path.back()));
            detail.set_use_dest_orientation(true);
            detail.set_dest_direction(end);
            detail.build_path(path);
            return detail.failed() ? xr_vector<STravelPathPoint>() : detail.path();
        };
        const xr_vector<STravelPathPoint> one = build(1, 2, 4), other = build(4, 2, 1);
        built += !one.empty();
        wrong += !std::ranges::equal(one, other, [](const STravelPathPoint& a, const STravelPathPoint& b) {
            return a.vertex_id == b.vertex_id && a.position.similar(b.position);
        });
    }
    CHECK(built > 100 && !wrong, "%u built, %u differ", built, wrong);
}

TEST(nav, covers_are_as_recorded)
{
    over_levels("covers", [](nav::Level& level) {
        const CLevelGraph& graph = level.graph();
        CCoverManager& covers = level.covers();
        nav::Hash all;
        for (const CCoverTree::Cover& cover : covers.covers().all())
            all.add(cover.point->level_vertex_id());
        std::string text = std::format("points {} {}\n", covers.covers().all().size(), all.text());
        tests::Random random{17};
        for (int part = 0; part < 12; ++part)
        {
            nav::Hash order, best;
            size_t found = 0;
            for (int i = 0; i < 100; ++i)
            {
                Fvector at = graph.vertex_position(random.below(graph.header().vertex_count()));
                at.add(nav::somewhere(random, {-1.f, 0.f, -1.f}, {1.f, 1.f, 1.f}));
                const float radius = random(2.f, part < 6 ? 12.f : 50.f);
                covers.covers().nearest(at, radius, [&](const CCoverTree::Cover& cover) {
                    order.add(cover.point->level_vertex_id());
                    ++found;
                });
                order.add(u32(-1));
                nav::FirstBest evaluator(graph, i % 3);
                const CCoverPoint* chosen = covers.best_cover(at, radius, evaluator);
                best.add(chosen ? chosen->level_vertex_id() : u32(-1));
            }
            text += std::format("{:2} near {} {} best {}\n", part, found, order.text(), best.text());
        }
        return text;
    });
}

// The order covers are met in chooses among equal ones, so it is the quadtree's own, whatever was taken out and put in.
TEST(nav, covers_stand_in_the_order_of_a_quadtree)
{
    tests::Random random{23};
    Fbox box;
    box.set(-70.f, 0.f, 15.f, 90.f, 20.f, 121.f);
    CCoverTree tree;
    tree.reset(box, .35f);
    CQuadTree<CCoverPoint> quadtree(box, .35f);
    std::vector<std::unique_ptr<CCoverPoint>> points;
    xr_vector<CCoverPoint*> held;
    const auto add = [&](u32 count) {
        xr_vector<CCoverPoint*> added;
        for (u32 i = 0; i < count; ++i)
        {
            // On a grid, so that floors share a leaf; a cover out of the box now and then.
            const Fvector at = {box.vMin.x + .7f * float(random.below(230)), random(0.f, 20.f), box.vMin.z + .7f * float(random.below(155))};
            points.push_back(std::make_unique<CCoverPoint>(at, u32(points.size())));
            added.push_back(points.back().get());
            held.push_back(added.back());
            quadtree.insert(added.back());
        }
        return added;
    };
    tree.change({}, add(6000));
    // Many and few of them, more and fewer than there were.
    constexpr std::pair<u32, u32> changes[]{{700, 500}, {0, 1}, {1, 0}, {1, 1}, {0, 0}, {3, 40}, {40, 3}};
    u32 wrong = 0, found = 0;
    for (u32 round = 0; round < 15; ++round)
    {
        xr_vector<CCoverPoint*> expected;
        quadtree.all(expected);
        CHECK(std::ranges::equal(expected, tree.all(), {}, {}, &CCoverTree::Cover::point));
        for (int i = 0; i < 400; ++i)
        {
            const Fvector at = {random(box.vMin.x - 20.f, box.vMax.x + 20.f), 0.f, random(box.vMin.z - 20.f, box.vMax.z + 20.f)};
            const float radius = random(.2f, i % 4 ? 15.f : 90.f);
            quadtree.nearest(at, radius, expected);
            xr_vector<CCoverPoint*> met;
            tree.nearest(at, radius, [&](const CCoverTree::Cover& cover) { met.push_back(cover.point); });
            wrong += met != expected;
            found += u32(met.size());
        }
        const auto [taken, put] = changes[round % std::size(changes)];
        xr_vector<CCoverPoint*> removed;
        for (u32 i = 0; i < taken; ++i)
        {
            const u32 index = random.below(u32(held.size()));
            quadtree.remove(held[index]);
            removed.push_back(held[index]);
            held.erase(held.begin() + index);
        }
        tree.change(removed, add(put));
    }
    CHECK(!wrong && found > 10000, "%u wrong, %u found", wrong, found);
    const CCoverPoint& some = *held[held.size() / 2];
    CHECK(tree.cover_of_vertex(some.position(), some.level_vertex_id()) == &some);
    CHECK(!tree.cover_of_vertex(some.position(), u32(points.size())));
}

TEST(nav, covers_are_chosen_on_many_threads_at_once)
{
    tests::start_file_system();
    nav::make_level("covers", 120, 0.f, 31);
    nav::Level* level = nav::open_level("covers");
    if (!level)
        return;
    const CLevelGraph& graph = level->graph();
    const CCoverManager& covers = level->covers();
    CHECK(covers.covers().all().size() > 200, "%zu", covers.covers().all().size());
    const auto choose = [&](std::vector<const CCoverPoint*>& chosen) {
        tests::Random random{41};
        for (int i = 0; i < 1500; ++i)
        {
            nav::FirstBest evaluator(graph, i % 3);
            chosen.push_back(covers.best_cover(graph.vertex_position(random.below(graph.header().vertex_count())), random(3.f, 30.f), evaluator));
        }
    };
    std::vector<const CCoverPoint*> alone, together[6];
    choose(alone);
    {
        std::vector<std::jthread> threads;
        for (auto& chosen : together)
            threads.emplace_back([&] { choose(chosen); });
    }
    for (const auto& chosen : together)
        CHECK(chosen == alone);

    // The height a cover may stand at is the query's: with the usual 3 m the other floor is no choice, with 4 m it is.
    u32 low = 0, high = 0;
    for (u32 id = 0; id < graph.header().vertex_count(); id += 7)
    {
        const Fvector at = graph.vertex_position(id);
        const auto floors_off = [&](float height) {
            nav::FirstBest evaluator(graph, 0);
            u32 off = 0;
            struct Any
            {
                const Fvector& at;
                u32& off;
                bool operator()(const CCoverPoint* point) const { return off += _abs(point->position().y - at.y) > 3.f, true; }
                float weight(const CCoverPoint*) const { return 1.f; }
                void finalize(const CCoverPoint*) const {}
            };
            covers.best_cover(at, 12.f, evaluator, Any{at, off}, height);
            return off;
        };
        low += floors_off(3.f);
        high += floors_off(4.f);
    }
    CHECK(!low && high > 0, "%u %u", low, high);
}

namespace
{
// A map of four nodes of zeros, every link of which leads to the first, cut in the middle of the third.
template <typename Node>
void read_cut_map(const xrAI_Versions version)
{
    std::vector<u8> file(2 * sizeof(Node) + sizeof(Node) / 2);
    IReader stream(file.data(), file.size());
    LevelGraph::CLevelGraphManager nodes(&stream, 4, version);
    for (int node = 0; node < 4; ++node)
        for (int side = 0; side < 4; ++side)
        {
            const u32 link = nodes.begin()[node].link(side);
            CHECK(link == (node < 2 ? 0 : NodeCompressed::LINK_MASK), "version %d: node %d leads to %u", version, node, link);
        }
}
} // namespace

TEST(nav, the_nodes_a_cut_map_lacks_lead_nowhere)
{
    read_cut_map<NodeCompressed7>(XRAI_VERSION_SOC);
    read_cut_map<NodeCompressed10>(XRAI_VERSION_CS_COP);
    read_cut_map<NodeCompressed12>(XRAI_VERSION_BORSHT_BIG);
    read_cut_map<NodeCompressed>(XRAI_CURRENT_VERSION);
}

// Ground that is dug moves, opens and closes nodes in place. The covers around the changed nodes are made anew, and the level
// has the covers it would have if all of them were; one that stands as it stood keeps its point, which somebody may hold.
TEST(nav, covers_follow_ground_that_is_dug)
{
    tests::start_file_system();
    nav::make_level("dug", 100, 0.f, 17);
    if (IWriter* terrain = FS.w_open("$game_data$", "levels\\dug\\level.voxels"))
        FS.w_close(terrain);
    nav::Level* level = nav::open_level("dug");
    if (!level)
        return;
    CLevelGraph& graph = level->graph();
    CCoverManager& covers = level->covers();
    CHECK(graph.has_spares());

    using Place = std::pair<u32, float>; // the node, its height
    const auto all = [](const CCoverManager& manager) {
        std::map<Place, const CCoverPoint*> result;
        for (const CCoverTree::Cover& cover : manager.covers().all())
            result.emplace(Place{cover.point->level_vertex_id(), cover.position.y}, cover.point);
        return result;
    };
    constexpr int sides[4][2] = {{-1, 0}, {0, 1}, {1, 0}, {0, -1}};
    tests::Random random{23};
    u32 other = 0, moved = 0, fresh = 0, gone = 0;
    for (int round = 0; round < 40; ++round)
    {
        const auto before = all(covers);
        xr_vector<u32> changed, around;
        const int from_x = int(random.below(96)), from_z = int(random.below(96)), size = 1 + int(random.below(8));
        for (int x = from_x; x < from_x + size; ++x)
            for (int z = from_z; z < from_z + size; ++z)
                for (const u32 id : graph.cell_vertices(x, z))
                    changed.push_back(id);
        for (const u32 id : changed)
        {
            int x, z;
            graph.unpack_xz(graph.vertex(id), x, z);
            const bool closed = !random.below(3);
            for (u32 side = 0; side < 4; ++side)
            {
                const u32 back = (side + 2) & 3, to = graph.vertex(id)->link(side);
                if (graph.valid_vertex_id(to))
                {
                    if (closed || !random.below(4))
                    {
                        graph.set_vertex_link(id, side, u32(-1));
                        graph.set_vertex_link(to, back, u32(-1));
                    }
                }
                else if (!closed)
                    for (const u32 next : graph.cell_vertices(x + sides[side][0], z + sides[side][1]))
                        if (!graph.valid_vertex_id(graph.vertex(next)->link(back)))
                        {
                            graph.set_vertex_link(id, side, next);
                            graph.set_vertex_link(next, back, id);
                            break;
                        }
            }
            u8 high[4], low[4];
            for (u32 side = 0; side < 4; ++side)
                high[side] = u8(random.below(16)), low[side] = u8(random.below(16));
            graph.set_vertex_cover(id, high, low);
            if (random.below(2))
                graph.set_vertex_ground(id, graph.vertex_position(id).y + random(-1.f, 1.f), {0.f, 1.f, 0.f});
            for (int near_x = x - 2; near_x <= x + 2; ++near_x)
                for (int near_z = z - 2; near_z <= z + 2; ++near_z)
                    for (const u32 near_id : graph.cell_vertices(near_x, near_z))
                        around.push_back(near_id);
        }
        std::ranges::sort(around);
        around.erase(std::ranges::unique(around).begin(), around.end());
        covers.update(around);

        CCoverManager anew;
        anew.compute_static_cover();
        const auto after = all(covers), expected = all(anew);
        other += !std::ranges::equal(after, expected, {}, &std::pair<const Place, const CCoverPoint*>::first, &std::pair<const Place, const CCoverPoint*>::first);
        for (const auto& [place, point] : after)
        {
            const auto it = before.find(place);
            fresh += it == before.end();
            moved += it != before.end() && it->second != point;
        }
        for (const auto& [place, point] : before)
            gone += !after.contains(place);
    }
    CHECK(!other && !moved, "%u of 40 changes gave other covers, %u points were made anew for nothing", other, moved);
    CHECK(fresh > 50 && gone > 50, "%u %u", fresh, gone);
}

// The ids of the nodes are in no order of their cells: whoever asks by a place gets what a look at every node gives.
TEST(nav, a_level_a_module_added_nodes_to_is_searched_as_any_other)
{
    tests::start_file_system();
    for (const float late : {0.f, .2f, 1.f})
    {
        const std::string name = std::format("made_{}", int(late * 100.f));
        nav::make_level(name.c_str(), 140, late, 5);
        nav::Level* level = nav::open_level(name.c_str());
        if (!level)
            return;
        const CLevelGraph& graph = level->graph();
        const u32 count = graph.header().vertex_count();
        const Fbox& box = graph.header().box();
        const float cell = graph.header().cell_size();
        const auto cell_of = [&](u32 id) {
            int x, z;
            graph.unpack_xz(graph.vertex(id), x, z);
            return std::pair(x, z);
        };
        tests::Random random{9};
        u32 found = 0, wrong = 0;
        for (int i = 0; i < 1500; ++i)
        {
            const float out = i % 3 ? 0.f : 12.f;
            const Fvector at = {random(box.vMin.x - out, box.vMax.x + out), random(0.f, 14.f), random(box.vMin.z - out, box.vMax.z + out)};
            const std::pair own{iFloor((at.x - box.vMin.x) / cell + .5f), iFloor((at.z - box.vMin.z) / cell + .5f)};
            const u32 window = i % 2 ? random.below(12) : u32(-1);
            u32 nearest = u32(-1), under = u32(-1);
            float nearest_sqr = flt_max, under_y = 0.f;
            std::vector<u32> here;
            for (u32 id = 0; id < count; ++id)
            {
                const auto [x, z] = cell_of(id);
                if (window == u32(-1) || (std::abs(x - own.first) <= int(window) && std::abs(z - own.second) <= int(window)))
                    if (const float distance = graph.distance(id, at); distance < nearest_sqr)
                        nearest_sqr = distance, nearest = id;
                if (std::pair(x, z) != own)
                    continue;
                here.push_back(id);
                const float y = graph.vertex_plane_y(id, at.x, at.z);
                const bool below = y <= at.y, best_below = under_y <= at.y;
                if (under == u32(-1) || (below != best_below ? below : std::fabs(y - at.y) < std::fabs(under_y - at.y)))
                    under = id, under_y = y;
            }
            float distance_sqr;
            std::vector<u32> listed;
            for (const u32 id : graph.cell_vertices(at))
                listed.push_back(id);
            found += nearest != u32(-1);
            wrong += graph.nearest_vertex(at, window, distance_sqr) != nearest;
            wrong += nearest != u32(-1) && distance_sqr != nearest_sqr;
            wrong += listed != here;
            wrong += graph.valid_vertex_position(at) && graph.vertex_id(at) != under;
        }
        CHECK(found > 1000, "%u", found);
        CHECK(!wrong, "%s: %u answers differ", name.c_str(), wrong);

        for (int i = 0; i < 60; ++i)
        {
            const Fvector low = {random(box.vMin.x - 5.f, box.vMax.x), 0.f, random(box.vMin.z - 5.f, box.vMax.z)};
            const Fvector high = Fvector().add(low, Fvector().set(random(0.f, 30.f), 0.f, random(0.f, 30.f)));
            std::vector<u32> listed, inside;
            graph.iterate_vertices(low, high, [&](const CLevelGraph::CLevelVertex& vertex) {
                const Fvector p = graph.vertex_position(vertex);
                if (p.x >= low.x && p.x <= high.x && p.z >= low.z && p.z <= high.z)
                    listed.push_back(graph.vertex_id(&vertex));
            });
            for (u32 id = 0; id < count; ++id)
            {
                const Fvector p = graph.vertex_position(id);
                if (p.x >= low.x && p.x <= high.x && p.z >= low.z && p.z <= high.z)
                    inside.push_back(id);
            }
            std::ranges::stable_sort(inside, {}, cell_of);
            CHECK(listed == inside, "%s: box %d: %zu nodes, not %zu", name.c_str(), i, listed.size(), inside.size());
        }
    }
}

// The second floors of a made level are islands: nothing but a link leads to them.
TEST(nav, a_path_goes_by_the_links_its_search_names)
{
    using LevelGraph::ELink, LevelGraph::link_mask;
    tests::start_file_system();
    nav::make_level("linked", 100, .1f, 12);
    nav::Level* level = nav::open_level("linked");
    if (!level)
        return;
    CLevelGraph& graph = level->graph();
    const auto floor = [&](int x, int z, u32 storey) {
        u32 found = u32(-1);
        for (const u32 id : graph.cell_vertices(x, z))
            if (storey-- == 0)
                found = id;
        return found;
    };
    const auto find = [&](u32 from, u32 to, u32 mask, xr_vector<u32>& path) {
        path.clear();
        return level->search({from, to, mask}, path);
    };
    // A cell with a node on both floors that lead somewhere, and one far from it.
    u32 foot = u32(-1), top = u32(-1), away = u32(-1), aloft = u32(-1);
    for (int x = 22; x < 48; ++x)
        for (int z = 24; z < 38; ++z)
            if (const u32 low = floor(x, z, 0), high = floor(x, z, 1); high != u32(-1))
            {
                const bool upper = graph.vertex_position(high).y > graph.vertex_position(low).y;
                const u32 a = upper ? low : high, b = upper ? high : low;
                xr_vector<u32> path;
                for (int far_x = 60; far_x < 90 && foot == u32(-1); ++far_x)
                    if (const u32 other = floor(far_x, 5, 0); other != u32(-1) && find(other, a, 0, path) && path.size() > 20)
                        foot = a, top = b, away = other;
                if (top != u32(-1) && b != top && find(top, b, 0, path) && path.size() > 3)
                    aloft = b;
            }
    CHECK(aloft != u32(-1));
    if (aloft == u32(-1))
        return;

    xr_vector<u32> plain, path;
    CHECK(level->search({away, foot}, plain));
    CHECK(!find(away, aloft, ~0u, path));
    graph.set_links({{foot, top, 4.f, ELink::Ladder}, {foot, top, 2.f, ELink::Climb}, {foot, graph.header().vertex_count(), 1.f, ELink::Ladder}});
    CHECK(!level->search({away, aloft}, path));
    CHECK(!find(away, aloft, 0, path));
    CHECK(!find(away, aloft, link_mask(ELink::Door) | link_mask(ELink::Jump), path));
    CHECK(!find(aloft, away, ~0u, path), "a link leads one way");

    CHECK(find(away, aloft, link_mask(ELink::Ladder), path));
    CHECK(path.size() > 2 && path.front() == away && path.back() == aloft);
    u32 taken = 0;
    for (size_t i = 1; i < path.size(); ++i)
    {
        bool step = false;
        for (int side = 0; side < 4; ++side)
            step |= graph.vertex(path[i - 1])->link(side) == path[i];
        if (step)
            continue;
        ++taken;
        const LevelGraph::SLink* link = graph.links().between(path[i - 1], path[i], link_mask(ELink::Ladder));
        CHECK(link && link->kind == ELink::Ladder && path[i - 1] == foot && path[i] == top);
    }
    CHECK(taken == 1, "%u", taken);
    // The ground ends where the link begins; past it the way goes on to its last node.
    const u32 first = graph.stretch_end(path, 0, link_mask(ELink::Ladder));
    CHECK(path[first] == foot && path[first + 1] == top);
    CHECK(graph.stretch_end(path, first + 1, link_mask(ELink::Ladder)) == path.size() - 1);
    CHECK(graph.stretch_end(plain, 0, ~0u) == plain.size() - 1);
    const LevelGraph::SLink* cheapest = graph.links().between(foot, top, ~0u);
    CHECK(cheapest && cheapest->kind == ELink::Climb);

    // Links nobody asks for, or that lead elsewhere, change no path.
    CHECK(level->search({away, foot}, path) && path == plain);
    CHECK(find(away, foot, 0, path) && path == plain);
    graph.set_links({});
    CHECK(graph.links().empty() && !find(away, aloft, ~0u, path));
}

// A level cut into rooms by walls with a gap at one end, so that a way through many of them is longer than a search by
// nodes sees. Whether there is a way is what a look at every node says, and a way that search does find stays as it was.
TEST(nav, a_long_way_is_found_when_there_is_one)
{
    tests::start_file_system();
    nav::make_level("rooms", 440, .1f, 41);
    if (IWriter* terrain = FS.w_open("$game_data$", "levels\\rooms\\level.voxels"))
        FS.w_close(terrain);
    nav::Level* level = nav::open_level("rooms");
    if (!level)
        return;
    CLevelGraph& graph = level->graph();
    LevelGraph::CNodeMask& open = graph.access_mask();
    const u32 count = graph.header().vertex_count();
    constexpr int room = 24, gap = 7;
    const auto for_wall = [&](int x, auto&& found) {
        const bool at_start = x / room % 2;
        for (int z = 0; z < int(graph.row_length()); ++z)
            if (at_start ? z >= gap : z < int(graph.row_length()) - gap)
                for (const u32 id : graph.cell_vertices(x, z))
                    found(id);
    };

    tests::Random random{43};
    const auto check = [&](const char* what) {
        u32 beyond = 0, none = 0, wrong = 0, broken = 0, other = 0;
        for (int i = 0; i < 12; ++i)
        {
            u32 from = random.below(count);
            if (i % 3 == 0) // a creature's own node may be closed to it
                open.for_closed([&](u32 id) { from = random.below(40) ? from : id; });
            std::vector<bool> reached(count);
            std::vector<u32> front{from};
            reached[from] = true;
            while (!front.empty())
            {
                const u32 id = front.back();
                front.pop_back();
                for (u8 side = 0; side < 4; ++side)
                    if (const u32 to = graph.vertex(id)->link(side); graph.valid_vertex_id(to) && open[to] && !reached[to])
                        reached[to] = true, front.push_back(to);
            }
            for (int k = 0; k < 5; ++k)
            {
                const nav::Query query{from, random.below(count)};
                xr_vector<u32> path{7, 7}, plain;
                const bool found = level->search(query, path);
                wrong += found != reached[query.to];
                none += !found;
                if (!found)
                {
                    broken += path != xr_vector<u32>{7, 7};
                    continue;
                }
                broken += path.front() != query.from || path.back() != query.to;
                for (size_t n = 1; n < path.size(); ++n)
                {
                    const auto* node = graph.vertex(path[n - 1]);
                    const bool step = node->link(0) == path[n] || node->link(1) == path[n] || node->link(2) == path[n] || node->link(3) == path[n];
                    broken += !step || !open[path[n]];
                }
                if (level->ground().search(query, Nav::g_ground_ways->slice, plain))
                    other += path != plain;
                else
                    ++beyond;
            }
        }
        CHECK(!wrong && !broken && !other, "%s: %u answers are wrong, %u steps lead nowhere, %u ways are other ones", what, wrong, broken, other);
        CHECK(beyond > 5 && none > 5, "%s: %u ways beyond a search by nodes, %u goals nobody reaches", what, beyond, none);
    };

    // Walls a search alone goes round: closed to it, and to all of them by a border.
    LevelGraph::CNodeSet walls;
    for (int x = room; x < int(graph.column_length()); x += room)
        for_wall(x, [&](u32 id) { walls.add(id); });
    open.close(walls);
    check("closed nodes");
    open.open(walls);
    const LevelGraph::CBorder border(walls);
    open.close(border);
    check("a border");
    xr_vector<u32> besides;
    for (int i = 0; i < 900; ++i)
        if (const u32 id = random.below(count); open[id])
            besides.push_back(id), open.close(id);
    check("a border and closed nodes");

    // The creature goes on while its way is found, and on the half of it nodes open and close.
    u32 many = 0, wrong_ends = 0, gaps = 0;
    for (int i = 0; i < 24; ++i)
    {
        u32 from = random.below(count);
        const u32 to = random.below(count);
        if (!open[from] || !open[to] || graph.pieces().apart(from, to))
            continue;
        const std::unique_ptr<Nav::Search> search = level->ground().make_search();
        search->begin({from, to});
        xr_vector<u32> path;
        u32 slices = 0, visits = Nav::g_ground_ways->slice / 4;
        Nav::Outcome outcome;
        while ((outcome = search->go_on(from, visits, path)) == Nav::Outcome::More && ++slices < 1000)
        {
            for (u8 side = 0; side < 4; ++side)
                if (const u32 next = graph.vertex(from)->link(side); graph.valid_vertex_id(next) && open[next] && graph.vertex(next)->link((side + 2) & 3) == from)
                {
                    from = next;
                    break;
                }
            if (slices == 3)
                for (const u32 id : besides)
                    open.open(id);
            visits = Nav::g_ground_ways->slice;
        }
        CHECK(outcome != Nav::Outcome::More, "%u slices", slices);
        for (const u32 id : besides)
            open.close(id);
        many += slices > 3;
        if (outcome != Nav::Outcome::Found)
            continue;
        wrong_ends += path.front() != from || path.back() != to;
        for (size_t n = 1; n < path.size(); ++n)
        {
            const auto* node = graph.vertex(path[n - 1]);
            gaps += node->link(0) != path[n] && node->link(1) != path[n] && node->link(2) != path[n] && node->link(3) != path[n];
        }
    }
    CHECK(many > 3 && !wrong_ends && !gaps, "%u long searches, %u ways with other ends, %u gaps", many, wrong_ends, gaps);
    for (const u32 id : besides)
        open.open(id);
    open.open(border);

    // Walls of the level. Every other step through them is left one way.
    xr_vector<std::array<u32, 3>> cut; // a node, its side, where it led
    for (int x = room; x < int(graph.column_length()); x += room)
        for_wall(x, [&](u32 id) {
            constexpr u32 side = 2, back = 0;
            const u32 to = graph.vertex(id)->link(side);
            if (!graph.valid_vertex_id(to))
                return;
            cut.push_back({id, side, to});
            if (const bool one_way = x / room % 5 == 4 && id % 64 == 0; !one_way)
                cut.push_back({to, back, id});
        });
    for (const auto& [id, side, to] : cut)
        graph.set_vertex_link(id, side, u32(-1));
    graph.refresh_pieces();
    check("cut links");
    open.close(border);
    check("cut links and a border");
    open.open(border);
    for (int x = room / 2; x < int(graph.column_length()); x += room * 3)
        for_wall(x, [&](u32 id) { open.close(id); });
    check("cut links and closed nodes");
    open.open_all(count);

    // Made as they were, the pieces give the ways of a level nobody cut.
    for (const auto& [id, side, to] : cut)
        graph.set_vertex_link(id, side, to);
    graph.refresh_pieces();
    for (int i = 0; i < 60; ++i)
    {
        const nav::Query query{random.below(count), random.below(count)};
        xr_vector<u32> path, anew;
        const bool found = level->search(query, path);
        graph.build_pieces();
        CHECK(level->search(query, anew) == found && path == anew);
    }
}

// What a log holds is asked again with the same answers, on one worker and on all of them at once.
TEST(nav, a_saved_log_of_paths_is_answered_the_same)
{
    tests::start_file_system();
    nav::make_level("path_log", 160, .1f, 7);
    nav::Level* level = nav::open_level("path_log");
    if (!level)
        return;
    const CLevelGraph& graph = level->graph();
    LevelGraph::CNodeMask& open = graph.access_mask();
    tests::Random random{19};
    PathQueryLog::start("path_log");
    xr_vector<u32> path;
    for (int i = 0; i < 200; ++i)
    {
        // Every other search has a disk of the level closed to it.
        const Fvector middle = graph.vertex_position(random.below(graph.header().vertex_count()));
        const auto for_disk = [&](void (LevelGraph::CNodeMask::*turn)(u32)) {
            for (u32 id = 0; id < graph.header().vertex_count(); ++id)
                if (graph.vertex_position(id).distance_to_xz_sqr(middle) < 100.f)
                    (open.*turn)(id);
        };
        if (i % 2)
            for_disk(&LevelGraph::CNodeMask::close);
        const nav::Query query{random.below(graph.header().vertex_count()), random.below(graph.header().vertex_count())};
        i % 4 < 2 ? level->search(query, path) : level->ground().search(query, 4096, path);
        if (i % 2)
            for_disk(&LevelGraph::CNodeMask::open);
    }
    PathQueryLog::stop();
    CHECK(!PathQueryLog::is_on());

    string_path file;
    FS.update_path(file, "$logs$", "path_queries_path_log.bin");
    nav::QueryLog log;
    CHECK(log.load(file));
    CHECK(log.level == "path_log" && log.vertex_count == graph.header().vertex_count() && log.queries.size() == 200);
    CHECK(log.closed.size() > 50 && std::ranges::count(log.queries, 0u, &PathQueryLog::Query::path) < 180);
    std::atomic<u32> other{0};
    const auto ask = [&](size_t i) { other += log.ask(*level, log.queries[i]) != log.queries[i].path; };
    for (size_t i = 0; i < log.queries.size(); ++i)
        ask(i);
    CHECK(!other, "%u other answers", other.load());
    TaskScheduler->ForEachIndex("paths", log.queries.size(), ask);
    CHECK(!other, "%u other answers with the workers", other.load());
}

TEST(nav_bench, replay)
{
    if (!tests::path_log())
        return tests::skip("needs --path-log");
    if (!tests::mount_game())
        return;
    nav::QueryLog log;
    CHECK(log.load(tests::path_log()), "%s is no log of paths", tests::path_log());
    nav::Level* level = log.queries.empty() ? nullptr : nav::open_level(log.level.c_str());
    if (!level)
        return;
    if (level->graph().header().vertex_count() != log.vertex_count)
        return tests::skip("the log is of another level.ai: of another version, or with nodes of a module");
    std::erase_if(log.queries, [&](const PathQueryLog::Query& query) { return !log.known(query); });
    const size_t count = log.queries.size();
    std::vector<float> times(count);
    std::atomic<u32> other{0};
    const auto ask = [&](size_t i) {
        const tests::Stopwatch watch;
        other += log.ask(*level, log.queries[i]) != log.queries[i].path;
        times[i] = float(watch.ms() * 1000.);
    };
    const auto report = [&](const char* who, auto&& run) {
        other = 0;
        const tests::Stopwatch watch;
        run();
        const double all = watch.ms();
        std::ranges::sort(times);
        printf("    %-22s %zu queries, %s: %.1f ms, p50 %.1f  p90 %.1f  p99 %.1f us\n", log.level.c_str(), count, who, all, times[count / 2],
            times[count * 9 / 10], times[count * 99 / 100]);
        CHECK(!other, "%u of %zu answers are not the recorded ones, %s", other.load(), count, who);
    };
    if (!count)
        return;
    report("one thread", [&] {
        for (size_t i = 0; i < count; ++i)
            ask(i);
    });
    report("all workers", [&] { TaskScheduler->ForEachIndex("paths", count, ask); });
}

TEST(nav_bench, lookups_paths_and_covers)
{
    if (!tests::mount_game())
        return;
    for (const char* name : Levels)
    {
        nav::Level* level = nav::open_level(name);
        if (!level)
            return;
        const CLevelGraph& graph = level->graph();
        const u32 count = graph.header().vertex_count();
        tests::Random random{3};
        std::vector<Fvector> spots(20000);
        std::vector<u32> ids(spots.size());
        for (size_t i = 0; i < spots.size(); ++i)
        {
            ids[i] = random.below(count);
            spots[i].add(graph.vertex_position(ids[i]), Fvector().set(random(-2.f, 2.f), random(-.2f, 1.f), random(-2.f, 2.f)));
        }
        u32 sink = 0;
        const auto time = [&](const char* what, size_t n, auto&& run) {
            const tests::Stopwatch watch;
            run();
            printf("    %-22s %-28s %9.3f us each\n", name, what, watch.ms() * 1000. / double(n));
        };
        time("vertex_id", spots.size(), [&] {
            for (const Fvector& at : spots)
                sink += graph.valid_vertex_position(at) ? graph.vertex_id(at) : 0;
        });
        time("vertex, node known", spots.size(), [&] {
            for (size_t i = 0; i < spots.size(); ++i)
                sink += graph.vertex(ids[i], spots[i]);
        });
        time("vertex, node unknown", 1000, [&] {
            for (size_t i = 0; i < 1000; ++i)
                sink += graph.vertex(u32(-1), Fvector(spots[i]).add(Fvector().set(0.f, 0.f, 9.f)));
        });
        time("nodes of a 20 m sphere", 1000, [&] {
            for (size_t i = 0; i < 1000; ++i)
                nav::for_nodes_of(graph, {spots[i], 20.f}, [&](u32 id) { sink += id; });
        });
        for (const nav::Distance& distance : nav::Distances)
        {
            const std::vector<nav::Query> queries = level->queries(distance, 77);
            if (queries.empty())
                continue;
            std::vector<double> times;
            xr_vector<u32> path;
            u64 visited = 0;
            for (const nav::Query& query : queries)
            {
                const tests::Stopwatch watch;
                sink += level->search_nodes(query, path);
                times.push_back(watch.ms() * 1000.);
                visited += ai().graph_engine().algorithm().data_storage().get_visited_node_count();
            }
            std::ranges::sort(times);
            printf("    %-22s path %-9s  p50 %9.1f  p90 %9.1f  p99 %9.1f us, %llu nodes each\n", name, distance.name, times[times.size() / 2],
                times[times.size() * 9 / 10], times[times.size() * 99 / 100], static_cast<unsigned long long>(visited / queries.size()));
            u32 more = 0, most_slices = 0;
            double worst = 0., whole = 0., length = 0., shortest = 0.;
            const auto length_of = [&](const xr_vector<u32>& way) {
                double metres = 0.;
                for (size_t n = 1; n < way.size(); ++n)
                    metres += graph.vertex_position(way[n - 1]).distance_to(graph.vertex_position(way[n]));
                return metres;
            };
            xr_vector<u32> plain;
            for (const nav::Query& query : queries)
            {
                nav::Level::Cost cost;
                const bool found = level->search(query, path, &cost);
                more += found;
                most_slices = std::max(most_slices, cost.slices);
                worst = std::max(worst, cost.worst);
                whole += cost.whole;
                // What the plan over the pieces costs in metres, by the ways both searches find.
                if (found && level->search_nodes(query, plain))
                {
                    length += length_of(path);
                    shortest += length_of(plain);
                }
            }
            printf("    %-22s way  %-9s  %9.1f us each, the longest slice %.1f us, %u slices at most, %u of %zu found, %.2f of the length node by node\n",
                name, distance.name, whole * 1000. / double(queries.size()), worst * 1000., most_slices, more, queries.size(),
                shortest > 0. ? length / shortest : 1.);
        }
        time("the pieces of the level", 1, [&] { level->graph().build_pieces(); });
        CCoverManager& covers = level->covers();
        time("covers within 20 m", spots.size(), [&] {
            for (const Fvector& at : spots)
                covers.covers().nearest(at, 20.f, [&](const CCoverTree::Cover&) { ++sink; });
        });
        CCoverTree tree = covers.covers();
        constexpr size_t put = 1000;
        time("a cover put in, taken out", put, [&] {
            for (size_t i = 0; i < put; ++i)
            {
                CCoverPoint point(spots[i], ids[i]);
                CCoverPoint* const one = &point;
                tree.change({}, {&one, 1});
                tree.change({&one, 1}, {});
            }
        });
        CHECK(sink != 1);
    }
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where a creature may be by the restrictors it minds: the answers of a snapshot against the rules read node by node.
#include "xrGame/StdAfx.h"

#include "check.h"
#include "nav_level.h"

#include "xrGame/level/space_restriction_manager.h"
#include "xrGame/level/space_restriction_shape.h"

#include <algorithm>
#include <memory>
#include <set>
#include <vector>

namespace
{
class Ball final : public IRestrictor
{
    Fsphere m_ball;
    CRegionNodes m_nodes;

public:
    Ball(const CLevelGraph& graph, const Fsphere& ball) : m_ball(ball)
    {
        nav::for_nodes_of(graph, ball, [&](u32 node) { m_nodes.take(*this, node); });
    }
    bool inside(const Fsphere& ball) const override { return m_ball.intersect(ball); }
    Fsphere bounds() const override { return m_ball; }
    const CRegionNodes& nodes() const override { return m_nodes; }
};

struct Several
{
    std::vector<std::unique_ptr<Ball>> balls;

    std::vector<const IRestrictor*> list() const
    {
        std::vector<const IRestrictor*> result;
        for (const auto& ball : balls)
            result.push_back(ball.get());
        return result;
    }
    bool inside(const Fsphere& at) const
    {
        return std::ranges::any_of(balls, [&](const auto& ball) { return ball->inside(at); });
    }
    // All of a node, or any part of it.
    bool holds(u32 node) const { return !balls.empty() && is_node_inside(*this, node, false); }
    bool touches(u32 node) const { return !balls.empty() && is_node_inside(*this, node, true); }
    // Its edge goes through the node.
    bool edge(u32 node) const { return touches(node) && !holds(node); }
};
} // namespace

TEST(nav, a_set_of_nodes_is_a_set)
{
    tests::Random random{17};
    for (int round = 0; round < 40; ++round)
    {
        // Patches of ground anywhere on a level, put in from any side.
        constexpr u32 count = 200000;
        LevelGraph::CNodeSet nodes, others;
        std::set<u32> right, right_others;
        CHECK(nodes.empty() && !nodes[0] && !nodes[count]);
        for (int patch = 0; patch < 1 + round % 5; ++patch)
        {
            const bool of_others = random.below(2);
            const u32 first = random.below(count - 3000);
            for (int i = 0; i < 600; ++i)
            {
                const u32 node = first + random.below(3000);
                (of_others ? others : nodes).add(node);
                (of_others ? right_others : right).insert(node);
            }
        }

        LevelGraph::CNodeMask mask;
        mask.open_all(count);
        mask.close(nodes);
        std::vector<u32> closed;
        mask.for_closed([&](u32 node) { closed.push_back(node); });
        CHECK(std::ranges::equal(closed, right), "round %d: %zu closed, not %zu", round, closed.size(), right.size());
        mask.open(nodes);
        size_t left = 0;
        mask.for_closed([&](u32) { ++left; });
        CHECK(!left, "round %d: %zu left closed", round, left);

        nodes.add(others);
        right.merge(right_others);
        std::vector<u32> all;
        nodes.for_each([&](u32 node) { all.push_back(node); });
        CHECK(std::ranges::equal(all, right), "round %d: %zu nodes, not %zu", round, all.size(), right.size());
        size_t wrong = 0;
        for (u32 node = 0; node < count; node += 1 + random.below(20))
            wrong += nodes[node] != right.contains(node);
        CHECK(!wrong, "round %d: %zu nodes", round, wrong);
    }
}

TEST(nav, restrictions_hold_as_their_shapes_say)
{
    tests::start_file_system();
    nav::make_level("restricted", 120, .1f, 51);
    nav::Level* level = nav::open_level("restricted");
    if (!level)
        return;
    const CLevelGraph& graph = level->graph();
    const u32 count = graph.header().vertex_count();
    tests::Random random{53};

    for (int round = 0; round < 12; ++round)
    {
        // Balls that overlap, one within another among them; none on one of the sides every third time.
        Several out, in;
        const Fvector middle = graph.vertex_position(random.below(count));
        const auto add = [&](Several& to, u32 balls, float away, float low, float high) {
            for (u32 i = 0; i < balls; ++i)
            {
                const Fvector at = Fvector().mad(middle, Fvector().setHP(random(0.f, PI_MUL_2), 0.f), random(0.f, away));
                to.balls.push_back(std::make_unique<Ball>(graph, Fsphere{at, random(low, high)}));
            }
        };
        if (round % 3 != 1)
            add(out, 1 + random.below(3), 12.f, 6.f, 22.f);
        if (round % 3 != 2)
            add(in, 1 + random.below(4), 20.f, 2.f, 7.f);
        const auto out_list = out.list(), in_list = in.list();
        const CRestrictionSnapshot limits(out_list, in_list);

        // The nodes it may stand on and those that are closed to its ways.
        u32 wrong = 0, inside = 0;
        std::set<u32> edge;
        for (u32 node = 0; node < count; ++node)
        {
            const bool allowed = (out.balls.empty() || out.holds(node)) && !in.touches(node);
            wrong += limits.accessible(node) != allowed;
            inside += allowed;
            if (out.balls.empty() ? in.edge(node) : (out.edge(node) && !in.holds(node)) || (in.edge(node) && out.touches(node)))
                edge.insert(node);
        }
        std::vector<u32> border;
        limits.border().nodes().for_each([&](u32 node) { border.push_back(node); });
        CHECK(!wrong, "round %d: %u nodes", round, wrong);
        CHECK(inside && !edge.empty(), "round %d: %u nodes inside, %u on the edge", round, inside, u32(edge.size()));
        CHECK(std::set<u32>(border.begin(), border.end()) == edge && border.size() == edge.size(), "round %d: %u nodes of the border, not %u",
            round, u32(border.size()), u32(edge.size()));

        // Places over the ground and off it.
        u32 wrong_places = 0, wrong_ends = 0, asked = 0;
        for (int i = 0; i < 400; ++i)
        {
            Fvector at = Fvector().mad(middle, Fvector().setHP(random(0.f, PI_MUL_2), 0.f), random(0.f, 40.f));
            if (graph.valid_vertex_position(at))
                if (const u32 under = graph.vertex(u32(-1), at); graph.valid_vertex_id(under))
                    at.y = graph.vertex_plane_y(under, at.x, at.z) + (i % 4 ? 0.f : random(0.f, 3.f));
            const Fsphere body{at, EPS_L};
            bool allowed = graph.valid_vertex_position(at) && (out.balls.empty() || out.inside(body)) && !in.inside(body);
            if (allowed)
            {
                const u32 node = graph.vertex_id(at);
                if (!graph.valid_vertex_id(node))
                    allowed = out.balls.empty();
                else
                    allowed = !out.edge(node) && !in.edge(node) &&
                        (out.balls.empty() || out.inside(Fsphere{{at.x, graph.vertex_plane_y(node, at.x, at.z), at.z}, EPS_L}));
            }
            wrong_places += limits.accessible(body) != allowed;
            if (allowed)
                continue;

            // Beside the border's node nearest to the place, which has an accessible one beside it.
            const auto beside = [&](u32 node, auto&& found) {
                for (u8 side = 0; side < 4; ++side)
                    if (const u32 next = graph.vertex(node)->link(side); graph.valid_vertex_id(next) && limits.accessible(next))
                        found(next);
            };
            float nearest = flt_max;
            for (const u32 node : border)
                beside(node, [&](u32) { nearest = std::min(nearest, graph.vertex_position(node).distance_to_sqr(at)); });
            Fvector end{};
            const u32 node = limits.accessible_nearest(at, end);
            ++asked;
            if (nearest == flt_max)
            {
                wrong_ends += node != u32(-1);
                continue;
            }
            bool right = false;
            for (const u32 from : border)
                if (graph.vertex_position(from).distance_to_sqr(at) == nearest)
                    beside(from, [&](u32 next) { right |= next == node; });
            wrong_ends += !right || !limits.accessible(node) || end.distance_to(graph.vertex_position(node)) > graph.header().cell_size();
        }
        CHECK(!wrong_places && !wrong_ends && asked, "round %d: %u places, %u of %u nearest ones", round, wrong_places, wrong_ends, asked);
    }
}

TEST(nav, creatures_mind_restrictors_by_their_names)
{
    CSpaceRestrictionManager manager;
    using Client = CSpaceRestrictionManager::Client;
    const auto lists = [](const Client& client, const char* out, const char* in) {
        return !xr_strcmp(client.out_restrictions(), out) && !xr_strcmp(client.in_restrictions(), in);
    };

    Client one, nobody;
    CHECK(lists(one, "", "") && !one.snapshot());
    manager.restrict(one, "camp, attic", "mine");
    CHECK(lists(one, "attic,camp", "mine"));
    CHECK(!xr_strcmp(one.base_out_restrictions(), "camp, attic"));
    // None of them is on the level: they hold nobody.
    CHECK(!one.snapshot());

    manager.add_restrictions(one, "camp,yard", "");
    CHECK(lists(one, "attic,camp,yard", "mine"));
    manager.remove_restrictions(one, "attic", "mine,camp");
    CHECK(lists(one, "camp,yard", ""));
    manager.remove_restrictions(one, "yard,camp", "");
    CHECK(lists(one, "", ""));

    CHECK(manager.restriction_presented("camp,yard", "yard") && !manager.restriction_presented("camp,yard", "ya"));
    {
        Client gone;
        manager.restrict(gone, "camp", "");
        CHECK(lists(gone, "camp", ""));
    }
    manager.restrict(one, "camp", "");
    manager.clear();
    CHECK(lists(one, "", "") && !one.snapshot());
    manager.unrestrict(one);
    manager.unrestrict(nobody);
}

// What restrictors cost on a level of some 300 m by their number: their own nodes, a snapshot of them, the first who asks it
// for the nearest place and those after him, and a node asked about.
TEST(nav_bench, restrictions)
{
    tests::start_file_system();
    nav::make_level("restricted_wide", 440, .1f, 51);
    nav::Level* level = nav::open_level("restricted_wide");
    if (!level)
        return;
    const CLevelGraph& graph = level->graph();
    const u32 count = graph.header().vertex_count();
    for (const u32 balls : {4u, 16u, 64u})
    {
        tests::Random random{53};
        Several out, in;
        const tests::Stopwatch reading;
        for (u32 i = 0; i < balls; ++i)
        {
            const bool stays_in = i % 4 == 0;
            const Fsphere ball{graph.vertex_position(random.below(count)), stays_in ? random(20.f, 60.f) : random(3.f, 12.f)};
            (stays_in ? out : in).balls.push_back(std::make_unique<Ball>(graph, ball));
        }
        const double read = reading.ms();

        const auto out_list = out.list(), in_list = in.list();
        std::vector<Fvector> places(1000);
        for (Fvector& place : places)
            place = graph.vertex_position(random.below(count));
        constexpr u32 rounds = 20;
        double made = 0., first = 0., next = 0., nodes = 0.;
        u32 sink = 0;
        for (u32 round = 0; round < rounds; ++round)
        {
            const tests::Stopwatch making;
            const CRestrictionSnapshot limits(out_list, in_list);
            made += making.ms();
            Fvector end;
            const tests::Stopwatch by_the_first;
            sink += limits.accessible_nearest(places.front(), end);
            first += by_the_first.ms();
            const tests::Stopwatch by_others;
            for (const Fvector& place : places)
                sink += limits.accessible_nearest(place, end);
            next += by_others.ms();
            const tests::Stopwatch by_nodes;
            for (u32 node = 0; node < count; ++node)
                sink += limits.accessible(node);
            nodes += by_nodes.ms();
        }
        printf("    %2u restrictors, %u nodes: their own nodes %.2f ms, a snapshot %.3f ms, the first nearest place %.3f ms, the next ones"
               " %.2f us each, a node %.1f ns (%u)\n",
            balls, count, read, made / rounds, first / rounds, next * 1000. / rounds / double(places.size()), nodes * 1e6 / rounds / count, sink);
    }
}

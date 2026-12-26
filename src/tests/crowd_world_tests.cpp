// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What crowds know of the level: the ground, the ways over it, places, lanes and bodies.
#include "effects_stage.h"

#include "xrCrowd/Ground.h"
#include "xrCrowd/Service.h"
#include "xrEffects/Play/Inspect.h"

#include <chrono>
#include <cmath>
#include <queue>
#include <random>
#include <set>

using namespace tests::of_effects;

namespace
{
// Nodes of half a metre in a field of rows; # is a wall.
class DrawnFloor final : public Nav::Floor
{
    std::vector<std::string> m_rows; // towards +z
    std::vector<u32> m_nodes;
    std::vector<std::pair<int, int>> m_places;
    int m_width;

    u32 node(const int x, const int z) const
    {
        return x < 0 || z < 0 || x >= m_width || z >= int(m_rows.size()) ? None : m_nodes[size_t(z) * m_width + x];
    }

public:
    explicit DrawnFloor(std::vector<std::string> rows) : m_rows(std::move(rows)), m_width(int(m_rows[0].size()))
    {
        m_nodes.assign(m_rows.size() * m_width, None);
        for (int x = 0; x < m_width; ++x)
            for (int z = 0; z < int(m_rows.size()); ++z)
                if (m_rows[z][x] != '#')
                {
                    m_nodes[size_t(z) * m_width + x] = u32(m_places.size());
                    m_places.emplace_back(x, z);
                }
    }
    u32 count() const { return u32(m_places.size()); }
    bool holds(const u32 node) const override { return node < count(); }
    u32 node_under(const Fvector& place) const override { return node(int(std::floor(place.x / cell())), int(std::floor(place.z / cell()))); }
    Fvector place_of(const u32 node) const override
    {
        Fvector place{(float(m_places[node].first) + 0.5f) * cell(), 0, (float(m_places[node].second) + 0.5f) * cell()};
        place.y = height(node, place);
        return place;
    }
    float height(u32, const Fvector& place) const override { return place.x * 0.1f; }
    Neighbours neighbours(const u32 of) const override
    {
        const auto [x, z] = m_places[of];
        return {node(x - 1, z), node(x, z + 1), node(x + 1, z), node(x, z - 1)};
    }
    float cell() const override { return 0.5f; }
    bool is_open(u32) const override { return true; }
};

std::vector<std::string> maze(const int width, const int height)
{
    std::vector<std::string> rows(height, std::string(width, '.'));
    std::mt19937 engine(7);
    const auto random = [&](const int below) { return int(engine() % u32(below)); };
    for (int wall = 0; wall < width * height / 160; ++wall)
    {
        const int x = random(width), z = random(height), length = 3 + random(12);
        for (int i = 0; i < length; ++i)
            if (random(2) ? x + i < width : false)
                rows[z][x + i] = '#';
            else if (z + i < height)
                rows[z + i][x] = '#';
    }
    return rows;
}

const std::vector<std::string> room{
    "....................",
    "....................",
    ".........#..........",
    ".........#..........",
    ".........#..........",
    ".........#..........",
    ".........#..........",
    ".........#..........",
    ".........#..........",
    "##########..........",
};

constexpr std::string_view walkers = R"(
effect walkers {
    lod = 0
    emitter all {
        most = 20000   ages = false   interpolate = false
        levels = (15, 40, 100)
        emitter.update { spawn_burst(count = user.count) }
        agent.spawn { place_in_box(size = (user.size, 0, user.size), center = user.from) stand_on_ground() agent.goal = user.goal }
        agent.update { follow_way(speed = 2) avoid_bodies() go() stay_on_ground() face_way() }
        stage aside (pairs = 1.5) { give_way() }
        sprites { }
    }
    user.count = 20
    user.size = 3.0
    user.from = (2, 0, 3)
    user.goal = (8, 0, 3)
}
effect visitors {
    lod = 0
    emitter all {
        most = 100   ages = false   interpolate = false
        emitter.update { spawn_burst(count = 5) }
        agent.spawn { place_in_box(size = (1, 0, 1), center = (8, 0, 1)) stand_on_ground() agent.sits = false }
        agent.update { visit_place(kind = "seat", wants = user.wants, speed = 2) go() stay_on_ground() agent.sits = agent.is_there }
        sprites { }
    }
    user.wants = true
}
effect riders {
    lod = 0
    emitter all {
        most = 100   ages = false   interpolate = false
        emitter.update { spawn_burst(count = 8) }
        agent.spawn { place_in_box(size = (1, 0, 1), center = (1, 0, 1)) begin_on_lane(kind = "road") }
        agent.update { follow_lane(speed = 3) go() }
        sprites { }
    }
}
)";

struct Level
{
    EmptyWorld open_air;
    crowd::Service service{open_air};
    Stage_of stage{walkers, {}, &service};

    explicit Level(std::unique_ptr<const Nav::Floor> floor) { service.stand_on(std::move(floor)); }
    void run(const float seconds)
    {
        constexpr float dt = 1.f / 60;
        for (float at = 0; at + dt * 0.5f < seconds; at += dt)
        {
            service.begin_tick(dt);
            stage.player.tick({.dt = dt});
            service.end_tick();
        }
    }
    void rows(const Handle handle, const std::initializer_list<std::string_view> names, const std::function<void(std::span<const float>)>& visit) const
    {
        Inspector(stage.player).rows(handle, 0, names, visit);
    }
};
} // namespace

// Whoever runs into a wall goes along it, and nobody comes through.
TEST(crowd_world, ground)
{
    const DrawnFloor floor(room);
    const u32 begin = floor.node_under({4.2f, 0, 2.2f});
    const crowd::Stand still = crowd::stand(floor, begin, {4.3f, 5, 2.2f});
    CHECK(still.node == begin && still.is_open && std::abs(still.place.y - 0.43f) < 0.001f);
    const crowd::Stand stopped = crowd::stand(floor, begin, {4.8f, 0.4f, 2.8f});
    CHECK(!stopped.is_open && stopped.place.x < 4.5f && stopped.place.x > 4.4f && std::abs(stopped.place.z - 2.8f) < 0.001f);
    CHECK(crowd::stand(floor, begin, {8, 0.8f, 1}).node == floor.node_under({8, 0, 1}) || crowd::stand(floor, begin, {8, 0.8f, 1}).place.x < 4.5f);
    CHECK(crowd::stand(floor, Nav::Floor::None, {4.7f, 0, 2.2f}).node == Nav::Floor::None);
    const Fvector normal = crowd::normal_at(floor, begin, still.place);
    CHECK(normal.x < -0.09f && normal.y > 0.99f && std::abs(normal.z) < 0.001f);
    CHECK(!crowd::is_straight(floor, begin, {4.2f, 0, 2.2f}, floor.node_under({5.2f, 0, 2.2f}), {5.2f, 0, 2.2f}));
    CHECK(crowd::is_straight(floor, begin, {4.2f, 0, 2.2f}, floor.node_under({1.2f, 0, 0.3f}), {1.2f, 0, 0.3f}));
}

// A field says of every node what a search of its own would.
TEST(crowd_world, ways)
{
    const DrawnFloor floor(maze(160, 160));
    crowd::Ways ways;
    ways.stand_on(&floor);
    u32 goal = floor.node_under({40, 0, 40});
    for (u32 near = 0; goal == Nav::Floor::None; ++near)
        goal = floor.node_under({40 + float(near) * 0.5f, 0, 40});
    const Fvector to = floor.place_of(goal);

    // The same costs by the book: a wall beside a node makes every step from it dearer.
    std::vector<u32> right(floor.count(), ~0u);
    std::priority_queue<std::pair<u32, u32>, std::vector<std::pair<u32, u32>>, std::greater<>> open;
    open.emplace(right[goal] = 0, goal);
    while (!open.empty())
    {
        const auto [far, node] = open.top();
        open.pop();
        if (far != right[node])
            continue;
        const auto beside = floor.neighbours(node);
        const u32 more = std::ranges::contains(beside, Nav::Floor::None) ? 5 : 0;
        const auto reach = [&](const u32 there, const u32 cost) {
            if (there != Nav::Floor::None && far + cost < right[there])
                open.emplace(right[there] = far + cost, there);
        };
        for (u32 side = 0; side < 4; ++side)
        {
            reach(beside[side], 10 + more);
            const u32 next = (side + 1) % 4;
            if (beside[side] != Nav::Floor::None && beside[next] != Nav::Floor::None)
                reach(floor.neighbours(beside[side])[next], 14 + more);
        }
    }

    std::vector<crowd::Ways::Wish> wishes;
    for (u32 turn = 0; turn < 50; ++turn)
    {
        wishes.clear();
        for (u32 node = 0; node < floor.count(); node += 7)
            ways.lead(to, goal, floor.place_of(node), node, wishes);
        ways.wish(wishes);
        ways.begin_to_grow();
        ways.finish_growing();
    }
    u32 wrong = 0, unreachable = 0;
    for (u32 node = 0; node < floor.count(); node += 7)
    {
        const Fvector from = floor.place_of(node);
        const crowd::Lead found = ways.lead(to, goal, from, node, wishes);
        if (right[node] == ~0u)
        {
            ++unreachable;
            wrong += found.left >= 0;
            continue;
        }
        const float straight = std::hypot(to.x - from.x, to.z - from.z);
        wrong += std::abs(found.left - std::max(float(right[node]) * 0.05f, straight)) > 0.001f;
        wrong += node != goal && std::abs(found.way.magnitude() - 1) > 0.001f;
    }
    CHECK(!wrong, "%u of %u, %u cannot be reached", wrong, floor.count() / 7, unreachable);
    CHECK(ways.fields() == 1 && ways.bytes() < 400000, "%zu bytes", ways.bytes());
}

// All come round the wall to the goal, over ground alone, and none of them stands in another.
TEST(crowd_world, walk)
{
    Level level(std::make_unique<DrawnFloor>(room));
    const DrawnFloor floor(room);
    const Handle handle = level.stage.player.play("walkers", {});
    u32 off = 0;
    for (u32 i = 0; i < 80; ++i)
    {
        level.run(0.1f);
        level.rows(handle, {"particle.position"}, [&](const std::span<const float> row) {
            off += floor.node_under({row[0], 0, row[2]}) == Nav::Floor::None || std::abs(row[1] - row[0] * 0.1f) > 0.25f;
        });
    }
    CHECK(!off, "%u times off the ground", off);
    u32 there = 0;
    level.rows(handle, {"particle.position"}, [&](const std::span<const float> row) { there += std::hypot(row[0] - 8, row[2] - 3) < 2.5f; });
    CHECK(there == 20, "%u of 20 are there", there);
}

// They make room for whoever the game tells of.
TEST(crowd_world, bodies)
{
    Level level(std::make_unique<DrawnFloor>(room));
    level.service.bodies() = {{{8, 0.8f, 3}, {}, 0.5f}};
    const Handle handle = level.stage.player.play("walkers", {});
    level.run(8);
    float nearest = 100;
    level.rows(handle, {"particle.position"}, [&](const std::span<const float> row) { nearest = std::min(nearest, std::hypot(row[0] - 8, row[2] - 3)); });
    CHECK(nearest > 0.5f, "%f metres", nearest);
}

TEST(crowd_world, places)
{
    crowd::Places places;
    const u32 seat = effects::number_of_kind("Seat");
    CHECK(seat && seat == effects::number_of_kind("seat") && !effects::number_of_kind(""));
    const u32 a = places.add({seat, {1, 0, 0}, {0, 0, 1}}), b = places.add({seat, {5, 0, 0}, {0, 0, 1}});
    const u32 near_one = places.take(seat, {4, 0, 0}, 10);
    CHECK(near_one && places.is_taken(b) && !places.is_taken(a) && places.take(seat, {4, 0, 0}, 2) == 0);
    const u32 far_one = places.take(seat, {4, 0, 0}, 10);
    CHECK(far_one && places.is_taken(a) && places.take(seat, {4, 0, 0}, 10) == 0 && !places.take(effects::number_of_kind("fire"), {4, 0, 0}, 10));
    places.pass(2);
    CHECK(places.hold(far_one) && places.is_taken(b));
    // Late, he keeps it as long as nobody comes in between.
    places.pass(2);
    CHECK(places.hold(far_one) && !places.is_taken(b) && places.hold(near_one) && places.is_taken(b));
    places.pass(4);
    const u32 another = places.take(seat, {5, 0, 0}, 1);
    CHECK(another && another != near_one && !places.hold(near_one) && places.hold(another));
    places.remove(b);
    const u32 c = places.add({seat, {6, 0, 0}, {}});
    CHECK(c != b && !places.is_taken(b) && !places.hold(another) && places.size() == 2);
    const u32 last = places.take(seat, {6, 0, 0}, 1);
    CHECK(last && places.is_taken(c));
    places.leave(last);
    CHECK(!places.is_taken(c) && !places.hold(last) && places.take(seat, {6, 0, 0}, 1));

    // As many sit down as there are seats, and all get up when they no longer want to sit.
    Level level(std::make_unique<DrawnFloor>(room));
    std::vector<u32> seats;
    for (u32 i = 0; i < 3; ++i)
        seats.push_back(level.service.places().add({seat, {6 + float(i), 0, 4}, {0, 0, -1}}));
    const Handle handle = level.stage.player.play("visitors", {});
    level.run(5);
    u32 held = 0;
    u32 sit = 0;
    level.rows(handle, {"particle.place", "particle.sits"}, [&](const std::span<const float> row) {
        held += row[0] != 0;
        sit += row[1] != 0;
    });
    const auto taken = std::ranges::count_if(seats, [&](const u32 number) { return level.service.places().is_taken(number); });
    CHECK(held == 3 && sit == 3 && taken == 3 && !effects::number_of_kind("any"), "%u hold one, %u sit, %d are taken", held, sit, int(taken));
    const float no = 0;
    level.stage.player.set(handle, "wants", {&no, 1});
    level.run(0.1f);
    CHECK(std::ranges::none_of(seats, [&](const u32 number) { return level.service.places().is_taken(number); }));
}

TEST(crowd_world, lanes)
{
    Level level(nullptr);
    crowd::Lanes& lanes = level.service.lanes();
    const u32 road = effects::number_of_kind("road");
    const Fvector first[]{{0, 0, 0}, {10, 0, 0}, {10, 0, 10}}, second[]{{10, 0, 10}, {0, 0, 10}};
    const u32 a = lanes.add(road, first), b = lanes.add(road, second);
    CHECK(!lanes.add(road, std::span(first).first(1)));
    lanes.lead(a, b);
    const crowd::Lanes::Spot spot = lanes.along(a, 15, 0);
    CHECK(spot.position.similar({10, 0, 5}) && spot.way.similar({0, 0, 1}) && spot.length == 20 && spot.next == b && spot.goes_on);
    CHECK(lanes.along(b, 100, 0).position.similar({0, 0, 10}) && !lanes.along(b, 0, 0).next && lanes.along(7, 0, 0).length == 0);
    const crowd::Lanes::Near near = lanes.nearest(road, {11, 0, 3}, 5);
    CHECK(near.lane == a && near.at == 13 && !lanes.nearest(road, {50, 0, 0}, 5).lane && lanes.nearest(0, {1, 0, 11}, 5).lane == b);

    lanes.open(b, false);
    const Handle handle = level.stage.player.play("riders", {});
    level.run(12);
    const auto mean_x = [&] {
        float sum = 0;
        level.rows(handle, {"particle.position"}, [&](const std::span<const float> row) { sum += row[0] / 8; });
        return sum;
    };
    CHECK(mean_x() > 8 && mean_x() < 12, "%f: before a closed lane they wait", mean_x());
    lanes.open(b, true);
    level.run(8);
    CHECK(mean_x() < 1, "%f: they went on when it opened", mean_x());
}

// A crowd that has been written down goes on where it was, whatever else is in the bytes.
TEST(crowd_world, keep)
{
    Level level(std::make_unique<DrawnFloor>(room));
    const Handle handle = level.stage.player.play("walkers", {});
    level.run(1);
    const auto all_of = [&](const Handle of) {
        std::map<float, std::array<float, 4>> all;
        level.rows(of, {"particle.id", "particle.position", "particle.goal"}, [&](const std::span<const float> row) { all[row[0]] = {row[1], row[2], row[3], row[4]}; });
        return all;
    };
    const auto before = all_of(handle);
    const std::vector<u8> bytes = level.stage.player.keep(handle);
    level.stage.player.remove(handle);
    CHECK(before.size() == 20 && bytes.size() < 8000, "%zu bytes", bytes.size());

    const Handle again = level.stage.player.restore(bytes);
    CHECK(level.stage.player.is_playing(again) && all_of(again) == before);
    level.run(8);
    u32 there = 0;
    level.rows(again, {"particle.position"}, [&](const std::span<const float> row) { there += std::hypot(row[0] - 8, row[2] - 3) < 2.5f; });
    CHECK(there == 20 && all_of(again).size() == 20, "%u of 20 are there", there);

    for (size_t length = 0; length < bytes.size(); length += 7)
        CHECK(!level.stage.player.is_playing(level.stage.player.restore(std::span(bytes).first(length))), "%zu bytes", length);
    std::mt19937 random(3);
    for (u32 i = 0; i < 400; ++i)
    {
        std::vector<u8> broken = bytes;
        for (u32 k = 0; k < 4; ++k)
            broken[random() % broken.size()] = u8(random());
        const Handle odd = level.stage.player.restore(broken);
        level.run(0.05f);
        level.stage.player.remove(odd);
    }
}

TEST(crowd_world, speed)
{
    auto floor = std::make_unique<DrawnFloor>(maze(1000, 1000));
    const u32 count = floor->count();
    Level level(std::move(floor));
    const float many = 5000, size = 200, from[]{250, 0, 250}, goal[]{400, 0, 400};
    const Handle handle = level.stage.player.play("walkers", {});
    level.stage.player.set(handle, "count", {&many, 1});
    level.stage.player.set(handle, "size", {&size, 1});
    level.stage.player.set(handle, "from", from);
    level.stage.player.set(handle, "goal", goal);
    const auto spent = [&](const float seconds) {
        const auto begin = std::chrono::steady_clock::now();
        level.run(seconds);
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count() / (seconds * 60);
    };
    const double growing = spent(1), walking = spent(2);
    printf("    5000 on %u nodes: %.3f ms a frame while the ways grow, then %.3f ms, %zu fields, %zu KB\n", count, growing, walking,
        level.service.ways().fields(), level.service.ways().bytes() / 1024);
}

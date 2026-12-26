// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ways of vehicles (xrNav/Turns.h, RoadSpace.h, RoadSearch.h, RoadPilot.h): the arcs between two places, the room a
// level has for a body, the ways through it and the driver that keeps to them. The levels are made of blocks, or the game's.
#include "xrGame/StdAfx.h"

#include "check.h"
#include "level_collision.h"
#include "nav_level.h"

#include "xrGame/level/level_floor.h"
#include "xrNav/RoadPilot.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace
{
using Nav::Outcome, Nav::RoadNode, Nav::RoadPoint, Nav::RoadPose, Nav::RoadSpace, Nav::Vehicle;

constexpr Vehicle Car{.body = {.height = 1.6f, .step = .35f, .steepest = .8f}, .width = 1.8f, .length = 4.4f, .behind = .9f,
    .base = 2.7f, .turn = 5.5f, .wheels = 1.4f, .fastest = 10.f, .backwards = 2.5f, .speeds_up = 2.5f, .slows_down = 4.f,
    .sideways = 3.f};

using Faces = std::vector<Nav::RoadTriangle>;

// ---- A level of blocks ----

// Squares of ground, a storey over another where there is one. Where a square is missing something stands.
class Blocks final : public Nav::Floor
{
public:
    static constexpr float Side = .7f;

    const s32 size; // squares along a side
    std::vector<std::array<std::optional<float>, 2>> storeys; // the height of the ground
    Faces faces;

    explicit Blocks(const s32 size_) : size(size_), storeys(size_t(size_) * size_t(size_), {0.f, std::nullopt}) {}

    bool is_in(const s32 x, const s32 z) const { return x >= 0 && z >= 0 && x < size && z < size; }
    std::array<std::optional<float>, 2>& at(const s32 x, const s32 z) { return storeys[size_t(x) * size + z]; }
    void block(const s32 from_x, const s32 from_z, const s32 to_x, const s32 to_z)
    {
        for (s32 x = std::max(from_x, 0); x < std::min(to_x, size); ++x)
            for (s32 z = std::max(from_z, 0); z < std::min(to_z, size); ++z)
                at(x, z)[0].reset();
    }
    bool is_blocked(const s32 x, const s32 z) const { return !is_in(x, z) || !storeys[size_t(x) * size + z][0]; }

    // A level square of a side at a height, two triangles.
    void plate(const float x, const float z, const float half, const float y)
    {
        const Fvector a{x - half, y, z - half}, b{x + half, y, z - half}, c{x + half, y, z + half}, d{x - half, y, z + half};
        faces.push_back({a, b, c});
        faces.push_back({a, c, d});
    }

    u32 id(const s32 x, const s32 z, const u32 storey) const
    {
        const u32 square = u32(x * size + z);
        return is_in(x, z) && storeys[square][storey] ? square * 2 + storey : None;
    }

    bool holds(const u32 node) const override { return node / 2 < storeys.size() && storeys[node / 2][node % 2]; }
    u32 node_under(const Fvector& place) const override
    {
        const s32 x = iFloor(place.x / Side + .5f), z = iFloor(place.z / Side + .5f);
        const u32 upper = id(x, z, 1);
        return upper != None && place_of(upper).y < place.y + .5f ? upper : id(x, z, 0);
    }
    Fvector place_of(const u32 node) const override
    {
        const s32 square = s32(node / 2);
        return {float(square / size) * Side, *storeys[size_t(square)][node % 2], float(square % size) * Side};
    }
    float height(const u32 node, const Fvector&) const override { return place_of(node).y; }
    // Of the squares beside it those about as high, whichever storey they are.
    Neighbours neighbours(const u32 node) const override
    {
        constexpr s32 sides[4][2]{{-1, 0}, {0, 1}, {1, 0}, {0, -1}};
        const s32 square = s32(node / 2), x = square / size, z = square % size;
        const float y = place_of(node).y;
        Neighbours result;
        for (u32 side = 0; side < 4; ++side)
        {
            result[side] = None;
            for (u32 storey = 0; storey < 2; ++storey)
                if (const u32 next = id(x + sides[side][0], z + sides[side][1], storey); next != None && std::abs(place_of(next).y - y) < .6f)
                    result[side] = next;
        }
        return result;
    }
    float cell() const override { return Side; }
    bool is_open(u32) const override { return true; }

    Fbox bounds() const
    {
        const float end = float(size - 1) * Side;
        return Fbox().set(0.f, -1.f, 0.f, end, 10.f, end);
    }
    u32 count() const { return u32(size * size * 2); }
    std::vector<RoadNode> nodes(const Fbox& box) const
    {
        std::vector<RoadNode> inside;
        for (u32 node = 0; node < count(); ++node)
            if (storeys[node / 2][node % 2])
                if (const Fvector place = place_of(node); box.contains(place))
                    inside.push_back({node, place, {0.f, 1.f, 0.f}, neighbours(node)});
        return inside;
    }
    Faces level(const Fbox&) const { return faces; }
};

// The levels of the game.
struct GameRoads
{
    tests::LevelCollision collision;
    const CLevelGraph* graph{};
    CDrivenFloor floor;

    std::vector<RoadNode> nodes(const Fbox& box) const
    {
        std::vector<RoadNode> inside;
        graph->iterate_vertices(box.vMin, box.vMax, [&](const CLevelGraph::CLevelVertex& vertex) {
            const u32 id = graph->vertex_id(&vertex);
            Fvector normal;
            pvDecompress(normal, vertex.plane());
            inside.push_back({id, graph->vertex_position(vertex), normal, floor.neighbours(id)});
        });
        return inside;
    }
    Faces level(const Fbox& box) const { return collision.faces_in(box); }
};

template <typename Level>
bool make_wanted(RoadSpace& space, const Level& level)
{
    xr_vector<u32> wanted;
    space.take_wanted(wanted);
    for (const u32 tile : wanted)
    {
        const Fbox box = space.box_of(tile);
        space.adopt(tile, space.make(tile, level.nodes(box), level.level(box)));
    }
    return !wanted.empty();
}

struct Found
{
    Outcome outcome;
    std::vector<RoadPoint> line; // all the sections
    u32 sections;
    u32 slices;
    double ms, longest;
};

// Section after section, frame by frame.
template <typename Level>
Found find_way(RoadSpace& space, const Level& level, const Nav::Floor& floor, const Vehicle& vehicle, const Fvector& from,
    const float heading, const Fvector& to, const std::optional<float>& heading_there,
    const std::vector<Nav::RoadObstacle>& obstacles = {})
{
    Nav::RoadSearch search;
    search.begin(space, floor, vehicle, from, heading, to, heading_there, obstacles);
    Found found{};
    for (;;)
    {
        ++found.sections;
        found.outcome = Outcome::More;
        for (u32 slice = 0; found.outcome == Outcome::More && slice < 20000; ++slice)
        {
            make_wanted(space, level);
            const tests::Stopwatch watch;
            found.outcome = search.go_on();
            const double ms = watch.ms();
            found.ms += ms;
            found.longest = std::max(found.longest, ms);
            ++found.slices;
        }
        if (found.outcome != Outcome::Found)
            return found;
        const xr_vector<RoadPoint>& line = search.line();
        found.line.insert(found.line.end(), line.begin() + (found.line.empty() ? 0 : 1), line.end());
        if (search.is_whole() || found.sections == 100)
            return found;
        search.go_further();
    }
}

// Whether the body of the vehicle, less so much on every side, touches no missing square.
bool is_free(const Blocks& level, const Vehicle& vehicle, const RoadPose& pose, const float less = .03f)
{
    const float half_length = vehicle.length / 2.f - less, half_width = vehicle.width / 2.f - less, half = Blocks::Side / 2.f;
    const float c = pose.ahead_x(), s = pose.ahead_z(), to_middle = vehicle.length / 2.f - vehicle.behind;
    const float x = pose.x + c * to_middle, z = pose.z + s * to_middle;
    const float along_x = half_length * std::abs(c) + half_width * std::abs(s);
    const float along_z = half_length * std::abs(s) + half_width * std::abs(c);
    const float leaning = half * (std::abs(c) + std::abs(s));
    for (s32 i = iFloor((x - along_x) / Blocks::Side + .5f); i <= iFloor((x + along_x) / Blocks::Side + .5f); ++i)
        for (s32 k = iFloor((z - along_z) / Blocks::Side + .5f); k <= iFloor((z + along_z) / Blocks::Side + .5f); ++k)
        {
            if (!level.is_blocked(i, k))
                continue;
            const float away_x = float(i) * Blocks::Side - x, away_z = float(k) * Blocks::Side - z;
            if (std::abs(away_x * c + away_z * s) < half_length + leaning && std::abs(away_z * c - away_x * s) < half_width + leaning)
                return false;
        }
    return true;
}

// Every point follows from the one before it by the arc it says, none is tighter than the vehicle can.
void hold_together(const Vehicle& vehicle, const std::vector<RoadPoint>& line, const std::string& name)
{
    for (size_t i = 1; i < line.size(); ++i)
    {
        const RoadPoint& point = line[i];
        const RoadPose& before = line[i - 1].pose;
        CHECK(std::abs(point.curvature) * vehicle.turn < 1.f, "%s: too tight an arc", name.c_str());
        // The arc is known by how much it turns; a straight piece by its length.
        const float turn = Nav::turned(before.heading, point.pose.heading), chord = before.distance_to(point.pose);
        float length = point.curvature ? turn / point.curvature : point.backwards ? -chord : chord;
        const RoadPose there = Nav::follow(before, {point.curvature, length});
        CHECK((length < 0.f) == point.backwards && there.distance_to(point.pose) < .02f, "%s: %zu is %.3f off its arc", name.c_str(),
            i, there.distance_to(point.pose));
        CHECK(chord < 1.f, "%s: a piece of %.2f m", name.c_str(), chord);
    }
}

struct Drive
{
    RoadPose end;
    float seconds;
    float aside; // the farthest it was from the line
    u32 touched;
    bool is_there;
};

// A vehicle that rolls as its wheels say and takes a while to turn them and to gain speed.
Drive drive(const Vehicle& vehicle, std::vector<RoadPoint> line, const std::function<bool(const RoadPose&)>& is_free_at)
{
    constexpr float dt = .02f;
    Nav::set_speeds(vehicle, line);
    Drive result{.end = line.front().pose};
    float speed = 0.f, steer = 0.f;
    u32 point = 0;
    for (u32 step = 0; step < 30000 && !result.is_there; ++step, result.seconds += dt)
    {
        const Nav::Driving driving =
            Nav::drive_along(vehicle, line, point, result.end, speed, Nav::curvature_of(vehicle, steer));
        result.is_there = driving.is_there;
        result.aside = std::max(result.aside, std::abs(driving.aside));
        const ControlIntent intent = Nav::pedals(vehicle, driving, speed);
        CHECK(intent.throttle >= 0.f && intent.throttle <= 1.f && intent.brake >= 0.f && intent.brake <= 1.f && std::abs(intent.steer) <= 1.f);
        if (intent.is_held(ControlIntent::Handbrake))
            speed = 0.f;
        speed += dt * intent.throttle * (speed < 0.f ? vehicle.slows_down : vehicle.speeds_up);
        speed -= dt * intent.brake * (speed > 0.f ? vehicle.slows_down : vehicle.speeds_up);
        steer += std::clamp(intent.steer - steer, -dt * 2.f / vehicle.wheels, dt * 2.f / vehicle.wheels);
        result.end = Nav::follow(result.end, {Nav::curvature_of(vehicle, steer), speed * dt});
        result.touched += !is_free_at(result.end);
    }
    return result;
}

float length_of(const std::vector<RoadPoint>& line)
{
    float length = 0.f;
    for (size_t i = 1; i < line.size(); ++i)
        length += line[i].pose.distance_to(line[i - 1].pose);
    return length;
}
} // namespace

// ---- Turns ----

TEST(nav_road, every_way_by_arcs_leads_there)
{
    tests::Random random{71};
    for (u32 i = 0; i < 4000; ++i)
    {
        const float radius = random(2.f, 12.f), reach = radius * (i % 4 ? 6.f : 1.f);
        const RoadPose from{random(-50.f, 50.f), random(-50.f, 50.f), random(-PI, PI)};
        const RoadPose to{from.x + random(-reach, reach), from.z + random(-reach, reach), random(-PI, PI)};
        Nav::AllTurns all;
        Nav::turns_between(from, to, radius, all);
        CHECK(!all.empty(), "no way at all");
        const Nav::TurnsTaste length_alone{.backwards = 1.f, .change = 0.f};
        float shortest = flt_max;
        for (const Nav::Turns& turns : all)
        {
            RoadPose pose = from;
            for (const Nav::Turn& turn : turns)
            {
                CHECK(std::abs(turn.curvature) * radius < 1.001f);
                pose = Nav::follow(pose, turn);
            }
            CHECK(pose.distance_to(to) < radius * .005f && std::abs(Nav::turned(pose.heading, to.heading)) < .005f, "%.4f m and %.4f off",
                pose.distance_to(to), Nav::turned(pose.heading, to.heading));
            shortest = std::min(shortest, Nav::cost_of(turns, length_alone));
        }
        CHECK(shortest > from.distance_to(to) - .01f, "%.3f m to a place %.3f m away", shortest, from.distance_to(to));
        CHECK_NEAR(shortest, Nav::cost_between(from, to, radius, length_alone), 1e-3f);
        // The way back is as long.
        CHECK_NEAR(shortest, Nav::cost_between(to, from, radius, length_alone), radius * .01f);
    }
}

TEST(nav_road, the_shortest_ways_are_the_known_ones)
{
    const Nav::TurnsTaste length_alone{.backwards = 1.f, .change = 0.f};
    const RoadPose here{0.f, 0.f, 0.f};
    CHECK_NEAR(Nav::cost_between(here, {20.f, 0.f, 0.f}, 5.f, length_alone), 20.f, .01f);
    CHECK_NEAR(Nav::cost_between(here, {-20.f, 0.f, 0.f}, 5.f, length_alone), 20.f, .01f);
    // A quarter of a circle, and to turn round on the spot three sixths of one.
    CHECK_NEAR(Nav::cost_between(here, {5.f, 5.f, PI_DIV_2}, 5.f, length_alone), 5.f * PI_DIV_2, .01f);
    CHECK_NEAR(Nav::cost_between(here, {0.f, 0.f, PI}, 5.f, length_alone), 5.f * PI, .02f);
    // It rather goes round than backwards all the way when that is dear.
    Nav::AllTurns all;
    Nav::turns_between(here, {-60.f, 0.f, 0.f}, 5.f, all);
    const auto cheapest = std::ranges::min_element(all, {}, [](const Nav::Turns& turns) { return Nav::cost_of(turns, {.backwards = 3.f}); });
    CHECK(std::ranges::any_of(*cheapest, [](const Nav::Turn& turn) { return turn.length > 20.f; }));
}

// ---- Room ----

TEST(nav_road, room_is_the_distance_to_what_stops_a_body)
{
    Blocks level(80);
    level.block(20, 20, 24, 30);
    level.block(50, 0, 51, 80);
    // Over it hangs what a car touches, over that what it goes under, and there lies what it goes over.
    level.plate(28.f, 14.f, .2f, 1.2f);
    level.plate(28.f, 28.f, .2f, 1.8f);
    level.plate(28.f, 42.f, .2f, .2f);
    level.plate(28.f, 42.f, .2f, 0.f);
    RoadSpace space(level.bounds(), Blocks::Side, level.count(), Car.body);
    const auto room = [&](const s32 x, const s32 z) {
        const u32 node = level.id(x, z, 0);
        std::optional<float> found = space.room(node, level.place_of(node));
        CHECK(found || make_wanted(space, level), "nothing is made of what was asked for");
        found = space.room(node, level.place_of(node));
        return found.value_or(-1.f);
    };
    constexpr float side = Blocks::Side, about = .03f;
    CHECK_NEAR(room(19, 25), side / 2.f, about);
    CHECK_NEAR(room(17, 25), side * 2.5f, about);
    // By the corner.
    CHECK_NEAR(room(18, 18), side * 1.5f * std::sqrt(2.f), about);
    CHECK_NEAR(room(10, 10), RoadSpace::Widest, about);
    CHECK_NEAR(room(0, 40), side / 2.f, about);
    CHECK_NEAR(room(49, 60), side / 2.f, about);
    CHECK(room(40, 20) < side / 2.f, "it goes through what hangs there: %.2f", room(40, 20));
    CHECK_NEAR(room(40, 23), 3.f * side - .35f, .2f);
    CHECK_NEAR(room(40, 40), RoadSpace::Widest, about);
    CHECK_NEAR(room(40, 60), RoadSpace::Widest, about);
}

TEST(nav_road, a_step_too_high_and_a_slope_too_steep_stop_it)
{
    Blocks level(40);
    for (s32 z = 0; z < 40; ++z)
        for (s32 x = 20; x < 40; ++x)
            level.at(x, z)[0] = z < 20 ? .2f : .5f;
    RoadSpace space(level.bounds(), Blocks::Side, level.count(), Car.body);
    std::vector<RoadNode> nodes = level.nodes(space.box_of(0));
    for (RoadNode& node : nodes)
        if (node.place.x < 3.f)
            node.normal.set(.8f, .6f, 0.f);
    space.adopt(0, space.make(0, nodes, {}));
    const auto room = [&](const s32 x, const s32 z) {
        const u32 node = level.id(x, z, 0);
        return space.room(node, level.place_of(node)).value_or(-1.f);
    };
    // The first tile alone is known.
    CHECK(room(35, 10) < 0.f && room(10, 10) >= 0.f);
    CHECK_NEAR(room(20, 10), RoadSpace::Widest, .03f);
    CHECK_NEAR(room(19, 25), Blocks::Side / 2.f, .03f);
    CHECK_NEAR(room(20, 25), Blocks::Side / 2.f, .03f);
    CHECK(room(2, 10) == 0.f && room(6, 10) > .3f && room(6, 10) < 1.5f, "%.2f and %.2f", room(2, 10), room(6, 10));
}

TEST(nav_road, changed_ground_has_another_room)
{
    Blocks level(80);
    RoadSpace space(level.bounds(), Blocks::Side, level.count(), Car.body);
    const u32 node = level.id(40, 40, 0);
    CHECK(!space.room(node, level.place_of(node)));
    CHECK(make_wanted(space, level) && !make_wanted(space, level), "a tile is made once");
    CHECK_NEAR(space.room(node, level.place_of(node)).value_or(-1.f), RoadSpace::Widest, .03f);
    const u32 changes = space.changes();
    level.block(42, 38, 44, 44);
    const Fbox2 block = Fbox2().set(42.f * .7f, 38.f * .7f, 44.f * .7f, 44.f * .7f);
    space.changed(block);
    CHECK_NEAR(space.room(node, level.place_of(node)).value_or(-1.f), RoadSpace::Widest, .03f, "it is known till the new one is");
    CHECK(make_wanted(space, level));
    CHECK_NEAR(space.room(node, level.place_of(node)).value_or(-1.f), 1.5f * Blocks::Side, .03f);
    CHECK(space.changes() != changes && !space.is_same(block, changes), "who has a way there learns of it");
    CHECK(space.is_same(Fbox2().set(1.f, 1.f, 3.f, 3.f), changes), "who has one elsewhere goes on");
}

// ---- Ways ----

TEST(nav_road, a_car_finds_its_way_among_blocks_and_drives_it)
{
    tests::Random random{72};
    u32 asked = 0, found = 0;
    for (u32 round = 0; round < 16; ++round)
    {
        const std::string name = "round " + std::to_string(round);
        Blocks level(round % 4 ? 90 : 200);
        for (u32 i = 0, blocks = round % 4 ? 26 : 120; i < blocks; ++i)
        {
            const s32 x = s32(random.below(u32(level.size))), z = s32(random.below(u32(level.size)));
            level.block(x, z, x + 2 + s32(random.below(8)), z + 2 + s32(random.below(8)));
        }
        const auto pose = [&] {
            for (;;)
            {
                const float end = float(level.size) * Blocks::Side - 3.f;
                const RoadPose pose{random(3.f, end), random(3.f, end), random(-PI, PI)};
                Vehicle wider = Car;
                wider.width += .8f;
                wider.length += .8f;
                wider.behind += .4f;
                if (is_free(level, wider, pose))
                    return pose;
            }
        };
        const RoadPose from = pose(), to = pose();
        const std::optional<float> heading = round % 3 ? std::optional(to.heading) : std::nullopt;
        RoadSpace space(level.bounds(), Blocks::Side, level.count(), Car.body);
        const Found way = find_way(space, level, level, Car, {from.x, 0.f, from.z}, from.heading, {to.x, 0.f, to.z}, heading);
        ++asked;
        if (way.outcome != Outcome::Found)
            continue;
        ++found;
        hold_together(Car, way.line, name);
        CHECK(way.line.front().pose.distance_to(from) < .001f, "%s: it begins elsewhere", name.c_str());
        CHECK(way.line.back().pose.distance_to(to) < 3.2f, "%s: it ends %.2f m away", name.c_str(), way.line.back().pose.distance_to(to));
        for (const RoadPoint& point : way.line)
            CHECK(is_free(level, Car, point.pose), "%s: it touches something at %.1f %.1f", name.c_str(), point.pose.x, point.pose.z);

        // The driver keeps to the line within about a hand's breadth.
        const Drive driven = drive(Car, way.line, [&](const RoadPose& at) { return is_free(level, Car, at, .1f); });
        CHECK(driven.is_there, "%s: it is not there after %.0f s", name.c_str(), driven.seconds);
        CHECK(!driven.touched, "%s: it touched something in %u steps", name.c_str(), driven.touched);
        CHECK(driven.aside < .3f, "%s: it was %.2f m off its line", name.c_str(), driven.aside);
        CHECK(driven.end.distance_to(way.line.back().pose) < .3f, "%s: it stands %.2f m from the end", name.c_str(),
            driven.end.distance_to(way.line.back().pose));
        CHECK(driven.seconds < 20.f + length_of(way.line), "%s: %.0f s for %.0f m", name.c_str(), driven.seconds, length_of(way.line));
    }
    CHECK(found * 10 >= asked * 8, "%u of %u ways are found", found, asked);
}

TEST(nav_road, it_turns_round_in_a_lane)
{
    // Eight metres wide, less than two radii of a car: it has to go to and fro.
    Blocks level(80);
    level.block(0, 0, 80, 34);
    level.block(0, 46, 80, 80);
    RoadSpace space(level.bounds(), Blocks::Side, level.count(), Car.body);
    const float middle = 39.5f * Blocks::Side;
    const Found way = find_way(space, level, level, Car, {20.f, 0.f, middle}, 0.f, {20.f, 0.f, middle}, PI);
    CHECK(way.outcome == Outcome::Found);
    if (way.outcome != Outcome::Found)
        return;
    hold_together(Car, way.line, "round");
    CHECK(std::ranges::any_of(way.line, &RoadPoint::backwards));
    CHECK(std::ranges::all_of(way.line, [&](const RoadPoint& point) { return is_free(level, Car, point.pose); }));
    CHECK(std::abs(Nav::turned(way.line.back().pose.heading, PI)) < .02f);
}

TEST(nav_road, no_way_leads_through_a_gap_too_narrow)
{
    for (const s32 gap : {2, 5})
    {
        Blocks level(80);
        level.block(40, 0, 43, 40);
        level.block(40, 40 + gap, 43, 80);
        RoadSpace space(level.bounds(), Blocks::Side, level.count(), Car.body);
        const Found way = find_way(space, level, level, Car, {10.f, 0.f, 20.f}, 0.f, {46.f, 0.f, 36.f}, std::nullopt);
        CHECK((way.outcome == Outcome::Found) == (gap == 5), "a gap of %.1f m", float(gap) * Blocks::Side);
    }
}

TEST(nav_road, it_goes_round_what_stands_on_the_road)
{
    Blocks level(100);
    RoadSpace space(level.bounds(), Blocks::Side, level.count(), Car.body);
    const Nav::RoadObstacle parked{{35.f, 0.f, 35.f}, 1.5f};
    const Found way = find_way(space, level, level, Car, {10.f, 0.f, 35.f}, 0.f, {60.f, 0.f, 35.f}, 0.f, {parked});
    CHECK(way.outcome == Outcome::Found);
    for (const RoadPoint& point : way.line)
    {
        const float x = parked.place.x - point.pose.x, z = parked.place.z - point.pose.z;
        const float ahead = x * point.pose.ahead_x() + z * point.pose.ahead_z() - (Car.length / 2.f - Car.behind);
        const float aside = z * point.pose.ahead_x() - x * point.pose.ahead_z();
        const float apart = std::hypot(std::max(std::abs(ahead) - Car.length / 2.f, 0.f), std::max(std::abs(aside) - Car.width / 2.f, 0.f));
        CHECK(apart > parked.radius, "it is %.2f m from its middle", apart);
    }
}

TEST(nav_road, a_bridge_is_gone_over_and_under)
{
    // A ramp up along x, a bridge over a lane along z, a ramp down.
    Blocks level(100);
    for (s32 x = 20; x < 80; ++x)
        for (s32 z = 46; z < 56; ++z)
        {
            const float y = x < 40 ? float(x - 19) * .2f : x < 60 ? 4.2f : float(80 - x) * .2f;
            if (x >= 40 && x < 60)
                level.at(x, z) = {0.f, y};
            else
                level.at(x, z) = {y, std::nullopt};
        }
    RoadSpace space(level.bounds(), Blocks::Side, level.count(), Car.body);
    const float middle = 50.5f * Blocks::Side;
    const Found over = find_way(space, level, level, Car, {40.f * .7f, 3.8f, middle}, 0.f, {60.f, 0.f, middle}, std::nullopt);
    CHECK(over.outcome == Outcome::Found);
    CHECK(!over.line.empty() && over.line[over.line.size() / 4].y > 3.f, "it begins on the bridge");
    const Found under = find_way(space, level, level, Car, {35.f, 0.f, 10.f}, PI_DIV_2, {35.f, 0.f, 60.f}, std::nullopt);
    CHECK(under.outcome == Outcome::Found);
    CHECK(std::ranges::all_of(under.line, [](const RoadPoint& point) { return point.y < .5f; }), "it keeps under the bridge");
}

// ---- The driver ----

TEST(nav_road, the_wheel_and_the_pedals_say_what_the_driver_wants)
{
    for (const float curvature : {-1.f / Car.turn, -.05f, 0.f, .1f, 1.f / Car.turn})
    {
        const ControlIntent intent = Nav::pedals(Car, {.curvature = curvature, .speed = 5.f}, 0.f);
        CHECK(intent.steer * curvature <= 0.f, "the wheel turns to the right, the arc to the left");
        CHECK_NEAR(Nav::curvature_of(Car, intent.steer), curvature, 1e-4f);
        CHECK(intent.throttle > 0.f && intent.brake == 0.f);
    }
    CHECK(Nav::pedals(Car, {.speed = 2.f}, 6.f).brake > 0.f);
    CHECK(Nav::pedals(Car, {.speed = -2.f}, 0.f).brake > 0.f, "backwards it goes by the brake");
    CHECK(Nav::pedals(Car, {.speed = -1.f}, -2.f).throttle > 0.f);
    CHECK(Nav::pedals(Car, {}, 0.f).is_held(ControlIntent::Handbrake));
}

TEST(nav_road, it_is_no_faster_than_it_can_stop)
{
    CHECK(Nav::speed_within(Car, 0.f) == 0.f && Nav::speed_within(Car, -5.f) == 0.f);
    constexpr float dt = .01f;
    for (float metres = 1.f; metres < 120.f; metres *= 1.7f)
    {
        // For half a second he does nothing, and then he brakes.
        float speed = Nav::speed_within(Car, metres), gone = speed * .5f;
        for (; speed > 0.f; speed -= Car.slows_down * dt)
            gone += speed * dt;
        CHECK(gone < metres && gone > metres * .5f, "%.1f m of %.1f", gone, metres);
    }
}

// The way to a second goal goes on from the end of the way to the first, and the vehicle does not stop between them.
TEST(nav_road, it_goes_by_a_place_on_its_way)
{
    Blocks level(160);
    level.block(60, 60, 100, 100);
    RoadSpace space(level.bounds(), Blocks::Side, level.count(), Car.body);
    const Fvector from{10.f, 0.f, 10.f}, first{70.f, 0.f, 12.f}, second{78.f, 0.f, 70.f};
    Found way = find_way(space, level, level, Car, from, 0.f, first, PI_DIV_4);
    CHECK(way.outcome == Outcome::Found);
    const size_t end = way.line.size() - 1;
    const RoadPose there = way.line.back().pose;
    const Found leg = find_way(space, level, level, Car, {there.x, 0.f, there.z}, there.heading, second, std::nullopt);
    CHECK(leg.outcome == Outcome::Found);
    way.line.insert(way.line.end(), leg.line.begin() + 1, leg.line.end());
    hold_together(Car, way.line, "both");
    Nav::set_speeds(Car, way.line);
    CHECK(way.line[end].speed > .5f, "%.1f m/s", way.line[end].speed);
    const Drive driven = drive(Car, way.line, [&](const RoadPose& at) { return is_free(level, Car, at, .1f); });
    CHECK(driven.is_there && !driven.touched);
}

// ---- The levels of the game ----

// Wherever a way leads the body has the room it was told of, and the level's own triangles agree.
TEST(nav_road, the_levels_of_the_game_are_driven_over)
{
    if (!tests::mount_game())
        return;
    tests::LevelMaterials materials;
    if (!materials.load())
        return tests::skip("the game has no materials");
    for (const char* name : {"l01_escape", "zaton"})
    {
        nav::Level* level = nav::open_level(name);
        GameRoads game;
        if (!level || !game.collision.load(name, materials))
            continue;
        game.graph = &level->graph();
        const CLevelGraph::CHeader& header = game.graph->header();
        RoadSpace space(header.box(), header.cell_size(), header.vertex_count(), Car.body);
        tests::Random random{73};

        // Places with room for a car: somebody has parked there.
        const auto place = [&] {
            for (;;)
            {
                const u32 node = random.below(header.vertex_count());
                const Fvector at = game.floor.place_of(node);
                if (!space.room(node, at))
                    make_wanted(space, game);
                if (space.room(node, at).value_or(0.f) > 3.5f)
                    return node;
            }
        };
        u32 asked = 0, found = 0, sections = 0, inside = 0, poses = 0;
        double ms = 0., longest = 0.;
        float metres = 0.f;
        while (asked < 8)
        {
            const Fvector from = game.floor.place_of(place()), to = game.floor.place_of(place());
            if (from.distance_to(to) < 40.f || from.distance_to(to) > 300.f)
                continue;
            ++asked;
            const Found way = find_way(space, game, game.floor, Car, from, random(-PI, PI), to, std::nullopt);
            ms += way.ms;
            longest = std::max(longest, way.longest);
            if (way.outcome != Outcome::Found)
                continue;
            ++found;
            sections += way.sections;
            metres += length_of(way.line);
            hold_together(Car, way.line, name);
            for (const RoadPoint& point : way.line)
            {
                // A line along the middle of the body, well over the step and under the top, meets nothing.
                const Fvector ahead{point.pose.ahead_x(), 0.f, point.pose.ahead_z()};
                const auto over_ground = [&](const float distance) {
                    const Fvector at = Fvector().mad(point.place(), ahead, distance);
                    const u32 node = game.floor.node_under({at.x, at.y + 1.f, at.z});
                    return Fvector{at.x, (node != Nav::Floor::None ? game.floor.height(node, at) : at.y) + 1.f, at.z};
                };
                const Fvector back = over_ground(-Car.behind), front = over_ground(Car.length - Car.behind);
                const float length = back.distance_to(front);
                ++poses;
                CDB::COLLIDER ray;
                ray.ray_query(0, &game.collision.model, back, Fvector().sub(front, back).div(length), length);
                inside += std::ranges::any_of(*ray.r_get(), [&](const CDB::RESULT& face) {
                    return !(game.collision.flags_of(face.face.material) &
                        (SGameMtl::flPassable | SGameMtl::flLiquid | SGameMtl::flActorObstacle));
                });
            }
        }
        std::printf("    %s: %u of %u ways, %.0f m in %u sections, %.1f ms, the longest slice %.2f ms, %u tiles\n", name, found,
            asked, metres, sections, ms, longest, space.known());
        CHECK(found, "%s: nothing leads anywhere", name);
        // Over a rise the line cuts into the ground.
        CHECK(inside * 50 <= poses, "%s: %u of %u poses are inside of something", name, inside, poses);
    }
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The air of a level (xrNav/Air*.h): what is solid in it, what a line meets, the ways through it and how a flyer keeps to
// them. The levels are boxes.
#include "xrCore/xrCore.h"

#include "check.h"

#include "xrNav/AirPilot.h"
#include "xrNav/AirSearch.h"

#include <cstdio>
#include <memory>
#include <vector>

namespace
{
using Nav::AirColumn, Nav::AirSpace, Nav::AirTriangle, Nav::Outcome;
using Sight = AirSpace::Sight;

struct BoxedAir
{
    std::vector<AirTriangle> faces;
    std::unique_ptr<AirSpace> space;

    BoxedAir(const Fvector& low, const Fvector& high, const Nav::AirBody& body, const size_t room = Nav::AnyRoom)
    {
        Fbox level;
        level.set(low, high);
        space = std::make_unique<AirSpace>(level, body, room);
        box({low.x, low.y, low.z}, {high.x, 0.f, high.z}); // the ground
    }

    void box(const Fvector& low, const Fvector& high)
    {
        const auto corner = [&](const u32 i) {
            return Fvector{i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z};
        };
        constexpr u32 sides[6][4]{{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
        for (const auto& [a, b, c, d] : sides)
        {
            faces.push_back({corner(a), corner(b), corner(c)});
            faces.push_back({corner(a), corner(c), corner(d)});
        }
    }

    // Makes what has been asked for. False: nothing has.
    bool make()
    {
        xr_vector<u32> wanted;
        space->take_wanted(wanted);
        for (const u32 column : wanted)
        {
            const Fbox around = space->box_of(column);
            std::vector<AirTriangle> inside;
            for (const AirTriangle& face : faces)
            {
                Fbox bounds;
                bounds.invalidate();
                for (const Fvector& place : face)
                    bounds.modify(place);
                if (bounds.intersect(around))
                    inside.push_back(face);
            }
            space->adopt(column, space->make(column, inside));
        }
        return !wanted.empty();
    }

    Sight look(const Fvector& from, const Fvector& to)
    {
        Sight sight = space->look(from, to);
        while (sight == Sight::Unknown && make())
            sight = space->look(from, to);
        return sight;
    }

    Outcome find(const Fvector& from, const Fvector& to, xr_vector<Nav::PathPoint>& line)
    {
        Nav::AirSearch search;
        search.begin(*space, from, to, 5.f);
        Outcome outcome = search.go_on();
        for (u32 slice = 0; outcome == Outcome::More && slice < 1000; ++slice)
        {
            make();
            outcome = search.go_on();
        }
        line = search.line();
        return outcome;
    }

    bool is_clear(const xr_vector<Nav::PathPoint>& line)
    {
        for (size_t i = 1; i < line.size(); ++i)
            if (look(line[i - 1].position, line[i].position) != Sight::Clear)
                return false;
        return true;
    }
};

// A wall across the level: a high one with a window in it, or a low one without.
constexpr Fvector WindowLow{-1.f, 5.f, 10.f}, WindowHigh{1.f, 11.f, 17.f};
void put_wall(BoxedAir& air, const bool window)
{
    if (!window)
        return air.box({-.5f, 0.f, -80.f}, {.5f, 30.f, 80.f});
    air.box({-.5f, 0.f, -80.f}, {.5f, 100.f, WindowLow.z});
    air.box({-.5f, 0.f, WindowHigh.z}, {.5f, 100.f, 80.f});
    air.box({-.5f, 0.f, WindowLow.z}, {.5f, WindowLow.y, WindowHigh.z});
    air.box({-.5f, WindowHigh.y, WindowLow.z}, {.5f, 100.f, WindowHigh.z});
}

// Where a line crosses the wall.
Fvector crossing(const xr_vector<Nav::PathPoint>& line)
{
    for (size_t i = 1; i < line.size(); ++i)
        if (const Fvector &a = line[i - 1].position, &b = line[i].position; (a.x < 0.f) != (b.x < 0.f))
            return Fvector().lerp(a, b, a.x / (a.x - b.x));
    return {};
}

constexpr Fvector Low{-80.f, -1.f, -80.f}, High{80.f, 100.f, 80.f};
constexpr Nav::AirBody Bird{.5f, .25f};
} // namespace

TEST(nav_air, a_column_answers_for_every_voxel)
{
    constexpr u32 side = AirColumn::Side, height = 2 * side;
    tests::Random random{71};
    std::vector<u64> rows(height * side);
    const auto is_solid = [&](u32 x, u32 y, u32 z) { return (rows[y * side + z] >> x & 1) != 0; };
    // Cubes of eight, each empty, solid or a mixture; a whole block of the lower ones is solid.
    for (u32 y = 0; y < height; y += 8)
        for (u32 z = 0; z < side; z += 8)
            for (u32 x = 0; x < side; x += 8)
                for (u32 row = 0, kind = y < 32 ? 1 : random.below(3); row < 64; ++row)
                {
                    const u64 bits = kind == 0 ? 0 : kind == 1 ? 255 : random.below(256);
                    rows[(y + row / 8) * side + z + row % 8] |= bits << x;
                }

    const AirColumn column(rows);
    u32 wrong = 0, uneven = 0;
    for (u32 y = 0; y < height; ++y)
        for (u32 z = 0; z < side; ++z)
            for (u32 x = 0; x < side; ++x)
            {
                const AirColumn::Cell cell = column.cell(x, y, z);
                wrong += cell.solid != is_solid(x, y, z);
                const u32 low = ~(cell.size - 1);
                uneven += is_solid((x & low) + random.below(cell.size), (y & low) + random.below(cell.size),
                              (z & low) + random.below(cell.size)) != cell.solid;
            }
    CHECK(wrong == 0, "%u", wrong);
    CHECK(uneven == 0, "%u", uneven);
    CHECK(column.cell(5, 5, 5).size >= 32 && column.cell(5, 5, 5).solid);
}

TEST(nav_air, a_face_leaves_no_hole)
{
    constexpr u32 side = AirColumn::Side;
    tests::Random random{72};
    for (u32 round = 0; round < 60; ++round)
    {
        // Small ones, large ones, and some that stand upright or lie flat.
        const float size = random(1.f, 60.f);
        const Fvector middle{random(0.f, 64.f), random(5.f, 60.f), random(0.f, 64.f)};
        AirTriangle face;
        for (Fvector& place : face)
            place.set(middle.x + random(-size, size), middle.y + random(-size, size), middle.z + random(-size, size));
        if (const u32 flat = random.below(6); flat < 3)
            face[0][flat] = face[1][flat] = face[2][flat];

        Nav::AirCast cast(side, {.5f, .5f, .5f});
        cast.add(face);
        const std::unique_ptr<const AirColumn> column = cast.finish();
        u32 holes = 0;
        for (u32 i = 0; i < 2000; ++i)
        {
            float u = random(0.f, 1.f), v = random(0.f, 1.f);
            if (u + v > 1.f)
                u = 1.f - u, v = 1.f - v;
            Fvector at = Fvector().lerp(face[0], face[1], u);
            at.mad(Fvector().sub(face[2], face[0]), v);
            if (at.x >= 0.f && at.y >= 0.f && at.z >= 0.f && at.x < 64.f && at.y < 64.f && at.z < 64.f)
                holes += !column->cell(u32(at.x), u32(at.y), u32(at.z)).solid;
        }
        CHECK(holes == 0, "%u in the face %u", holes, round);
    }
}

TEST(nav_air, a_voxel_is_solid_when_the_body_in_it_touches)
{
    // An upright plate at x = 32, over the ground.
    Nav::AirCast cast(64, {3.f, 1.f, 3.f});
    cast.add({Fvector{32.f, 20.f, -100.f}, Fvector{32.f, 20.f, 200.f}, Fvector{32.f, 200.f, 50.f}});
    cast.add({Fvector{-100.f, .5f, -100.f}, Fvector{200.f, .5f, -100.f}, Fvector{32.f, .5f, 300.f}});
    const std::unique_ptr<const AirColumn> column = cast.finish();
    for (u32 x = 0; x < 64; ++x)
    {
        CHECK(column->cell(x, 25, 50).solid == (x >= 29 && x <= 34), "%u", x);
        CHECK(column->cell(x, 0, 50).solid && column->cell(x, 1, 50).solid && !column->cell(x, 2, 50).solid, "%u", x);
    }
    CHECK(!column->cell(32, 18, 50).solid && column->cell(32, 19, 50).solid);
}

TEST(nav_air, a_line_meets_what_a_walk_along_it_meets)
{
    BoxedAir air({-60.f, -1.f, -60.f}, {60.f, 60.f, 60.f}, Bird);
    tests::Random random{73};
    for (u32 i = 0; i < 120; ++i)
    {
        const Fvector low{random(-60.f, 50.f), random(0.f, 50.f), random(-60.f, 50.f)};
        air.box(low, {low.x + random(1.f, 12.f), low.y + random(1.f, 12.f), low.z + random(1.f, 12.f)});
    }
    const AirSpace& space = *air.space;
    const auto is_solid = [&](const Fvector& at) {
        s32 voxel[3];
        for (u32 axis = 0; axis < 3; ++axis)
        {
            if (at[axis] < 0.f || at[axis] >= float(space.size(axis)))
                return false;
            voxel[axis] = space.voxel_of(at, axis);
        }
        std::optional<AirColumn::Cell> cell = space.cell(voxel);
        if (!cell && air.make())
            cell = space.cell(voxel);
        return cell->solid;
    };

    u32 blocked = 0, missed = 0, imagined = 0;
    for (u32 i = 0; i < 300; ++i)
    {
        // Some of them begin and end beyond the level.
        const Fvector from{random(-110.f, 110.f), random(0.f, 110.f), random(-110.f, 110.f)};
        Fvector to{random(-110.f, 110.f), random(0.f, 110.f), random(-110.f, 110.f)};
        if (i % 5 == 0)
            to.y = from.y;
        if (i % 7 == 0)
            to.z = from.z;
        const Sight sight = air.look(from, to);
        CHECK(sight != Sight::Unknown);
        blocked += sight == Sight::Blocked;

        const Fvector begin = space.to_grid(from), end = space.to_grid(to);
        bool met = false, touched = false;
        for (u32 step = 0; step <= 12000 && !met; ++step)
        {
            const Fvector at = Fvector().lerp(begin, end, float(step) / 12000.f);
            met = is_solid(at);
            // By a corner it may go between two of the places.
            for (u32 side = 0; side < 8 && sight == Sight::Blocked && !touched; ++side)
                touched = is_solid({at.x + (side & 1 ? .05f : -.05f), at.y + (side & 2 ? .05f : -.05f),
                    at.z + (side & 4 ? .05f : -.05f)});
        }
        missed += met && sight != Sight::Blocked;
        imagined += sight == Sight::Blocked && !met && !touched;
    }
    CHECK(blocked > 20 && blocked < 280, "%u", blocked);
    CHECK(missed == 0, "%u", missed);
    CHECK(imagined == 0, "%u", imagined);
}

TEST(nav_air, what_nobody_looked_at_is_unknown)
{
    BoxedAir air(Low, High, Bird);
    CHECK(air.space->look({-30.f, 7.f, 0.f}, {30.f, 7.f, 0.f}) == Sight::Unknown);
    CHECK(air.space->known() == 0);

    Nav::AirSearch search;
    search.begin(*air.space, {-30.f, 7.f, 0.f}, {30.f, 7.f, 0.f}, 5.f);
    CHECK(search.go_on() == Outcome::More);
    CHECK(search.go_on() == Outcome::More);
    CHECK(air.make());
    CHECK(!air.make());
    CHECK(air.space->look({-30.f, 7.f, 0.f}, {30.f, 7.f, 0.f}) == Sight::Clear);
    CHECK(search.go_on() == Outcome::Found && search.line().empty(), "nothing stands between");
    CHECK(air.space->look({-30.f, 7.f, 0.f}, {30.f, -.5f, 0.f}) == Sight::Blocked);
}

TEST(nav_air, a_way_leads_through_the_window)
{
    BoxedAir air(Low, High, Bird);
    put_wall(air, true);
    const Fvector from{-30.f, 7.f, -10.f}, to{30.f, 7.f, -10.f};
    xr_vector<Nav::PathPoint> line;
    CHECK(air.look(from, to) == Sight::Blocked);
    CHECK(air.find(from, to, line) == Outcome::Found && line.size() > 2);
    if (line.size() < 3)
        return;
    CHECK(line.front().position.similar(from, .01f) && line.back().position.similar(to, .01f));
    CHECK(air.is_clear(line));
    const Fvector at = crossing(line);
    CHECK(at.y > WindowLow.y && at.y < WindowHigh.y && at.z > WindowLow.z && at.z < WindowHigh.z, "%f %f", at.y, at.z);
    // Drawn tight: by the near side of the window and no longer than that takes.
    CHECK(Nav::length_from(line, 0) < 80.f, "%f", Nav::length_from(line, 0));
}

TEST(nav_air, without_a_window_a_way_leads_over_the_wall)
{
    BoxedAir air(Low, High, Bird);
    put_wall(air, false);
    xr_vector<Nav::PathPoint> line;
    CHECK(air.find({-30.f, 7.f, -10.f}, {30.f, 7.f, -10.f}, line) == Outcome::Found && line.size() > 2);
    CHECK(air.is_clear(line));
    const Fvector at = crossing(line);
    CHECK(at.y > 30.f && at.y < 40.f, "%f", at.y);
}

TEST(nav_air, no_way_leads_out_of_a_closed_room)
{
    BoxedAir air(Low, High, Bird);
    air.box({-20.f, 0.f, -20.f}, {-19.f, 20.f, 20.f});
    air.box({19.f, 0.f, -20.f}, {20.f, 20.f, 20.f});
    air.box({-20.f, 0.f, -20.f}, {20.f, 20.f, -19.f});
    air.box({-20.f, 0.f, 19.f}, {20.f, 20.f, 20.f});
    air.box({-20.f, 19.f, -20.f}, {20.f, 20.f, 20.f});
    xr_vector<Nav::PathPoint> line;
    CHECK(air.find({0.f, 7.f, 0.f}, {50.f, 7.f, 0.f}, line) == Outcome::NoWay && line.empty());
    CHECK(air.find({0.f, 7.f, 0.f}, {10.f, 12.f, 5.f}, line) == Outcome::Found && line.empty());
}

TEST(nav_air, a_way_may_begin_and_end_on_the_ground)
{
    BoxedAir air(Low, High, Bird);
    const Fvector from{-40.f, 0.f, 3.f}, to{40.f, 0.f, 3.f};
    xr_vector<Nav::PathPoint> line;
    CHECK(air.find(from, to, line) == Outcome::Found && line.size() > 2);
    if (line.size() < 3)
        return;
    CHECK(line.front().position.similar(from, .01f) && line.back().position.similar(to, .01f));
    for (size_t i = 1; i + 1 < line.size(); ++i)
        CHECK(line[i].position.y > .2f && line[i].position.y < 10.f, "%f", line[i].position.y);
    // Down to the ground by a slope there is nothing to go round.
    CHECK(air.find({-40.f, 30.f, 3.f}, to, line) == Outcome::Found && line.empty());
}

TEST(nav_air, changed_ground_is_looked_at_again)
{
    BoxedAir air(Low, High, Bird);
    put_wall(air, true);
    const Fvector middle{0.f, 8.f, 13.5f}, from{-30.f, 8.f, 13.5f}, to{30.f, 8.f, 13.5f};
    CHECK(air.look(from, to) == Sight::Clear && air.look({0.f, 30.f, 0.f}, middle) == Sight::Blocked);
    const u32 known = air.space->known();
    CHECK(air.space->changes() == 0);

    air.box(WindowLow, WindowHigh);
    Fbox changed;
    changed.set(WindowLow, WindowHigh);
    air.space->changed(changed);
    CHECK(air.space->look(from, to) == Sight::Clear, "until it is made again it is what it was");
    CHECK(air.make());
    CHECK(air.space->changes() > 0 && air.space->known() == known);
    CHECK(air.space->look(from, to) == Sight::Blocked);
    CHECK(!air.make());
    CHECK(!air.space->is_same(changed, 0));
    changed.set(from, Fvector{-20.f, 8.f, 13.5f});
    CHECK(air.space->is_same(changed, 0), "who flies elsewhere hears nothing of it");
}

TEST(nav_air, what_nobody_flies_through_goes)
{
    BoxedAir roomy(Low, High, Bird), air(Low, High, Bird, 1);
    for (BoxedAir* level : {&roomy, &air})
        put_wall(*level, false);
    const Fvector from{-60.f, 7.f, -10.f}, to{60.f, 7.f, 20.f};
    xr_vector<Nav::PathPoint> line, there;
    // A way needs more than there is room for: it is found all the same.
    CHECK(roomy.find(from, to, line) == Outcome::Found && roomy.is_clear(line));
    CHECK(air.find(from, to, there) == Outcome::Found && roomy.is_clear(there));
    const u32 known = roomy.space->known();
    for (const float z : {-70.f, 8.f, 70.f})
        for (u32 i = 0; i < 2; ++i)
        {
            air.make();
            air.look({-70.f, 60.f, z}, {-60.f, 60.f, z});
        }
    CHECK(air.space->known() < 4 && air.space->known() < known, "%u of %u", air.space->known(), known);
}

TEST(nav_air, a_body_keeps_to_its_line)
{
    BoxedAir air(Low, High, Bird);
    put_wall(air, true);
    const Fvector to{30.f, 7.f, -10.f};
    Fvector at{-30.f, 7.f, -10.f};
    xr_vector<Nav::PathPoint> line;
    CHECK(air.find(at, to, line) == Outcome::Found && line.size() > 2);
    if (line.size() < 3)
        return;
    u32 point = 0, steps = 0;
    for (; steps < 400 && at.distance_to(to) > .3f; ++steps)
    {
        const Nav::Aim aim = Nav::aim_along(*air.space, line, at, point, 6.f);
        CHECK(aim.left >= at.distance_to(to) - .01f && aim.left < 85.f, "%f", aim.left);
        const Fvector next = Fvector().mad(at, Fvector().sub(aim.place, at).normalize_safe(), .25f);
        CHECK(air.look(at, next) == Sight::Clear);
        at = next;
    }
    CHECK(steps < 350, "%u", steps);
}

TEST(nav_air, two_flyers_pass_each_other)
{
    BoxedAir air(Low, High, Bird);
    constexpr float speed = 10.f, step = .05f;
    const Fvector goals[2]{{40.f, 20.f, 0.f}, {-40.f, 20.f, 0.f}};
    Nav::Traveller flyers[2]{{goals[1], {speed, 0.f, 0.f}, 2.f}, {goals[0], {-speed, 0.f, 0.f}, 2.f}};
    const Fvector alone = Nav::evade(*air.space, flyers[0], goals[0], {});
    CHECK(alone.x == goals[0].x && alone.y == goals[0].y && alone.z == goals[0].z, "nobody changes nothing");

    float nearest = flt_max;
    u32 steps = 0;
    for (; steps < 400 && (flyers[0].position.distance_to(goals[0]) > 1.f || flyers[1].position.distance_to(goals[1]) > 1.f); ++steps)
    {
        const Nav::Traveller before[2]{flyers[0], flyers[1]};
        for (u32 i = 0; i < 2; ++i)
        {
            if (before[i].position.distance_to(goals[i]) <= 1.f)
                continue;
            const Fvector aim = Nav::evade(*air.space, before[i], goals[i], {&before[1 - i], 1});
            flyers[i].velocity.sub(aim, before[i].position).normalize_safe().mul(speed);
            flyers[i].position.mad(flyers[i].velocity, step);
        }
        nearest = std::min(nearest, flyers[0].position.distance_to(flyers[1].position));
    }
    CHECK(nearest > 3.6f, "%f", nearest);
    CHECK(steps < 200, "%u", steps);
}

// What a column and a way cost, over ground as rough as a level's.
TEST(nav_air_bench, a_field_of_towers)
{
    BoxedAir air({-250.f, -1.f, -250.f}, {250.f, 80.f, 250.f}, {8.75f, 2.25f});
    tests::Random random{74};
    for (u32 i = 0; i < 400; ++i)
    {
        const Fvector low{random(-250.f, 230.f), 0.f, random(-250.f, 230.f)};
        air.box(low, {low.x + random(2.f, 15.f), random(5.f, 70.f), low.z + random(2.f, 15.f)});
    }
    air.space->look({-250.f, 40.f, -250.f}, {250.f, 40.f, 250.f});
    const tests::Stopwatch making;
    air.make();
    printf("%u columns, %.2f ms each, %zu KB\n", air.space->known(), making.ms() / std::max(air.space->known(), 1u),
        air.space->memory() >> 10);

    u32 found = 0, points = 0;
    double searching = 0.;
    for (u32 pass = 0; pass < 2; ++pass)
    {
        tests::Random places{75};
        const tests::Stopwatch watch;
        for (u32 i = 0; i < 50; ++i)
        {
            xr_vector<Nav::PathPoint> line;
            found += air.find({places(-240.f, 240.f), 20.f, places(-240.f, 240.f)}, {places(-240.f, 240.f), 20.f, places(-240.f, 240.f)}, line) ==
                Outcome::Found;
            points += u32(line.size());
        }
        // The first time the air is made on the way.
        searching = watch.ms() / 50.;
    }
    printf("%u ways of 100, %u points, %.3f ms each\n", found, points, searching);
}

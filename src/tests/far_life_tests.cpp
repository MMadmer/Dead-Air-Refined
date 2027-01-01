// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The life beyond the online radius: where the figures of far squads are, who of them is asked about, and what is read.
#include "check.h"
#include "drawn_floor.h"

#include "xrCrowd/FarSquads.h"

#include <cmath>
#include <map>

using namespace crowd::far_life;
using tests::DrawnFloor;

namespace
{
// Nothing goes back to who is read.
static_assert(std::is_same_v<decltype(&Source::discover), u32 (Source::*)(u16&, u32, std::span<u16>) const>);
static_assert(std::is_same_v<decltype(&Source::read), bool (Source::*)(u16, Report&) const>);
static_assert(std::is_same_v<decltype(&Source::members), u32 (Source::*)(u16, std::span<Member>) const>);
static_assert(std::is_same_v<decltype(&Source::look), Look (Source::*)(u16) const>);

std::vector<std::string> field(const int width, const int height) { return std::vector<std::string>(height, std::string(width, '.')); }

// A wall across the whole of it with a gap at one end.
std::vector<std::string> walled()
{
    std::vector<std::string> rows = field(60, 30);
    for (int z = 0; z < 26; ++z)
        rows[z][30] = '#';
    return rows;
}

// A simulation written by hand.
struct Simulated final : Source
{
    std::map<u16, Report> squads;
    std::map<u16, Fvector> appears; // of the members of one; else they do where it is
    float yaw = 1;
    mutable u32 looked_at = 0, read_squads = 0, read_members = 0;

    u32 discover(u16& after, const u32 most, const std::span<u16> found) const override
    {
        u32 count = 0, looked = 0;
        auto next = after == no_one ? squads.begin() : squads.upper_bound(after);
        for (; next != squads.end() && looked < most; ++next, ++looked)
        {
            after = next->first;
            if (next->second.is_here)
                found[count++] = next->first;
        }
        if (next == squads.end())
            after = no_one;
        looked_at += looked;
        return count;
    }
    bool read(const u16 id, Report& report) const override
    {
        ++read_squads;
        const auto squad = squads.find(id);
        if (squad == squads.end())
            return false;
        report = squad->second;
        return true;
    }
    u32 members(const u16 id, const std::span<Member> found) const override
    {
        const Report& squad = squads.at(id);
        const auto place = appears.find(id);
        for (u32 i = 0; i < squad.members; ++i, ++read_members)
            found[i] = {u16(id * 100 + i), Pastime::Stands, place != appears.end() ? place->second : squad.leg.at, squad.leg.at_node, yaw};
        return squad.members;
    }
    u16 squad_of(const u16 member) const override { return squads.contains(member / 100) ? u16(member / 100) : no_one; }
    Look look(u16) const override { return {}; }
};

struct Life
{
    DrawnFloor floor;
    crowd::Ways ways;
    Squads squads{ways};
    Simulated source;
    Reading reading;
    Player player;
    Fvector eye{5000, 0, 0};

    explicit Life(std::vector<std::string> rows) : floor(std::move(rows)) { ways.stand_on(&floor); }

    Leg leg(const Fvector& at, const Fvector& to, const float pace) const
    {
        return {at, to, floor.node_under(at), floor.node_under(to), at.distance_to_xz(to), 0, pace};
    }
    void add(const u16 id, const u8 members, const Leg& leg) { source.squads[id] = {id, members, Kind::Person, true, false, leg}; }
    void tick(const float dt)
    {
        for (auto& [id, squad] : source.squads)
            squad.leg.walked = std::min(squad.leg.walked + squad.leg.pace * dt, squad.leg.length);
        ways.finish_growing();
        player.go_on(eye, 225, dt);
        squads.begin(dt, player);
        reading.go_on(source, squads);
        for (Squad& squad : squads.all())
        {
            squads.go_on(squad, dt);
            for (Walker& walker : squad.all())
                if (!walker.is_placed)
                    squads.place(squad, walker);
            squads.walk(squad, dt);
        }
        ways.begin_to_grow();
    }
    void run(const float seconds, const float dt = 1 / 60.f)
    {
        for (float at = 0; at < seconds; at += dt)
            tick(dt);
    }
    const Squad& squad(const u16 id) { return *squads.find(id); }
};
} // namespace

// A way goes round a wall and stays on the ground, and the way back is the same one.
TEST(far_life, routes)
{
    const DrawnFloor floor(walled());
    crowd::Ways ways;
    ways.stand_on(&floor);
    Routes routes(ways);
    const Fvector a{2.3f, 0, 2.3f}, b{27.2f, 0, 3.1f};
    const u32 at_a = floor.node_under(a), at_b = floor.node_under(b);
    CHECK(!routes.find(a, at_a, b, at_b));
    const auto grow = [&] {
        ways.finish_growing();
        routes.go_on();
        ways.begin_to_grow();
    };
    for (u32 tick = 0; tick < 20; ++tick)
        grow();
    const RoutePtr there = routes.find(a, at_a, b, at_b), back = routes.find(b, at_b, a, at_a);
    CHECK(there && back && !there->is_none());
    if (!there || !back)
        return;
    CHECK(there->length() > 30 && there->length() < 40, "%f", there->length());
    CHECK_NEAR(there->length(), back->length(), 0.01f);
    u32 off_the_ground = 0, apart = 0;
    for (float far = 0; far <= there->length(); far += 0.25f)
    {
        const Route::Spot spot = there->at(far);
        off_the_ground += floor.node_under(spot.place) == Nav::Floor::None;
        apart += spot.place.distance_to(back->at(back->length() - far).place) > 0.02f;
        CHECK_NEAR(spot.way.magnitude(), 1, 0.001f);
    }
    CHECK(!off_the_ground && !apart, "%u off the ground, %u apart", off_the_ground, apart);
    CHECK(there->at(-5).place.distance_to_xz(a) < 0.001f && there->at(1000).place.distance_to_xz(b) < 0.001f);

    // Nodes of another floor are none of this one.
    CHECK(routes.find(a, at_a, b, 1000000)->is_none());

    std::vector<std::string> closed = field(40, 20);
    for (std::string& row : closed)
        row[20] = '#';
    const DrawnFloor halves(closed);
    ways.stand_on(&halves);
    routes.clear();
    RoutePtr none;
    for (u32 tick = 0; tick < 20; ++tick)
    {
        none = routes.find(a, halves.node_under(a), {15, 0, 3}, halves.node_under({15, 0, 3}));
        grow();
    }
    CHECK(none && none->is_none());
}

// One who is found in the middle of a leg stays there while his way is looked for.
TEST(far_life, found_on_the_way)
{
    Life life(field(200, 20));
    Leg leg = life.leg({5, 0.5f, 5}, {65, 6.5f, 5}, 1.5f);
    leg.walked = 40;
    life.add(7, 3, leg);
    float least = 1000;
    for (u32 tick = 0; tick < 120; ++tick)
    {
        life.tick(1 / 60.f);
        least = std::min(least, life.squad(7).along);
    }
    CHECK(least > 35, "%f", least);
}

// The figures get to a point when the simulation does, whatever the frames are, and rest there.
TEST(far_life, pace)
{
    for (const float frames : {30.f, 60.f, 144.f})
    {
        const float dt = 1 / frames;
        Life life(field(200, 20));
        const Fvector a{5, 0.5f, 5}, b{65, 6.5f, 5};
        life.add(7, 3, life.leg(a, b, 1.5f));
        life.run(20, dt);
        CHECK_NEAR(life.squad(7).along, 30, 4, "at %.0f", frames);
        CHECK_NEAR(life.squad(7).walkers[0].speed, 1.5f, 0.35f, "at %.0f", frames);
        life.run(20, dt);
        CHECK_NEAR(life.squad(7).along, 60, 3, "at %.0f", frames);

        const float along = life.squad(7).along;
        const Fvector place = life.squad(7).walkers[0].place;
        life.tick(0);
        CHECK(life.squad(7).along == along && life.squad(7).walkers[0].place.distance_to(place) == 0);

        // It is there, in a place of its own beside the point.
        const Fvector end{67, 6.7f, 7};
        life.add(7, 3, life.leg(b, b, 0));
        life.source.appears[7] = end;
        life.run(20, dt);
        for (const Walker& walker : life.squad(7).all())
        {
            CHECK(walker.is_placed && walker.place.distance_to_xz(end) < 2.2f, "%f off", walker.place.distance_to_xz(end));
            CHECK_NEAR(std::remainder(walker.yaw - 1, 6.283185f), 0, 0.01f);
            CHECK_NEAR(walker.speed, 0, 0.01f);
        }
        CHECK(life.squad(7).jumps == 1);
    }
}

// Legs follow one another without a stop, and nobody walks through the wall between them.
TEST(far_life, legs)
{
    Life life(walled());
    const Fvector points[]{{3, 0.3f, 3}, {12, 1.2f, 4}, {25, 2.5f, 4}};
    life.add(1, 4, life.leg(points[0], points[1], 1.2f));
    u32 stopped = 0, in_the_wall = 0;
    for (float at = 0; at < 60; at += 1 / 60.f)
    {
        life.tick(1 / 60.f);
        const Leg& leg = life.source.squads.at(1).leg;
        if (leg.walked >= leg.length && leg.to_node == life.floor.node_under(points[1]))
            life.add(1, 4, life.leg(points[1], points[2], 1.2f));
        const Walker& first = life.squad(1).walkers[0];
        stopped += at > 2 && at < 18 && first.speed < 0.5f;
        for (const Walker& walker : life.squad(1).all())
            in_the_wall += walker.is_placed && life.floor.node_under(walker.place) == Nav::Floor::None;
    }
    CHECK(!stopped && !in_the_wall, "%u ticks stopped, %u in the wall", stopped, in_the_wall);
    CHECK(life.squad(1).jumps == 1);
    CHECK(life.squad(1).walkers[0].place.distance_to_xz(points[2]) < 6, "%f off", life.squad(1).walkers[0].place.distance_to_xz(points[2]));
}

// Whoever comes nearer finds everybody at the place where he becomes real.
TEST(far_life, forecast)
{
    for (const float speed : {1.5f, 5.f, 10.f})
    {
        Life life(field(400, 20));
        const Fvector a{5, 0.5f, 5}, b{195, 19.5f, 5};
        life.eye.set(-400, 0, 5);
        life.add(3, 3, life.leg(a, b, 1.2f));
        for (; life.eye.distance_to(a) > 225; life.eye.x += speed / 60)
            life.tick(1 / 60.f);
        for (const Walker& walker : life.squad(3).all())
        {
            CHECK(walker.place.distance_to_xz(a) < 0.95f, "%f off at %.1f m/s", walker.place.distance_to_xz(a), speed);
            if (speed < 10)
                CHECK_NEAR(std::remainder(walker.yaw - life.source.yaw, 6.283185f), 0, 0.1f, "at %.1f m/s", speed);
        }
        CHECK(life.squad(3).jumps == 1);
    }
    // One who stays away does not call them back.
    Life life(field(400, 20));
    life.eye.set(-700, 0, 5);
    life.add(3, 3, life.leg({5, 0.5f, 5}, {195, 19.5f, 5}, 1.2f));
    life.run(60);
    CHECK(life.squad(3).along > 60, "%f", life.squad(3).along);
}

// A script that puts a squad somewhere else is believed at once; a few steps are walked.
TEST(far_life, jumps)
{
    Life life(field(400, 40));
    life.add(5, 2, life.leg({10, 1, 5}, {10, 1, 5}, 0));
    life.run(3);
    CHECK(life.squad(5).jumps == 1);
    life.add(5, 2, life.leg({13, 1.3f, 5}, {13, 1.3f, 5}, 0));
    life.run(0.5f);
    CHECK(life.squad(5).jumps == 1 && life.squad(5).walkers[0].place.x < 12.5f);
    life.run(10);
    CHECK_NEAR(life.squad(5).walkers[0].place.x, 13, 0.5f);
    life.add(5, 2, life.leg({150, 15, 5}, {150, 15, 5}, 0));
    life.run(0.5f);
    CHECK(life.squad(5).jumps == 2);
    CHECK_NEAR(life.squad(5).walkers[0].place.x, 150, 0.5f);

    life.source.squads.at(5).is_here = false;
    life.run(0.1f);
    CHECK(!life.squads.find(5));
}

// One who has just stopped being an object goes on from where he stood.
TEST(far_life, comes_back)
{
    Life life(field(400, 40));
    life.add(6, 1, life.leg({100, 10, 5}, {100, 10, 5}, 0));
    life.run(1);
    Squad& squad = *life.squads.find(6);
    CHECK(squad.count == 1);
    Walker& walker = squad.walkers[0];
    const Fvector stood{104, 10.4f, 7};
    CHECK(life.squads.place_at(squad, walker, stood, 1.2f));
    CHECK(walker.is_placed && walker.place.similar(stood) && walker.yaw == 1.2f && walker.speed == 0);
    CHECK(squad.box.contains(stood));
    life.tick(1 / 60.f);
    CHECK_NEAR(life.squad(6).walkers[0].place.distance_to_xz(stood), 0, 0.1f);
    life.run(15);
    CHECK_NEAR(life.squad(6).walkers[0].place.distance_to_xz(life.squad(6).walkers[0].member.appears), 0, 0.5f);

    CHECK(!life.squads.place_at(squad, walker, {-500, 0, -500}, 0));
}

TEST(far_life, handover)
{
    CHECK(handed_over(0) == 0 && handed_over(g_far_manners->handover) == 1 && handed_over(100) == 1);
    CHECK_NEAR(handed_over(g_far_manners->handover / 2), 0.5f, 0.001f);
}

TEST(far_life, sight)
{
    Verdict verdict;
    verdict.look(true, 10);
    CHECK(verdict.shows(10) && verdict.shows(10.6f) && !verdict.shows(10.8f)); // unknown until it is asked
    verdict.asked_at = 10.5f; // and something was in the way
    verdict.look(false, 10.9f);
    CHECK(!verdict.shows(10.9f));
    verdict.look(true, 11);
    CHECK(!verdict.shows(11));
    verdict.seen_until = 11.5f + g_far_sight->grace;
    CHECK(verdict.shows(12.1f) && !verdict.shows(12.3f));

    Rays rays;
    for (u32 i = 0; i < 40; ++i)
    {
        Verdict known;
        if (i % 2)
            known.asked_at = float(100 - i);
        rays.ask(i, known, {float(i), 0, 200});
    }
    const std::span<Rays::Ray> chosen = rays.choose({0, 2, 0});
    CHECK(chosen.size() == Rays::most);
    for (const Rays::Ray& ray : chosen)
        CHECK(ray.target % 2 == 0 && ray.to.y > 2.9f && ray.range > 198 && ray.range < 204);
    CHECK(rays.choose({0, 2, 0}).empty());
}

TEST(far_life, rules)
{
    CHECK(is_torch_hour(0) && is_torch_hour(5) && !is_torch_hour(5.1f) && !is_torch_hour(12) && is_torch_hour(19) && is_torch_hour(23.9f));
    FarFire fire;
    u32 dark = 0;
    while (!fire.burns(true, false, 0.5f))
        ++dark;
    CHECK(dark == 9);
    CHECK(!fire.burns(true, true, 0.5f) && !fire.burns(true, false, 0.5f) && !fire.burns(false, false, 100));

    for (int quality = 1; quality < 4; ++quality)
        CHECK(limits(quality).figures > limits(quality - 1).figures && limits(quality).farthest > limits(quality - 1).farthest);
    CHECK(limits(-1).figures == limits(0).figures && limits(9).figures == limits(3).figures);

    const Look man{.walk = 1.1f, .stride = 2.5f, .run = 3}, dog{.walk = 1.2f, .run = 4};
    CHECK(gait(man, 0, Gait::Walks).kind == Gait::Stands);
    CHECK(gait(man, 1.1f, Gait::Stands).kind == Gait::Walks);
    CHECK_NEAR(gait(man, 1.1f, Gait::Stands).rate, 1, 0.001f);
    CHECK(gait(man, 2.2f, Gait::Walks).kind == Gait::Strides);
    CHECK(gait(man, 4, Gait::Walks).kind == Gait::Runs && gait(man, 4, Gait::Walks).rate < 1.36f);
    CHECK(gait(man, 2.9f, Gait::Strides).kind == Gait::Strides && gait(man, 2.9f, Gait::Runs).kind == Gait::Runs);
    CHECK(gait(dog, 1.1f, Gait::Stands).kind == Gait::Walks && gait(dog, 3, Gait::Walks).kind == Gait::Runs);
    CHECK(gait({}, 3, Gait::Stands).kind == Gait::Stands);

    CHECK_NEAR(facing(1), 1, 0.001f);
    CHECK_NEAR(facing(-1), 0.05f, 0.001f);
    CHECK(facing(0.3f) > facing(0) && facing(0) > facing(-0.2f));
    for (u32 i = 0; i < 100; ++i)
        CHECK(lot(i, 1) >= 0 && lot(i, 1) < 1 && lot(i, 1) == lot(i, 1));
}

// However many there are in the world, a frame looks at a few.
TEST(far_life, reading)
{
    Life life(field(200, 20));
    const Fvector at{5, 0.5f, 5};
    for (u16 id = 1; id <= 500; ++id)
    {
        life.add(id, 4, life.leg(at, at, 0));
        life.source.squads.at(id).is_here = id % 5 == 0;
    }
    life.reading.all(life.source, life.squads);
    CHECK(life.squads.all().size() == 100 && life.source.read_members == 0);
    for (u32 tick = 0; tick < 200; ++tick)
    {
        life.source.looked_at = life.source.read_squads = life.source.read_members = 0;
        life.squads.begin(1 / 60.f, life.player);
        life.reading.go_on(life.source, life.squads);
        CHECK(life.source.looked_at <= Reading::most_looked_at && life.source.read_squads <= g_far_reading->squads);
        CHECK(life.source.read_members <= g_far_reading->members);
    }
    u32 unread = 0;
    for (const Squad& squad : life.squads.all())
        unread += squad.count != 4;
    CHECK(!unread, "%u", unread);

    // What the simulation does not know any more is forgotten.
    life.source.squads.clear();
    for (u32 tick = 0; tick < 20; ++tick)
        life.reading.go_on(life.source, life.squads);
    CHECK(life.squads.all().empty());
}

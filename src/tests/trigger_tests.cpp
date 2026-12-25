// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Who is inside of the volumes that listen (xrGame/object/triggers/TriggerWorld.h): the order they hear of it in, what a frame
// is too long for, things and volumes that go, and a crowd against asking everybody about everything.
#include "xrCore/xrCore.h"

#include "xrGame/object/triggers/TriggerWorld.h"

#include "check.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <utility>

namespace
{
// The world never looks into a thing: any address does for one. The id of a thing is its number.
IGameObject* thing(const u16 id) { return reinterpret_cast<IGameObject*>((size_t(id) + 1) * 16); }
u16 id_of(const IGameObject* object) { return u16(reinterpret_cast<size_t>(object) / 16 - 1); }

struct Crowd final : TriggerWorld::Things
{
    struct One
    {
        Fsphere ball;
        bool there{};
    };
    xr_vector<One> all;
    mutable size_t asked_around{};

    explicit Crowd(const u16 count) : all(count)
    {
        for (u16 id = 0; id < count; ++id)
            g_objects.enter(id, thing(id));
    }
    ~Crowd()
    {
        for (u16 id = 0; id < all.size(); ++id)
            g_objects.leave(id);
    }

    bool ball_of(IGameObject* object, Fsphere& ball) const override
    {
        ball = all[id_of(object)].ball;
        return all[id_of(object)].there;
    }
    void around(const Fsphere& ball, xr_vector<ObjectHandle>& found) const override
    {
        ++asked_around;
        for (u16 id = u16(all.size()); id-- > 0;) // the order of a search means nothing
            if (all[id].there && all[id].ball.P.distance_to(ball.P) <= all[id].ball.R + ball.R)
                found.push_back(g_objects.handle(id, thing(id)));
    }

    void put(TriggerWorld& world, const u16 id, const Fvector& place, const float radius = 0.5f)
    {
        One& one = all[id];
        const Fsphere from = one.there ? one.ball : Fsphere{place, radius};
        one = {{place, radius}, true};
        world.moved(g_objects.handle(id, thing(id)), from);
    }
};

xr_string heard;

struct Listener final : TriggerVolume
{
    u16 id{};
    Volume shape;
    Fmatrix place{Fidentity};
    int refused{-1}; // the thing it does not take
    std::function<void()> answer;

    explicit Listener(const u16 number, const Fvector& at = {0.f, 0.f, 0.f}) : id(number) { place.c = at; }
    static std::unique_ptr<Listener> ball(const u16 number, const Fvector& at, const float radius)
    {
        auto made = std::make_unique<Listener>(number, at);
        made->shape.add(Volume::Part(Fsphere{{0.f, 0.f, 0.f}, radius}));
        return made;
    }
    static std::unique_ptr<Listener> box(const u16 number, const Fvector& at, const Fvector& size)
    {
        auto made = std::make_unique<Listener>(number, at);
        Fmatrix cube;
        cube.scale(size);
        made->shape.add(Volume::Part(cube));
        return made;
    }

    void look(TriggerWorld& world) { world.look(*this, id, shape, place); }
    xr_vector<u16> inside() const
    {
        xr_vector<u16> ids;
        for (const IGameObject* visitor : visitors())
            ids.push_back(id_of(visitor));
        return ids;
    }

    bool takes(IGameObject* object) override { return id_of(object) != refused; }
    void entered(IGameObject* object) override { hear("+", object); }
    void left(IGameObject* object) override { hear("-", object); }

    void hear(pcstr sign, const IGameObject* object)
    {
        string32 line;
        xr_sprintf(line, "%u%s%u ", id, sign, id_of(object));
        heard += line;
        if (answer)
            answer();
    }
};

xr_string told(TriggerWorld& world)
{
    heard.clear();
    world.settle();
    return heard;
}
} // namespace

TEST(trigger, volumes_hear_in_the_order_of_their_ids_and_of_arrivals_first)
{
    Crowd crowd(8);
    TriggerWorld world(crowd);
    const auto late = Listener::ball(9, {0.f, 0.f, 0.f}, 3.f);
    const auto early = Listener::ball(4, {1.f, 0.f, 0.f}, 3.f);
    crowd.put(world, 5, {0.f, 0.f, 0.f});
    crowd.put(world, 2, {1.f, 0.f, 0.f});
    late->look(world);
    early->look(world);
    CHECK(told(world) == "4+2 4+5 9+2 9+5 ");
    CHECK(told(world).empty());

    crowd.put(world, 2, {60.f, 0.f, 0.f});
    crowd.put(world, 7, {0.f, 1.f, 0.f});
    CHECK(told(world) == "4+7 4-2 9+7 9-2 ");
    CHECK(early->inside() == xr_vector<u16>({5, 7}));
}

TEST(trigger, a_thing_that_runs_through_within_a_frame_comes_and_goes)
{
    Crowd crowd(3);
    TriggerWorld world(crowd);
    const auto wall = Listener::box(1, {0.f, 0.f, 0.f}, {0.2f, 10.f, 10.f});
    wall->look(world);
    crowd.put(world, 0, {-1.f, 0.f, 0.f}, 0.05f);
    crowd.put(world, 1, {-1.f, 0.f, 0.f}, 0.05f);
    crowd.put(world, 2, {-1.f, 20.f, 0.f}, 0.05f);
    CHECK(told(world).empty());

    crowd.put(world, 0, {1.f, 0.f, 0.f}, 0.05f); // through it
    crowd.put(world, 1, {30.f, 0.f, 0.f}, 0.05f); // put beyond it
    crowd.put(world, 2, {1.f, 20.f, 0.f}, 0.05f); // past it
    CHECK(told(world) == "1+0 1-0 ");
    CHECK(wall->visitors().empty());
    CHECK(told(world).empty());
}

TEST(trigger, a_volume_asks_again_whom_it_takes_when_it_looks)
{
    Crowd crowd(2);
    TriggerWorld world(crowd);
    const auto zone = Listener::ball(1, {0.f, 0.f, 0.f}, 2.f);
    zone->refused = 1;
    zone->look(world);
    crowd.put(world, 0, {0.f, 0.f, 0.f});
    crowd.put(world, 1, {0.f, 0.f, 0.f});
    CHECK(told(world) == "1+0 ");

    const size_t searches = crowd.asked_around;
    zone->refused = 0;
    CHECK(told(world).empty());
    zone->look(world);
    CHECK(told(world) == "1+1 1-0 ");

    // One that cannot be met any more says nothing of it.
    crowd.all[1].there = false;
    zone->look(world);
    CHECK(told(world) == "1-1 ");
    CHECK(crowd.asked_around == searches, "a volume at rest searched");
}

TEST(trigger, who_creeps_in_is_found_by_the_next_look)
{
    Crowd crowd(1);
    TriggerWorld world(crowd);
    const auto zone = Listener::ball(1, {0.f, 0.f, 0.f}, 2.f);
    zone->look(world);
    crowd.put(world, 0, {2.6f, 0.f, 0.f});
    CHECK(told(world).empty());

    // Too little for the level to be told of it.
    crowd.all[0].ball.P.x = 2.4f;
    zone->look(world);
    CHECK(told(world) == "1+0 ");
    crowd.all[0].ball.P.x = 2.6f;
    zone->look(world);
    CHECK(told(world) == "1-0 ");
}

TEST(trigger, a_volume_that_moves_takes_in_what_it_comes_to)
{
    Crowd crowd(2);
    TriggerWorld world(crowd);
    const auto zone = Listener::ball(1, {0.f, 0.f, 0.f}, 2.f);
    crowd.put(world, 0, {0.f, 0.f, 0.f});
    crowd.put(world, 1, {50.f, 0.f, 0.f});
    zone->look(world);
    CHECK(told(world) == "1+0 ");
    zone->place.c = {50.f, 0.f, 1.f};
    zone->look(world);
    CHECK(told(world) == "1+1 1-0 ");
}

TEST(trigger, a_volume_on_its_way_is_seldom_looked_around)
{
    Crowd crowd(3);
    TriggerWorld world(crowd);
    const auto zone = Listener::ball(1, {0.f, 0.f, 0.f}, 1.f);
    crowd.put(world, 0, {5.f, 0.f, 0.f}); // on its way
    crowd.put(world, 1, {90.f, 0.f, 0.f});
    crowd.put(world, 2, {5.f, 0.f, 8.f}); // beside it
    zone->look(world);
    CHECK(told(world).empty());

    const auto go_to = [&](const float x) {
        zone->place.c.x = x;
        zone->look(world);
        return told(world);
    };
    const size_t searches = crowd.asked_around;
    xr_string on_the_way;
    for (int step = 1; step <= 100; ++step)
    {
        // It comes to rest ahead of the volume, between two searches.
        if (step == 50)
            crowd.put(world, 1, {7.5f, 0.f, 0.f});
        on_the_way += go_to(float(step) * 0.1f);
    }
    CHECK(on_the_way == "1+0 1+1 1-0 1-1 ", "%s", on_the_way.c_str());
    CHECK(crowd.asked_around - searches <= 5, "%zu", crowd.asked_around - searches);
}

TEST(trigger, a_thing_that_is_destroyed_leaves_once)
{
    Crowd crowd(2);
    TriggerWorld world(crowd);
    const auto zone = Listener::ball(1, {0.f, 0.f, 0.f}, 2.f);
    zone->look(world);
    crowd.put(world, 0, {0.f, 0.f, 0.f});
    crowd.put(world, 1, {0.f, 0.f, 0.f});
    CHECK(told(world) == "1+0 1+1 ");

    heard.clear();
    crowd.put(world, 0, {0.5f, 0.f, 0.f});
    g_objects.tell(0, thing(0));
    CHECK(heard == "1-0 ");
    g_objects.leave(0);
    zone->look(world);
    CHECK(told(world).empty());
    CHECK(zone->inside() == xr_vector<u16>({1}));

    // Another one under the id is nobody the volume knows.
    g_objects.enter(0, thing(0));
    crowd.put(world, 0, {0.f, 0.f, 0.f});
    CHECK(told(world) == "1+0 ");
}

TEST(trigger, a_volume_may_stop_or_go_while_it_is_told)
{
    Crowd crowd(3);
    TriggerWorld world(crowd);
    const auto stops = Listener::ball(1, {0.f, 0.f, 0.f}, 2.f);
    auto goes = Listener::ball(2, {0.f, 0.f, 0.f}, 2.f);
    const auto stays = Listener::ball(3, {0.f, 0.f, 0.f}, 2.f);
    for (const auto& zone : {stops.get(), goes.get(), stays.get()})
        zone->look(world);
    for (u16 id = 0; id < 3; ++id)
        crowd.put(world, id, {0.f, 0.f, 0.f});
    stops->answer = [&] {
        stops->stop_watching();
        goes.reset();
    };
    CHECK(told(world) == "1+0 3+0 3+1 3+2 ");
    CHECK(!stops->watches() && stops->visitors().empty() && stays->watches());

    // It begins anew.
    stops->answer = {};
    stops->look(world);
    CHECK(told(world) == "1+0 1+1 1+2 ");
}

TEST(trigger, what_a_volume_answers_with_is_told_the_next_time)
{
    Crowd crowd(2);
    TriggerWorld world(crowd);
    const auto zone = Listener::ball(1, {0.f, 0.f, 0.f}, 2.f);
    zone->look(world);
    crowd.put(world, 0, {0.f, 0.f, 0.f});
    bool answered = false;
    zone->answer = [&] {
        if (std::exchange(answered, true))
            return;
        crowd.put(world, 1, {0.f, 0.f, 0.f});
        crowd.put(world, 0, {90.f, 0.f, 0.f});
    };
    // Where the first one is by the end of the telling is asked then.
    CHECK(told(world) == "1+0 1-0 ");
    CHECK(told(world) == "1+1 ");
}

TEST(trigger, a_crowd_is_where_asking_everybody_finds_it)
{
    constexpr u16 people = 40;
    tests::Random random;
    Crowd crowd(people);
    TriggerWorld world(crowd);
    xr_vector<std::unique_ptr<Listener>> zones;
    for (u16 id = 0; id < 37; ++id)
    {
        const Fvector at{random(-30.f, 30.f), random(-3.f, 3.f), random(-30.f, 30.f)};
        zones.push_back(id % 2 ? Listener::ball(id, at, random(1.f, 6.f))
                               : Listener::box(id, at, {random(1.f, 9.f), random(1.f, 9.f), random(1.f, 9.f)}));
        zones.back()->place.setHPB(random(0.f, 6.f), 0.f, 0.f);
        zones.back()->place.c = at;
        zones.back()->look(world);
    }

    size_t differ = 0;
    for (int frame = 0; frame < 2000; ++frame)
    {
        for (int moves = 0; moves < 6; ++moves)
        {
            const u16 id = u16(random.below(people));
            Crowd::One& one = crowd.all[id];
            const bool jumps = !one.there || random.below(10) == 0;
            const float reach = jumps ? 30.f : 0.5f;
            Fvector to = jumps ? Fvector{0.f, 0.f, 0.f} : one.ball.P;
            to.add(Fvector{random(-reach, reach), random(-reach, reach) * 0.1f, random(-reach, reach)});
            crowd.put(world, id, to, random(0.1f, 1.f));
        }
        if (Listener& zone = *zones[random.below(unsigned(zones.size()))]; random.below(4) == 0)
        {
            if (zone.watches() && random.below(3) == 0)
                zone.stop_watching();
            else
            {
                zone.place.c.add(Fvector{random(-3.f, 3.f), 0.f, random(-3.f, 3.f)});
                zone.look(world);
            }
        }
        world.settle();

        for (const auto& zone : zones)
        {
            xr_vector<u16> ids = zone->inside(), expected;
            std::ranges::sort(ids);
            for (u16 id = 0; id < people && zone->watches(); ++id)
            {
                const Fsphere& ball = crowd.all[id].ball;
                if (crowd.all[id].there && zone->shape.touches({Volume::to_space_of(zone->place, ball.P), ball.R}))
                    expected.push_back(id);
            }
            differ += ids != expected;
        }
    }
    CHECK(!differ, "%zu lists of 74000", differ);
}

// What a frame costs by the number of volumes: people who walk among them and a few volumes that go about. The search around
// a volume is a walk over everybody here, not the game's index.
TEST(trigger_bench, a_frame_of_a_level)
{
    constexpr u16 people = 120;
    constexpr u32 frames = 2000, on_the_way = 10;
    constexpr float side = 150.f;
    for (const u32 count : {50u, 200u, 800u})
    {
        tests::Random random;
        const auto somewhere = [&] { return Fvector{random(-side, side), 0.f, random(-side, side)}; };
        Crowd crowd(people);
        TriggerWorld world(crowd);
        xr_vector<std::unique_ptr<Listener>> zones;
        for (u32 id = 0; id < count; ++id)
        {
            const Fvector at = somewhere();
            zones.push_back(Listener::ball(u16(id), at, random(2.f, 12.f)));
            zones.back()->look(world);
        }
        xr_vector<Fvector> steps(people);
        for (u16 id = 0; id < people; ++id)
        {
            crowd.put(world, id, somewhere());
            steps[id].setHP(random(0.f, PI_MUL_2), 0.f).mul(0.05f);
        }
        told(world);

        double moving = 0., looking = 0., telling = 0.;
        size_t events = 0;
        for (u32 frame = 0; frame < frames; ++frame)
        {
            const tests::Stopwatch by_people;
            for (u16 id = 0; id < people; ++id)
            {
                const Fvector& at = crowd.all[id].ball.P;
                if (_abs(at.x) > side || _abs(at.z) > side)
                    steps[id].invert();
                crowd.put(world, id, Fvector().add(at, steps[id]));
            }
            moving += by_people.ms();
            const tests::Stopwatch by_volumes;
            for (u32 id = 0; id < on_the_way; ++id)
            {
                zones[id]->place.c.add(steps[id]);
                zones[id]->look(world);
            }
            looking += by_volumes.ms();
            const tests::Stopwatch by_events;
            events += size_t(std::ranges::count(told(world), ' '));
            telling += by_events.ms();
        }
        CHECK(events, "nobody met a volume");
        const auto of_a_frame = [](const double ms) { return ms * 1000. / frames; };
        printf("        %3u volumes: %u who walk %.1f us a frame, %u volumes on their way %.1f us, settled in %.1f us; %zu came or left\n",
            count, u32(people), of_a_frame(moving), on_the_way, of_a_frame(looking), of_a_frame(telling), events);
    }
}

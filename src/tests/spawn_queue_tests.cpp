// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Whose turn it is to become an object of the level: the nearest first, whole, and not without its assets for a while.
#include "xrCore/xrCore.h"

#include "xrGame/alife/spawn_queue.h"

#include "check.h"

#include <map>
#include <string>

namespace
{
constexpr u16 nobody = SpawnQueue::Nobody;

// A world of entities by one-letter names, and the queue they wait in.
struct World
{
    struct Known
    {
        float distance;
        u16 holder{ nobody };
        u16 squad{ nobody };
        bool ready{ true };
        bool there{ true };
    };

    SpawnQueue queue;
    std::map<char, Known> entities;

    void add(char name, const Known& known, u32 now = 0)
    {
        entities[name] = known;
        queue.Add({ u16(name), false, 1 }, {}, now);
    }

    void arrange(u32 now)
    {
        const auto look = [this](const SpawnNotice& spawn, SpawnQueue::Asked&, SpawnQueue::Entity& entity)
        {
            const Known& known = entities.at(char(spawn.id));
            entity = { { known.distance, 0.f, 0.f }, known.holder, known.squad, known.ready };
            return known.there;
        };
        queue.Arrange(look, Fvector{ 0.f, 0.f, 0.f }, now);
    }

    static std::string names(std::span<const SpawnNotice> unit)
    {
        std::string names;
        for (const SpawnNotice& spawn : unit)
            names += char(spawn.id);
        return names;
    }

    // The units in the order of their turns, as they are now.
    std::string order(u32 now)
    {
        arrange(now);
        std::string order;
        for (std::string unit = names(queue.Next()); !unit.empty(); unit = names(queue.Next()))
            order += order.empty() ? unit : ' ' + unit;
        return order;
    }
};
} // namespace

TEST(spawn_queue, the_nearest_goes_first)
{
    World world;
    world.add('a', { 90.f });
    world.add('b', { 10.f });
    world.add('c', { 50.f });
    CHECK(world.order(0) == "b c a");
    CHECK(world.queue.Empty());
}

TEST(spawn_queue, a_holder_goes_with_all_he_holds)
{
    World world;
    world.add('x', { 1.f, u16('w') }); // a scope on a weapon in his hands, all announced before him
    world.add('w', { 2.f, u16('h') });
    world.add('n', { 40.f });
    world.add('h', { 30.f });
    world.add('m', { 3.f, u16('h') });
    CHECK(world.order(0) == "hwmx n");

    // One whose holder is an object already goes alone; two who hold one another do not hold the queue.
    world.add('i', { 5.f, u16('z') });
    world.add('p', { 6.f, u16('q') });
    world.add('q', { 7.f, u16('p') });
    CHECK(world.order(0) == "i p q");
}

TEST(spawn_queue, a_squad_goes_one_after_another)
{
    World world;
    world.add('a', { 100.f, nobody, 7 });
    world.add('b', { 60.f });
    world.add('c', { 20.f, nobody, 7 });
    world.add('d', { 80.f, nobody, 7 });
    CHECK(world.order(0) == "a c d b");
}

TEST(spawn_queue, waiting_brings_one_nearer)
{
    World world;
    world.add('f', { 150.f }, 0);
    world.add('n', { 60.f }, 2000);
    CHECK(world.order(2000) == "f n");
    world.add('f', { 150.f }, 1900);
    world.add('n', { 60.f }, 2000);
    CHECK(world.order(2000) == "n f");
}

TEST(spawn_queue, a_unit_waits_for_its_assets_but_not_for_ever)
{
    World world;
    world.add('h', { 10.f });
    world.add('w', { 0.f, u16('h'), nobody, false });
    world.add('n', { 40.f });
    CHECK(world.order(0) == "n");
    CHECK(world.order(g_spawn_pace->patience - 1).empty());
    CHECK(world.queue.Awaits('h') && world.queue.Awaits('w') && !world.queue.Awaits('n'));
    world.entities['w'].ready = true;
    CHECK(world.order(1) == "hw");

    world.add('u', { 10.f, nobody, nobody, false }, 1000);
    CHECK(world.order(1000 + g_spawn_pace->patience) == "u");
}

TEST(spawn_queue, one_can_be_made_before_its_turn_and_one_that_is_gone_is_not_made)
{
    World world;
    world.add('h', { 90.f, nobody, nobody, false });
    world.add('w', { 0.f, u16('h') });
    world.add('n', { 10.f });
    world.add('g', { 5.f });
    world.entities['g'].there = false;
    world.arrange(0);
    CHECK(!world.queue.Awaits('g'));
    CHECK(World::names(world.queue.UnitOf('w')) == "hw");
    CHECK(world.queue.UnitOf('w').empty());

    // Announced again: it waits once, from then on.
    world.add('n', { 10.f, nobody, nobody, false }, 500);
    CHECK(world.order(600).empty());
    CHECK(world.order(500 + g_spawn_pace->patience) == "n");
    CHECK(world.queue.Empty());
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a level is kept in (xrNav/TileStore.h): which tiles are made, who hears that one is another and which go. When the
// way to a place is looked for again (xrNav/Pursuit.h), and what is known of the places a driver goes to
// (xrNav/DriveGoals.h).
#include "xrCore/xrCore.h"

#include "check.h"

#include "xrNav/DriveGoals.h"
#include "xrNav/TileStore.h"

#include <vector>

namespace
{
using Nav::Outcome, Nav::Pursuit;

using IntTiles = Nav::TileStore<int>;

// Asks for the first of them and makes them, a byte each.
void make_all(IntTiles& store, const u32 count, const int content)
{
    for (u32 i = 0; i < count; ++i)
        store.want(i);
    xr_vector<u32> tiles;
    store.take_wanted(tiles, count);
    for (const u32 tile : tiles)
        store.adopt(tile, content, 1);
}

std::vector<Nav::Agent*> goers_at_work;

class Goer final : public Nav::Agent
{
public:
    using Agent::Agent;

    Outcome next{Outcome::Found};

private:
    Outcome solve(bool) override { return next; }
    void answer(Outcome) override {}
};

Nav::Service::Workers who_works_for_goers()
{
    goers_at_work.clear();
    return {[](Nav::Agent& agent, const void*) { goers_at_work.push_back(&agent); },
        [](Nav::Agent& agent) { std::erase(goers_at_work, &agent); }};
}

void answer_goers(Nav::Service& service, const u32 now)
{
    std::vector<Nav::Agent*> agents;
    agents.swap(goers_at_work);
    for (Nav::Agent* agent : agents)
        agent->work();
    service.deliver(now);
}
} // namespace

TEST(nav, tiles_are_made_in_the_order_they_are_asked_for)
{
    IntTiles store(8, Nav::AnyRoom);
    for (const u32 tile : {5u, 3u, 5u, 1u})
        CHECK(!store.look(tile));
    xr_vector<u32> tiles;
    store.take_wanted(tiles, 2);
    CHECK(tiles == xr_vector<u32>({5, 3}));
    CHECK(!store.look(5) && !store.look(7), "a tile that is being made is not asked for again");
    store.take_wanted(tiles, 8);
    CHECK(tiles == xr_vector<u32>({1, 7}));
    store.adopt(5, 55, 10);
    CHECK(store.look(5) && *store.look(5) == 55 && store.known() == 1 && store.memory() == 10);
    CHECK(store.changes() == 0, "nobody went by what was not known");
}

TEST(nav, who_goes_by_a_tile_hears_that_it_is_another)
{
    IntTiles store(8, Nav::AnyRoom);
    make_all(store, 4, 1);
    const u32 before = store.changes();
    xr_vector<u32> tiles;

    store.changed(2);
    CHECK(store.changes() == before && *store.look(2) == 1, "it is what it was until it is made again");
    store.take_wanted(tiles, 8);
    CHECK(tiles == xr_vector<u32>({2}));
    // It changes once more while it is being made.
    store.changed(2);
    store.adopt(2, 2, 1);
    CHECK(!store.is_same(2, before) && store.is_same(1, before) && *store.look(2) == 2);
    store.take_wanted(tiles, 8);
    CHECK(tiles == xr_vector<u32>({2}), "and is made again");
    store.adopt(2, 3, 1);

    const u32 since = store.changes();
    store.changed(6);
    CHECK(!store.is_same(6, since) && store.is_same(2, since), "somebody may have known it");
    store.take_wanted(tiles, 8);
    CHECK(tiles.empty(), "nobody asks for it");
}

TEST(nav, what_is_not_looked_at_goes_first)
{
    IntTiles store(8, 3);
    make_all(store, 4, 1);
    xr_vector<u32> tiles;
    for (u32 round = 0; round < 3; ++round)
    {
        store.take_wanted(tiles, 8);
        store.look(0);
        store.look(3);
    }
    const u32 before = store.changes();
    store.changed(1);
    store.want(5);
    store.take_wanted(tiles, 8);
    CHECK(tiles == xr_vector<u32>({1, 5}));
    store.adopt(5, 5, 1);
    CHECK(store.memory() == 3 && store.known() == 3 && store.look(0) && store.look(3) && store.look(5));
    CHECK(store.is_same(2, before), "one that goes is still what it was");
    CHECK(!store.is_same(1, before), "unless the level has changed there");
}

TEST(nav, tiles_are_looked_at_only_when_something_has_changed)
{
    u32 since = 3, looked = 0;
    const auto are_same = [&](const bool same) { return [&, same] { ++looked; return same; }; };
    CHECK(Nav::still_holds(3, since, are_same(false)) && looked == 0);
    CHECK(Nav::still_holds(4, since, are_same(true)) && looked == 1 && since == 4);
    CHECK(Nav::still_holds(4, since, are_same(false)) && looked == 1);
    CHECK(!Nav::still_holds(5, since, are_same(false)) && looked == 2 && since == 4);
}

TEST(nav, a_way_is_looked_for_again_when_it_leads_elsewhere)
{
    Nav::Service service(who_works_for_goers());
    using enum Pursuit::Look;
    Goer goer(service, {.failures = 1, .rest = 5000, .of_the_question = true});
    Pursuit pursuit(1000);
    bool leads = true;
    const Fvector place{};
    const auto look = [&](const Fvector& goal, const u32 now) {
        return pursuit.look(goer, place, goal, 1.f, now, [&] { return leads; });
    };
    const auto ask = [&](const Fvector& goal, const u32 now) {
        pursuit.asks(goal, now);
        return goer.ask(&goer, now);
    };

    CHECK(look({40.f, 0.f, 0.f}, 0) == Anew && ask({40.f, 0.f, 0.f}, 0));
    CHECK(look({45.f, 0.f, 0.f}, 0) == Waits, "a goal that goes on lets a search for it finish");
    CHECK(look({60.f, 0.f, 0.f}, 0) == Anew);
    answer_goers(service, 0);
    CHECK(look({40.5f, 0.f, 0.f}, 1) == Holds && look({45.f, 0.f, 0.f}, 1) == Waits && look({45.f, 0.f, 0.f}, 1000) == Again);
    leads = false;
    CHECK(look({40.f, 0.f, 0.f}, 999) == Waits && look({40.f, 0.f, 0.f}, 1000) == Again);

    // Who found no way rests, but not from the way to another place.
    goer.next = Outcome::NoWay;
    CHECK(ask({40.f, 0.f, 0.f}, 1000));
    answer_goers(service, 1000);
    CHECK(look({40.f, 0.f, 0.f}, 2000) == Again && !ask({40.f, 0.f, 0.f}, 2000));
    CHECK(look({0.f, 0.f, 40.f}, 2001) == Anew && ask({0.f, 0.f, 40.f}, 2001));
    pursuit.ends();
    CHECK(look({0.f, 0.f, 40.f}, 2002) == Anew);
}

TEST(nav, what_a_driver_was_told_before_counts_no_more)
{
    using enum Pursuit::Look;
    Nav::Service service(who_works_for_goers());
    Goer goer(service, {});
    Nav::DriveGoals goals(1000);
    const Fvector first{20.f, 0.f, 0.f}, second{40.f, 0.f, 0.f}, aside{0.f, 0.f, 60.f};
    const auto look = [&](const Fvector& one, const Fvector* const other, const u32 now) {
        return goals.look(goer, {}, one, other, now, [] { return true; });
    };

    // By the first place and on to the second without a stop.
    CHECK(look(first, &second, 0) == Anew);
    goals.asks_first(first, 0);
    goals.finds();
    CHECK(look(first, &second, 1) == Holds && goals.wants_second());
    goals.asks_second(second, 10, 1);
    goals.finds();
    CHECK(look(first, &second, 2) == Holds && !goals.wants_second() && !goals.take_passed(9));

    // Told to go to the second one alone he has the way there, and goes by nothing on it.
    goals.turn_to(second);
    CHECK(look(second, nullptr, 3) == Holds && !goals.take_passed(10));
    goals.stands_at_end(true);
    CHECK(goals.is_there());

    // Where he stands is not where he goes to next, and neither is the end of the line he has until another one is found.
    goals.turn_to(aside);
    CHECK(!goals.is_there() && look(aside, nullptr, 4) == Anew);
    goals.asks_first(aside, 4);
    goals.stands_at_end(true);
    CHECK(!goals.is_there());
    goals.finds();
    goals.stands_at_end(true);
    CHECK(goals.is_there());

    // No way leads to one place: that is no word of the one after it, however near it is.
    goals.asks_first(first, 5);
    goals.finds_nothing();
    goals.turn_to(first);
    CHECK(goals.leads_nowhere());
    const Fvector near_first{24.f, 0.f, 0.f};
    goals.turn_to(near_first);
    CHECK(!goals.leads_nowhere() && look(near_first, nullptr, 6) == Anew);

    // None leads on from the first one to the second: he stops there.
    goals.asks_first(first, 7);
    goals.finds();
    goals.asks_second(second, 3, 7);
    CHECK(goals.stops_at_first(8) && !goals.wants_second() && look(first, &second, 8) == Holds);
    goals.stands_at_end(true);
    CHECK(goals.is_there());
    goals.asks_second(second, 3, 9);
    goals.turn_to(aside);
    CHECK(!goals.stops_at_first(9), "he was told something else meanwhile");
}

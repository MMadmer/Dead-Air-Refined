// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The step of the life (docs/dead-air/LIFE.md, 17): however the time is cut, however many threads
// work and whether it was saved on the way, one life comes of the same facts. What is out of date changes nothing, and
// what is seldom met - a leap over an emission, a mode without births, a world held by scripts - leaves it in order.
#include "xrCore/xrCore.h"

#include "life_worlds.h"

#include <map>
#include <optional>
#include <set>

namespace
{
using namespace worlds;
using life::Event;
using life::EventKind;
using life::HazardState;

constexpr u32 nobody_has = 0x0fffffff; // a serial, a key, a number that was never given
constexpr u16 no_person = 56001, no_squad = 56002; // objects nobody knows

// Six days in the presence of the player, which several tests live once more out of their facts.
const Game& lived()
{
    static life::Alone alone;
    static const std::unique_ptr<Game> game = [] {
        auto made = std::make_unique<Game>(ground(), Course{.seed = 11}, alone);
        made->live(6 * day);
        return made;
    }();
    return *game;
}

u64 sum_of(const xr_vector<Intent>& intents)
{
    u64 sum = intents.size();
    for (const Intent& one : intents)
        for (const u64 value : {u64(one.number), u64(one.time), u64(one.object), u64(one.serial), u64(one.key),
                 u64(one.generation), u64(one.what.index())})
            sum = (sum ^ value) * 0x100000001b3ull;
    return sum;
}

// The bytes a save would hold of it.
life::record::Bytes bytes_of(State s, const Rules& rules, const life::Map& map)
{
    // (A heap lies as its rows came.)
    std::ranges::sort(s.events, [](const Event& a, const Event& b) {
        return a < b || (!(b < a) && a.generation < b.generation);
    });
    life::record::Bytes bytes;
    life::record::write(s, {}, rules, map, {}, bytes);
    return bytes;
}

bool same_bytes(const life::record::Bytes& a, const life::record::Bytes& b)
{
    return a.zone == b.zone && a.world == b.world && a.journal == b.journal && a.asleep == b.asleep;
}

struct End // of a life
{
    u64 sum = 0, wanted = 0; // of the state and of the intents
    life::record::Bytes bytes;
};

// Lives the life of a game once more.
End again(const Game& game, life::Team& team, const std::span<const Time> cuts)
{
    World world(game.ground().rules, game.ground().map);
    world.compose(game.beginning, game.started, team);
    replay(world, game.entered, game.world.now(), team, cuts);
    xr_vector<Intent> intents;
    world.take(intents);
    const std::shared_ptr<const State> state = world.publish();
    return {life::hash(*state), sum_of(intents), bytes_of(*state, game.rules(), game.map())};
}

std::vector<Time> cuts_at_random(tests::Random& random, const Time from, const Time to, const u32 count)
{
    std::vector<Time> cuts(count);
    for (Time& cut : cuts)
        cut = from + random.below(to - from);
    std::ranges::sort(cuts);
    return cuts;
}

// Goes on for `length` with nobody there to answer.
void pass(World& world, const Time length, life::Team& team, const std::span<const Fact> facts = {})
{
    world.step(facts, world.now() + length, team);
}
} // namespace

TEST(life_core, draws_depend_on_what_they_are_made_of)
{
    const auto first = [](const u64 seed, const u32 who, const u32 count) { return Dice(seed, who, count).next(); };
    std::set<u32> drawn;
    for (u32 i = 0; i < 1000; ++i)
    {
        CHECK(first(7, i, 3) == first(7, i, 3), "%u", i);
        drawn.insert({first(i, 42, 3), first(7, 100000 + i, 3), first(7, 42, 100000 + i)});
    }
    CHECK(drawn.size() > 2990, "%zu of 3000 are different", drawn.size());

    // Neighbours in the world draw as if they had never met.
    constexpr u32 people = 100, times = 1000, sides = 10;
    u32 of_side[sides]{};
    for (u32 who = 0; who < people; ++who)
        for (u32 count = 0; count < times; ++count)
            ++of_side[Dice(11, who, count).below(sides)];
    for (u32 side = 0; side < sides; ++side)
        CHECK_NEAR(of_side[side], people * times / sides, 500, "side %u", side);

    Dice dice{5, 1, 0};
    constexpr s32 weights[]{0, 1000, 3000, 0};
    u32 of_weight[4]{};
    for (u32 i = 0; i < 40000; ++i)
        ++of_weight[std::min(dice.among(weights), 3u)];
    CHECK(!of_weight[0] && !of_weight[3], "what weighs nothing was drawn");
    CHECK_NEAR(of_weight[1], 10000, 400);
    constexpr s32 nothing[]{0, 0, 0};
    CHECK(dice.among(nothing) == 3 && dice.among({}) == 0 && dice.below(0) == 0);
    for (u32 i = 0; i < 1000; ++i)
    {
        const s32 value = dice.between(-3, 4);
        CHECK(value >= -3 && value <= 4 && !dice.chance(0) && dice.chance(whole), "%d", value);
    }
}

TEST(life_core, one_step_equals_many)
{
    const Game& game = lived();
    const u64 sum = life::hash(*game.state);
    life::Alone alone;
    const End once = again(game, alone, {});
    CHECK(once.sum == sum, "one step of six days is another life than %zu", size_t(6 * day / game.course().slice));

    tests::Random random{4};
    for (const u32 count : {1u, 3u, 40u, 400u})
    {
        const End cut = again(game, alone, cuts_at_random(random, begins, game.world.now(), count));
        CHECK(cut.sum == sum, "%u cuts", count);
        CHECK(cut.wanted == once.wanted, "%u cuts: other intents", count);
        CHECK(same_bytes(cut.bytes, once.bytes), "%u cuts: a save holds other bytes", count);
    }
    in_order(game.world, "after six days");
}

TEST(life_core, any_number_of_threads)
{
    const Game& game = lived();
    tests::Random random{9};
    const std::vector<Time> cuts = cuts_at_random(random, begins, game.world.now(), 12);
    const u64 sum = life::hash(*game.state);
    for (const u32 count : {1u, 2u, 5u, all_threads()})
    {
        Threads team(count);
        const End end = again(game, team, cuts);
        CHECK(end.sum == sum, "%u threads", count);
    }
}

TEST(life_core, another_seed_is_another_life)
{
    life::Alone alone;
    Game other(ground(), {.seed = 12}, alone);
    other.live(6 * day);
    CHECK(life::hash(*other.state) != life::hash(*lived().state));
    in_order(other.world, "another seed");
}

// Saved on the way, inside of a leap too, and loaded: what comes is what would have come.
TEST(life_core, save_load_and_go_on)
{
    const Game& game = lived();
    const u64 end = likeness(*game.state);
    life::Alone alone;
    tests::Random random{21};
    for (const Time at : cuts_at_random(random, begins + hour, game.world.now() - hour, 4))
    {
        World first(game.ground().rules, game.ground().map), second(game.ground().rules, game.ground().map);
        first.compose(game.beginning, game.started, alone);
        replay(first, game.entered, at, alone);
        const std::shared_ptr<const State> saved = first.publish();
        if (!load(second, *saved, alone))
            return;
        const double days = double(at - begins) / day;
        CHECK(likeness(*second.publish()) == likeness(*saved), "loaded on day %.2f it is another world", days);
        in_order(second, "a loaded world");

        const auto rest = std::ranges::upper_bound(game.entered, at, {}, &Fact::time);
        replay(second, {rest, game.entered.end()}, game.world.now(), alone);
        CHECK(likeness(*second.publish()) == end, "saved on day %.2f it went on otherwise", days);
    }
}

TEST(life_core, what_waits_is_saved_too)
{
    const Game& game = lived();
    const Rules& rules = game.rules();
    life::record::Pending pending;
    pending.facts.assign(game.entered.end() - std::min<ptrdiff_t>(300, std::ssize(game.entered)), game.entered.end());
    pending.intents = game.said;
    CHECK(!pending.facts.empty() && !pending.intents.empty(), "nothing waits");

    life::record::Bytes bytes, once_more;
    life::record::write(*game.state, pending, rules, game.map(), {}, bytes);
    State state;
    life::record::Pending read;
    xr_vector<u8> asleep;
    xr_string why;
    if (!life::record::read(bytes, rules, game.map(), state, read, asleep, why))
    {
        CHECK(false, "%s", why.c_str());
        return;
    }
    CHECK(read.facts.size() == pending.facts.size() && read.intents.size() == pending.intents.size());
    CHECK(sum_of(read.intents) == sum_of(pending.intents));
    life::record::write(state, read, rules, game.map(), asleep, once_more);
    CHECK(same_bytes(bytes, once_more), "a save read and written is another one");

    xr_vector<u8> alone;
    xr_vector<Fact> facts;
    life::record::write(game.entered, alone);
    const bool good = life::record::read(alone, facts);
    CHECK(good && facts.size() == game.entered.size(), "%zu facts of %zu", facts.size(), game.entered.size());
}

// Dates of an older generation, of rows that are free and of keys nobody has.
TEST(life_core, void_events_change_nothing)
{
    const Game& game = lived();
    life::Alone alone;
    State dated = *game.state;
    const xr_vector<Fact> census = census_of(dated);
    u32 count = 0;
    const auto date = [&](const EventKind kind, const u32 who, const u8 generation) {
        const Time at = dated.now + 1 + count++ * 7 % (11 * hour);
        dated.events.push_back({.time = at, .who = who, .kind = kind, .generation = generation});
        std::ranges::push_heap(dated.events, [](const Event& a, const Event& b) { return b < a; });
    };
    for (u32 i = 0; i < game.state->companies.size(); ++i)
        for (const EventKind kind : {EventKind::Leg, EventKind::Stay})
            date(kind, i, u8(game.state->companies[i].generation - 1));
    for (u32 i = 0; i < game.state->people.size(); ++i)
        date(EventKind::Occupation, i, u8(game.state->people[i].generation - 1));
    for (const EventKind kind : {EventKind::Leg, EventKind::Stay, EventKind::Occupation, EventKind::Round,
             EventKind::Stock, EventKind::Wound, EventKind::Missing, EventKind::Succession, EventKind::Talk})
        date(kind, nobody_has, 0);

    World with(game.ground().rules, game.ground().map), without(game.ground().rules, game.ground().map);
    with.resume(std::move(dated), census, alone);
    without.resume(State(*game.state), census, alone);
    pass(with, 12 * hour, alone);
    pass(without, 12 * hour, alone);
    CHECK(count && likeness(*with.publish()) == likeness(*without.publish()), "%u dates out of time", count);
}

TEST(life_core, facts_of_nobody_change_nothing)
{
    const Game& game = lived();
    life::Alone alone;
    const xr_vector<Fact> census = census_of(*game.state);
    const fact::Any all[]{
        fact::Gone{no_person}, fact::Gone{no_squad},
        fact::Died{.object = no_person, .squad = no_squad, .killer = no_person, .cause = Cause::Person},
        fact::Pack{no_squad, 3}, fact::Held{.squad = no_squad, .goal = 0}, fact::At{no_squad, 0, true},
        fact::Arrived{no_squad, 0}, fact::Cannot{no_squad, 0}, fact::Chose{no_squad, 0},
        fact::Body{.object = no_person, .health = 1}, fact::Gained{.object = no_person, .money = 500, .rank = 500},
        fact::Seated{no_person, 0, 0}, fact::Member{no_person, no_squad},
        fact::Community{no_person, 0}, fact::Keep{.object = no_person, .freedom = Freedom::Fixed},
        fact::Lines{.admitted = {1, 1, 1}}, fact::Owner{none, 0}, fact::PlaceMark{none, 0xff, true},
        fact::Relations{none8, 0, -5000}, fact::Shot{no_squad, no_squad}, fact::Helped{.object = no_person},
        fact::Traded{none, 0, 5000}, fact::Paid{.object = no_person, .squad = no_squad, .money = 1000},
        fact::Emission{.hazard = 200, .hour = game.world.now()}, fact::Offered{.key = nobody_has, .done = true},
        fact::Answer{.talk = nobody_has, .met = true}, fact::Order{.squad = no_squad, .place = 0},
        fact::Void{nobody_has, nobody_has, nobody_has}, fact::Done{nobody_has, nobody_has, no_person, 1},
        fact::Carries{.object = no_person},
        fact::Fell{{.object = no_person, .squad = no_squad, .killer = 0, .cause = Cause::Player}, {no_person}, {}}};
    World silent(game.ground().rules, game.ground().map);
    silent.resume(State(*game.state), census, alone);
    pass(silent, hour, alone);
    const u64 sum = likeness(*silent.publish());
    for (const fact::Any& one : all)
    {
        World world(game.ground().rules, game.ground().map);
        world.resume(State(*game.state), census, alone);
        const Fact told{world.now() + 5 * minute, one};
        pass(world, hour, alone, {&told, 1});
        CHECK(likeness(*world.publish()) == sum, "the fact number %zu", one.index());
    }
}

// A purse, a rank and a relation are the game's: what it says of them stands beside what the life has decided meanwhile.
TEST(life_core, what_the_game_owns_is_changed_by_the_difference)
{
    constexpr s32 paid = -300, risen = 40;
    constexpr s16 thinks = -321, drifts = 7;
    const Game& game = lived();
    life::Alone alone;
    const auto rich = std::ranges::find_if(game.state->people, [](const life::Person& person) {
        return person.alive() && person.object != 0xffff && person.purse > 1000 && person.rank < 30000;
    });
    CHECK(rich != game.state->people.end(), "nobody has anything");
    if (rich == game.state->people.end())
        return;
    const u16 object = rich->object;

    State before(*game.state);
    before.relations[1].untold = drifts;
    const xr_vector<Fact> census = census_of(before);
    World with(game.ground().rules, game.ground().map), without(game.ground().rules, game.ground().map);
    with.resume(State(before), census, alone);
    without.resume(State(before), census, alone);
    const Fact told[]{{with.now(), fact::Gained{.object = object, .money = paid, .rank = risen}},
        {with.now(), fact::Relations{0, 1, thinks}}};
    pass(with, 1, alone, told);
    pass(without, 1, alone);

    const std::shared_ptr<const State> changed = with.publish(), same = without.publish();
    const Index a = changed->person_of(object), b = same->person_of(object);
    CHECK(a != none && b != none, "he is gone");
    if (a == none || b == none)
        return;
    CHECK(s64(changed->people[a].purse) == s64(same->people[b].purse) + paid, "%u and %u", changed->people[a].purse,
        same->people[b].purse);
    CHECK(changed->people[a].rank == same->people[b].rank + risen, "%u and %u", u32(changed->people[a].rank),
        u32(same->people[b].rank));
    CHECK(changed->relations[1].value == thinks && changed->relations[1].untold == drifts, "%d and %d",
        int(changed->relations[1].value), int(changed->relations[1].untold));

    const auto told_of = [object](World& world) {
        xr_vector<Intent> intents;
        world.take(intents);
        return std::ranges::count_if(intents, [object](const Intent& intent) {
            return intent.object == object && (std::holds_alternative<life::intent::Purse>(intent.what) ||
                std::holds_alternative<life::intent::Rise>(intent.what));
        });
    };
    CHECK(told_of(with) == told_of(without), "the game is told of what it said itself");
}

// Near the player a death is known to those whose eyes were on it and to their company, whoever else stands at that place;
// and his hand has a name only when somebody saw it.
TEST(life_core, a_death_is_known_to_who_saw_it)
{
    const Game& game = lived();
    const State& before = *game.state;
    const auto members = [&](const life::Company& company) {
        xr_vector<Index> all;
        for (Index i = company.first; i != none; i = before.people[i].next)
            if (before.people[i].alive() && before.people[i].object != 0xffff)
                all.push_back(i);
        return all;
    };
    // Somebody with a mate, and a stranger at the same place.
    xr_vector<Index> his, others;
    for (size_t a = 0; a < before.companies.size() && others.empty(); ++a)
        for (size_t b = 0; b < before.companies.size() && others.empty(); ++b)
        {
            const life::Company &one = before.companies[a], &two = before.companies[b];
            if (a == b || one.place == none || one.place != two.place || one.family != none8 || two.family != none8)
                continue;
            his = members(one), others = members(two);
            if (his.size() < 2 || others.empty())
                his.clear(), others.clear();
        }
    CHECK(!others.empty(), "no two companies stand at one place");
    if (others.empty())
        return;
    const life::Person &victim = before.people[his[0]], &mate = before.people[his[1]], &stranger = before.people[others[0]];

    struct Known
    {
        const life::Entry* entry = nullptr;
        std::set<life::Serial> to, seen_by;
    };
    std::shared_ptr<const State> state;
    const auto after = [&](xr_vector<u16> deed, xr_vector<u16> fall) {
        life::Alone alone;
        World world(game.ground().rules, game.ground().map);
        world.resume(State(before), census_of(before), alone);
        const Fact told{world.now() + 1, fact::Fell{{.object = victim.object, .squad = before.companies[victim.company].object,
            .killer = 0, .killers = 0, .cause = Cause::Player, .place = before.companies[victim.company].place},
            std::move(deed), std::move(fall)}};
        pass(world, 2, alone, {&told, 1});
        state = world.publish();
        Known known;
        for (const life::Entry& entry : state->journal)
            if (entry.number >= before.next_entry && entry.kind == EntryKind::Killed && entry.who == victim.serial)
                known.entry = &entry;
        for (size_t i = 0; known.entry && i < state->people.size(); ++i)
            for (const life::Memory& memory : state->pasts[i].memories)
                if (memory.entry == known.entry->number)
                {
                    known.to.insert(state->people[i].serial);
                    if (life::Part(memory.part) == life::Part::Saw)
                        known.seen_by.insert(state->people[i].serial);
                }
        CHECK(known.entry, "the death is not written down");
        return known;
    };

    const Known nobody_saw = after({}, {});
    if (nobody_saw.entry)
        CHECK(nobody_saw.to.empty() && nobody_saw.entry->whom == life::nobody && nobody_saw.entry->cause == Cause::Person &&
            !(nobody_saw.entry->flags & life::EntryFlags::Seen), "%zu know of it", nobody_saw.to.size());

    const Known fall = after({}, {mate.object});
    if (fall.entry)
        CHECK(fall.seen_by == std::set{mate.serial} && !fall.to.contains(stranger.serial) &&
            fall.entry->whom == life::nobody && fall.entry->cause == Cause::Person, "%zu know of it", fall.to.size());

    const Known deed = after({stranger.object}, {});
    if (deed.entry)
        CHECK(deed.seen_by == std::set{stranger.serial} && !deed.to.contains(mate.serial) &&
            deed.entry->whom == life::the_player && deed.entry->cause == Cause::Player, "%zu know of it", deed.to.size());
}

// Nobody can be brought where the core wants him: it asks again, and nothing is lost of what is due.
TEST(life_core, a_birth_that_came_to_nothing)
{
    life::Alone alone;
    const Ground& made = ground();
    World world(made.rules, made.map);
    world.compose({.seed = 3, .start = s64(begins) * 1000, .now = begins, .fresh = true}, made.census, alone);
    const u32 people = living(*world.publish());
    u32 asked = 0, late = 0;
    xr_vector<Fact> facts;
    for (u32 days = 0; days < 25; ++days)
    {
        pass(world, day, alone, facts);
        facts.clear();
        xr_vector<Intent> intents;
        world.take(intents);
        for (const Intent& said : intents)
            if (std::holds_alternative<intent::Bear>(said.what))
            {
                facts.push_back({world.now(), fact::Void{.intent = said.number}});
                ++asked;
                late += days >= 15;
            }
    }
    const std::shared_ptr<const State> state = world.publish();
    CHECK(asked && late, "%u births were asked for, %u of them in the last days", asked, late);
    CHECK(living(*state) <= people, "%u people of %u", living(*state), people);
    for (const life::Account& account : state->accounts)
        CHECK(account.due >= 0, "an account of beasts below nothing: %d", account.due);
    for (const life::Population& population : state->populations)
        CHECK(population.due >= 0, "an account of people below nothing: %d", population.due);
    in_order(world, "after refused births");
}

// ---- two on one road ------------------------------------------------------------------------------------------------

namespace
{
// A road of three kilometres in so many stretches, with a place at each end.
std::shared_ptr<const life::Map> corridor(const Rules& rules, const u32 stretches, const u32 at_the_right = Kinds::Camp)
{
    const u32 length = 3000 / stretches;
    const auto map = std::make_shared<life::Map>();
    life::Level& level = map->levels.emplace_back();
    level.name = "corridor";
    level.id = 1;
    level.region = 0;
    level.places = 2;
    map->regions.emplace_back().name = "corridor";
    for (u32 i = 0; i <= stretches; ++i)
    {
        life::Vertex& vertex = map->vertices.emplace_back();
        vertex.first_edge = u32(map->edges.size());
        vertex.level = 0;
        vertex.x = float(i * length);
        if (i)
            map->edges.push_back({.to = Index(i - 1), .length = u16(length)});
        if (i < stretches)
            map->edges.push_back({.to = Index(i + 1), .length = u16(length)});
        vertex.edges = u16(map->edges.size() - vertex.first_edge);
    }
    for (const u32 i : {0u, 1u})
    {
        life::Place& place = map->places.emplace_back();
        place.name = i ? "right" : "left";
        place.object = u16(60000 - i);
        place.vertex = Index(i * stretches);
        place.level = place.region = 0;
        place.kinds = decltype(place.kinds)(i ? at_the_right : u32(Kinds::Camp));
        place.room = 4;
    }
    map->communities = u8(rules.communities.size());
    map->marks.assign(2 * rules.communities.size(), 10);
    life::Alone alone;
    map->finish(alone);
    return map;
}

// Three of each at the ends of it, all of them experienced.
xr_vector<Fact> two_companies(const Rows& of, const u8 left, const u8 right)
{
    const Rules& rules = *of.rules;
    xr_vector<Fact> census;
    for (u8 a = 0; a < rules.communities.size(); ++a)
        for (u8 b = 0; b < rules.communities.size(); ++b)
            census.push_back({begins, fact::Relations{a, b, rules.pair(a, b).relation}});
    u16 object = 0;
    for (const Index end : {Index(0), Index(1)})
    {
        const u8 community = end ? right : left;
        const u16 squad = ++object;
        census.push_back({begins, fact::Owner{end, community}});
        census.push_back({begins, fact::SquadHere{.object = squad, .section = 100u + community,
            .community = community, .kind = squad_kind(of.squads, community, 3), .place = end, .home = end}});
        for (u32 i = 0; i < 3; ++i)
            census.push_back({begins, fact::PersonHere{.object = ++object, .squad = squad, .section = 1000,
                .community = community, .rank = rules.steps[2].from, .home = end}});
    }
    return census;
}

// The first pair of communities that go out and between whom it is so.
std::pair<u8, u8> pair_that(const Rules& rules, const PairKind kind, const bool enemies)
{
    const auto goes = [&](const u8 i) {
        const Community& row = rules.communities[i];
        return row.known && row.newcomers > 0 &&
            std::ranges::any_of(std::span(row.acts).first(rules.outings.size()),
                [](const May may) { return may != May::Never; });
    };
    for (u8 a = 0; a < rules.communities.size(); ++a)
        for (u8 b = 0; b < rules.communities.size(); ++b)
            if (a != b && goes(a) && goes(b) && rules.pair(a, b).kind == kind && hostile(rules, a, b) == enemies)
                return {a, b};
    return {none8, none8};
}

// How many of so many pairs, sent towards each other, fight on the way.
u32 fought_on_the_way(const Rows& of, const u32 stretches, const xr_vector<Fact>& census, const u32 pairs)
{
    const std::shared_ptr<const life::Map> map = corridor(*of.rules, stretches);
    constexpr Time follows = 20 * minute;
    const Fact orders[]{{begins, fact::Order{.squad = 1, .place = 1, .until = begins + day, .hold = true}},
        {begins + follows, fact::Order{.squad = 5, .place = 0, .until = begins + day, .hold = true}}};
    life::Alone alone;
    u32 fought = 0;
    for (u32 seed = 1; seed <= pairs; ++seed)
    {
        World world(of.rules, map);
        world.compose({.seed = seed, .start = s64(begins) * 1000, .now = begins, .fresh = true}, census, alone);
        world.step(orders, begins + follows, alone);
        std::shared_ptr<const State> state = world.publish();
        // Until they have parted again.
        while (world.now() < begins + 3 * hour && (state->next_fight == 1 || !state->fights.empty()))
        {
            pass(world, minute, alone);
            state = world.publish();
            CHECK(state->fights.size() < 2, "pair %u: two fights at once of two companies", seed);
        }
        CHECK(state->next_fight <= 2, "pair %u: %u fights of one meeting", seed, state->next_fight - 1);
        fought += state->next_fight > 1;
        in_order(world, "after a meeting on the road");
    }
    return fought;
}
} // namespace

TEST(life_core, two_companies_head_on_meet_once)
{
    // Whoever sees one to whom he owes blood goes at him.
    const Rows eager = changed(rows(), [](Rules& rules) { rules.limit.attack_blood = 100 * whole; });
    const auto [left, right] = pair_that(*eager.rules, PairKind::Blood, true);
    if (left == none8)
        return tests::skip("the rows know no blood between two who go out");
    const xr_vector<Fact> census = two_companies(eager, left, right);
    // On a stretch in the middle of the way, and on the only one there is.
    constexpr u32 pairs = 20;
    for (const u32 stretches : {3u, 1u})
    {
        const u32 fought = fought_on_the_way(eager, stretches, census, pairs);
        CHECK(fought * 2 >= pairs, "%u of %u pairs of enemies passed each other on a road of %u stretches",
            pairs - fought, pairs, stretches);
    }
}

TEST(life_core, two_who_mean_no_harm_pass_each_other)
{
    const auto [left, right] = pair_that(*rows().rules, PairKind::Neutral, false);
    if (left == none8)
        return tests::skip("the rows know no two neutral communities");
    life::Alone alone;
    World world(rows().rules, corridor(*rows().rules, 3));
    world.compose({.seed = 2, .start = s64(begins) * 1000, .now = begins, .fresh = true},
        two_companies(rows(), left, right), alone);
    const Fact orders[]{{begins, fact::Order{.squad = 1, .place = 1, .until = begins + day, .hold = true}},
        {begins, fact::Order{.squad = 5, .place = 0, .until = begins + day, .hold = true}}};
    world.step(orders, begins + 5 * hour, alone);
    const std::shared_ptr<const State> state = world.publish();
    for (const auto& [squad, goal] : {std::pair<u16, Index>{1, 1}, std::pair<u16, Index>{5, 0}})
    {
        const Index company = state->company_of(squad);
        CHECK(company != none && state->companies[company].way == Way::Stays && state->companies[company].place == goal,
            "squad %u did not get to the other end", squad);
    }
}

// Three robbers on the way of one man of a base, where two more live.
xr_vector<Fact> robbers_and_one(const Rows& of, const u8 robbers, const u8 robbed)
{
    const Rules& rules = *of.rules;
    xr_vector<Fact> census;
    for (u8 a = 0; a < rules.communities.size(); ++a)
        for (u8 b = 0; b < rules.communities.size(); ++b)
            census.push_back({begins, fact::Relations{a, b, rules.pair(a, b).relation}});
    census.push_back({begins, fact::Owner{0, robbers}});
    census.push_back({begins, fact::Owner{1, robbed}});
    const auto squad = [&](const u16 object, const u8 community, const u32 people, const Index home, const u32 step) {
        census.push_back({begins, fact::SquadHere{.object = object, .section = 100u + community,
            .community = community, .kind = squad_kind(of.squads, community, people), .place = home, .home = home}});
        for (u32 i = 1; i <= people; ++i)
            census.push_back({begins, fact::PersonHere{.object = u16(object + i), .squad = object, .section = 1000,
                .community = community, .rank = rules.steps[step].from, .purse = 1000, .home = home}});
    };
    squad(1, robbers, 3, 0, 2);
    squad(5, robbed, 1, 1, 0);
    squad(7, robbed, 2, 1, 1);
    return census;
}

TEST(life_core, a_captive_is_held_asked_for_and_freed)
{
    const Rows eager = changed(rows(), [](Rules& rules) { rules.limit.demand = rules.limit.captive = 100 * whole; });
    const Rules& rules = *eager.rules;
    u8 robbers = none8, robbed = none8;
    const u8 toll = rules.outing(life::OutingKind::Toll);
    for (u8 a = 0; toll != none8 && a < rules.communities.size() && robbers == none8; ++a)
        for (u8 b = 0; b < rules.communities.size(); ++b)
            if (rules.communities[a].acts[toll] != May::Never && rules.pair(a, b).kind == PairKind::Prey &&
                rules.communities[b].speaks && rules.communities[b].pays_toll)
                robbers = a, robbed = b;
    if (robbers == none8)
        return tests::skip("the rows know nobody who robs another");

    const std::shared_ptr<const life::Map> map = corridor(rules, 3, Kinds::Base);
    const Fact orders[]{{begins, fact::Order{.squad = 1, .place = 1, .until = begins + day, .hold = true}},
        {begins, fact::Order{.squad = 5, .place = 0, .until = begins + day, .hold = true}}};
    for (const bool freed : {true, false})
    {
        const pcstr how = freed ? "freed" : "forgotten";
        life::Alone alone;
        const auto he = [](const State& state) -> const life::Company& {
            return state.companies[state.people[state.person_of(6)].company];
        };
        // They may pass by without seeing each other, and he may pay.
        std::optional<World> tried;
        std::shared_ptr<const State> state;
        Serial serial = nobody;
        for (u32 seed = 1; seed <= 20 && !(state && life::read::captive(*state, serial)); ++seed)
        {
            tried.emplace(eager.rules, map);
            tried->compose({.seed = seed, .start = s64(begins) * 1000, .now = begins, .fresh = true},
                robbers_and_one(eager, robbers, robbed), alone);
            tried->step(orders, begins + minute, alone);
            state = tried->publish();
            serial = state->people[state->person_of(6)].serial;
            for (u32 halves = 0; halves < 12 && !life::read::captive(*state, serial); ++halves)
            {
                pass(*tried, 30 * minute, alone);
                state = tried->publish();
            }
        }
        World& world = *tried;
        CHECK(life::read::captive(*state, serial), "%s: nobody took him", how);
        in_order(world, "with a captive on the way");

        // Where they live he is held, and at his base somebody asks for him.
        for (u32 days = 0; days < 3 && state->offers.empty(); ++days)
        {
            pass(world, day, alone);
            state = world.publish();
        }
        CHECK(he(*state).way == Way::Stays && he(*state).place == 0, "%s: he is not where they live", how);
        const auto offer = std::ranges::find(state->offers, life::OfferKind::Captive, &life::Offer::kind);
        CHECK(offer != state->offers.end() && offer->about == serial && offer->place == 0,
            "%s: nobody asks for him", how);
        in_order(world, "with a captive");

        if (freed)
        {
            const Fact helped[]{{world.now(), fact::Helped{.object = 6}}};
            world.step(helped, world.now() + minute, alone);
        }
        else
            for (u32 days = 0; days < 7; ++days)
                pass(world, day, alone);
        state = world.publish();
        CHECK(!life::read::captive(*state, serial), "%s: he is held still", how);
        in_order(world, "after a captive");
    }
}

// ---- the air --------------------------------------------------------------------------------------------------------

// What a file of a story asks for is kept, whatever the world is like: the time an entry has to be old, the patience of
// a line and the end of the story with it, and an emission is known to everybody.
TEST(life_core, the_air_keeps_to_its_files)
{
    const Rows few = changed(rows(), [](Rules& rules) {
        rules.limit.air_story = 2 * hour;
        rules.limit.air_pause = 30 * minute;
        rules.limit.air_stories = 8;
        xr_vector<xr_string> faults;
        std::vector<LifeStories::Source> sources{
                {{}, "stories/patient.storyasset", R"(return { story = 1, rest = "1h", cast = { a = {} }, lines = {
                    { eng = "a", does = { "dream", "a", "home" } },
                    { after = "10m", wait = "2h", when = { a = { purse = 9000000 } }, eng = "b" },
                    { after = "10m", eng = "c" } } })"},
                {{}, "stories/old.storyasset", R"(return { story = 1, on = "fought", rest = "1h",
                    when = { ago = {"1h", "3h"} }, cast = { a = {} }, lines = { { eng = "a", tells = true } } })"},
                {{}, "stories/voices.storyasset", R"(return { story = 1, rest = "1h", cast = { a = {}, b = {} }, lines = {
                    { to = "b", eng = "a", does = { "tie", "a", "b", 1 }, voices = {
                        { as = { rank = "novice" }, eng = "b" },
                        { as = { tie = { b = 1 } }, when = { b = { rank = "novice" } }, eng = {"c", "d"} } } } } })"},
                {{}, "stories/storm.storyasset", R"(return { story = 1, on = "emission", cast = { a = {} },
                    lines = { { eng = "a", tells = true } } })"},
                {{}, "stories/news.storyasset", R"(return { story = 1, on = "killed", rest = "1h",
                    cast = { a = {}, victim = {}, friend = { later = true, tie = { victim = 1 } } },
                    lines = { { eng = "a", tells = true }, { who = "friend", after = "10m", wait = "1d", eng = "b" } } })"},
        };
        // Several games of it at once, long enough for the Zone to take a player.
        for (u32 i = 0; i < 8; ++i)
            sources.push_back({{}, xr_string("stories/chess") + char('a' + i) + ".storyasset",
                R"(return { story = 1, long = true, rest = "1h",
                    cast = { a = {}, b = { no = { with = "a" } } }, lines = {
                    { to = "b", eng = "a", does = { "tie", "a", "b", 30 } },
                    { who = "b", to = "a", after = "20d", eng = "b" } },
                    dead = { { who = "b", eng = "c" }, { who = "a", eng = "d" } },
                    silence = { { who = "b", eng = "e" }, { who = "a", eng = "f" } } })"});
        LifeStories::Read(rules, sources, faults);
        CHECK(faults.empty(), "%s", faults.empty() ? "" : faults[0].c_str());
    });
    const Ground made = ground_of(few);
    constexpr size_t games = 6; // of one it is chance who dies in it and who hears of that
    std::map<std::string, u32> heard_in[games];
    side_by_side(games, [&](const size_t i) {
        life::Alone alone;
        Game game(made, {.seed = 21 + i}, alone);
        std::map<std::string, u32>& said = heard_in[i];
        u32 last = 0;
        game.live(60 * day, [&](const Game& now) {
            const State& s = *now.state;
            for (const life::Said& line : s.said)
            {
                if (line.number <= last)
                    continue;
                last = line.number;
                const std::string id = now.rules().texts[line.text].c_str();
                ++said[id];
                const auto talk = std::ranges::find(s.talks, line.talk, &life::Talk::key);
                const life::Entry* const entry = talk == s.talks.end() ? nullptr : s.entry(talk->entry);
                if (const Index by = s.person(line.who); id.starts_with("voices/") && by != none)
                    CHECK(id.starts_with("voices/1~1/") == !s.people[by].step, "%s, and his step is %u", id.c_str(),
                        s.people[by].step);
                if (id.starts_with("old/") && entry)
                    CHECK(line.time - entry->time >= hour && line.time - entry->time <= 3 * hour, "told after %u s",
                        line.time - entry->time);
                // Of a death only he speaks who has heard of it, of a silence only he who has not.
                const bool mourns = id.contains("/dead."), wonders = id.contains("/silence.");
                const Index writer = s.person(line.who);
                if ((mourns || wonders) && writer != none)
                {
                    const Serial other = line.cast[line.cast[0] == line.who];
                    const bool heard = std::ranges::any_of(s.pasts[writer].memories, [&](const life::Memory& memory) {
                        constexpr EntryKind deaths[]{
                            EntryKind::Killed, EntryKind::Lost, EntryKind::FoundDead, EntryKind::Turned};
                        const life::Entry* const of = memory.entry ? s.entry(memory.entry) : nullptr;
                        return of && of->who == other && std::ranges::find(deaths, of->kind) != std::end(deaths);
                    });
                    CHECK(s.person(other) == none && heard == mourns, "%s, and he has%s heard", id.c_str(),
                        heard ? "" : " not");
                }
            }
        });
        in_order(game.world, "after stories");
    });
    std::map<std::string, u32> said;
    u32 mourned = 0, wondered = 0;
    for (const std::map<std::string, u32>& one : heard_in)
        for (const auto& [id, times] : one)
        {
            said[id] += times;
            mourned += id.contains("/dead.") * times, wondered += id.contains("/silence.") * times;
        }
    CHECK(said["patient/1/1"] > 5 && !said["patient/2/1"] && !said["patient/3/1"], "%u, %u and %u lines",
        said["patient/1/1"], said["patient/2/1"], said["patient/3/1"]);
    CHECK(said["old/1/1"], "no fight was told of");
    CHECK(said["storm/1/1"], "nobody spoke of an emission");
    CHECK(said["voices/1/1"] && said["voices/1~1/1"] && (said["voices/1~2/1"] || said["voices/1~2/2"]),
        "%u lines of anybody, %u of novices, %u and %u to a novice", said["voices/1/1"], said["voices/1~1/1"],
        said["voices/1~2/1"], said["voices/1~2/2"]);
    CHECK(said["news/1/1"] && said["news/2/1"], "%u killings told of, %u friends of the dead", said["news/1/1"],
        said["news/2/1"]);
    CHECK(mourned && wondered, "%u lines of a death, %u of a silence", mourned, wondered);
}

// ---- modes and worlds that are not like the others ------------------------------------------------------------------

TEST(life_core, lists_that_admit_nobody)
{
    life::Alone alone;
    Game game(ground(), {.seed = 5, .lines = false}, alone);
    const u32 beasts = packs(*game.state);
    Brought brought;
    game.live(20 * day, [&](const Game& now) { brought(now); });
    CHECK(!brought.newcomers && !brought.litters, "%u people and %u packs were asked for", brought.newcomers,
        brought.litters);
    CHECK(packs(*game.state) <= beasts, "%u packs of %u", packs(*game.state), beasts);
    in_order(game.world, "without births");
}

namespace
{
u8 emission_of(const Rules& rules)
{
    for (size_t i = 0; i < rules.hazards.size(); ++i)
        if (rules.hazards[i].emission)
            return u8(i);
    return none8;
}

u32 hiding(const State& s)
{
    return u32(std::ranges::count_if(
        s.companies, [](const Company& c) { return c.way != Way::Gone && c.flags & CompanyFlags::Hides; }));
}

// A world on its first morning; nobody tells it anything.
struct Morning
{
    explicit Morning(const Ground& made = ground(), const std::span<const Fact> census = {})
        : world(made.rules, made.map)
    {
        world.compose({.seed = 8, .start = s64(begins) * 1000, .now = begins, .fresh = true},
            census.empty() ? std::span<const Fact>(made.census) : census, alone);
    }
    std::shared_ptr<const State> after(const Time length, const std::span<const Fact> facts = {})
    {
        pass(world, length, alone, facts);
        return world.publish();
    }
    std::shared_ptr<const State> told(const Time length, fact::Any what)
    {
        const Fact one{world.now(), std::move(what)};
        return after(length, {&one, 1});
    }

    life::Alone alone;
    World world;
};
} // namespace

TEST(life_core, an_emission_inside_a_sleep)
{
    const u8 hazard = emission_of(*ground().rules);
    if (hazard == none8)
        return tests::skip("the rows know no emission");
    const life::Hazard& row = ground().rules->hazards[hazard];
    const Time hour_of_it = begins + 5 * hour;
    const fact::Emission told{.hazard = hazard, .hour = hour_of_it};

    // Slept through as a whole, and lived through minute by minute.
    Morning asleep, awake;
    const std::shared_ptr<const State> slept = asleep.told(12 * hour, told);
    awake.told(10 * minute, told);
    while (awake.world.now() < asleep.world.now())
        awake.after(10 * minute);
    CHECK(life::hash(*slept) == life::hash(*awake.world.publish()), "a sleeper has another emission");
    const HazardState& over = slept->hazards[hazard];
    CHECK(over.phase == HazardPhase::Over && over.hour == life::never && over.last, "it is not over in the morning");
    CHECK(count_told(*slept, EntryKind::Emission) == 1, "%u entries tell of it",
        count_told(*slept, EntryKind::Emission));
    CHECK(!hiding(*slept), "%u companies still hide", hiding(*slept));
    in_order(asleep.world, "after an emission");

    // The sleep ends while it goes on, and within the hour after it.
    Morning early, late;
    CHECK(early.told(5 * hour + row.length / 2, told)->hazards[hazard].phase == HazardPhase::Rages);
    in_order(early.world, "during an emission");
    CHECK(!hiding(*early.after(6 * hour)), "somebody hides for good");
    const Time soon = 5 * hour + row.length + row.spread + 30 * minute;
    CHECK(late.told(soon, told)->hazards[hazard].phase == HazardPhase::Over);
    CHECK(!hiding(*late.after(3 * hour)), "somebody hides for good");
    in_order(late.world, "within an hour of its end");
}

// A module's own manager warns of nothing, begins and ends when it likes, and then never speaks again.
TEST(life_core, an_emission_of_a_replaced_manager)
{
    const u8 hazard = emission_of(*ground().rules);
    if (hazard == none8)
        return tests::skip("the rows know no emission");
    const life::Hazard& row = ground().rules->hazards[hazard];
    Morning one;
    one.after(2 * hour);
    CHECK(one.told(minute, fact::Emission{.hazard = hazard, .phase = HazardPhase::Rages})->hazards[hazard].phase ==
        HazardPhase::Rages, "it was told that it goes on");
    one.after(row.length / 2);
    one.told(minute, fact::Emission{.hazard = hazard, .phase = HazardPhase::Over});
    const std::shared_ptr<const State> after = one.after(row.length + 2 * row.spread + 4 * hour);
    CHECK(after->hazards[hazard].phase == HazardPhase::Over && !hiding(*after), "it does not end");
    in_order(one.world, "after an emission of another manager", true);

    const u32 told = count_told(*after, EntryKind::Emission);
    CHECK(count_told(*one.after(10 * day), EntryKind::Emission) == told, "nobody announced another one");
    const Time next = one.world.now() + day;
    const std::shared_ptr<const State> second = one.told(2 * day, fact::Emission{.hazard = hazard, .hour = next});
    CHECK(second->hazards[hazard].last >= next - row.spread, "the one that was announced did not come");
    in_order(one.world, "after the second emission", true);
}

TEST(life_core, ten_times_the_pace_of_time)
{
    // The core is asked as often as before, so each of its steps is ten times as long.
    life::Alone alone;
    Game game(ground(), {.seed = 6, .slice = 5 * hour}, alone);
    game.live(25 * day);
    in_order(game.world, "at ten times the pace");
    tests::Random random{2};
    const End cut = again(game, alone, cuts_at_random(random, begins, game.world.now(), 300));
    CHECK(cut.sum == life::hash(*game.state), "at the usual pace it is another life");
}

// Terrains a module brings to a game that goes on: they lie between those the save knows.
TEST(life_core, terrains_added_to_a_running_game)
{
    const Game& game = lived();
    const Ground wide = ground_of(rows(), {.places = 12});
    life::Alone alone;
    World world(wide.rules, wide.map);
    if (!load(world, *game.state, alone, nullptr, &game.map()))
        return;
    in_order(world, "with more terrains");

    const State& was = *game.state;
    const std::shared_ptr<const State> is = world.publish();
    const auto name = [](const life::Map& map, const Index place) -> xr_string {
        return place < map.places.size() ? map.places[place].name : "";
    };
    CHECK(living(*is) == living(was) && packs(*is) == packs(was), "%u people of %u, %u packs of %u", living(*is),
        living(was), packs(*is), packs(was));
    for (const Company& before : was.companies)
    {
        if (before.way == Way::Gone)
            continue;
        const Index i = is->company_keyed(before.key);
        CHECK(i != none, "the company %u is lost", before.key);
        if (i == none)
            continue;
        const Company& now = is->companies[i];
        for (const auto field : {&Company::home, &Company::place, &Company::goal})
            CHECK(name(*wide.map, now.*field) == name(game.map(), before.*field), "the company %u: %s instead of %s",
                before.key, name(*wide.map, now.*field).c_str(), name(game.map(), before.*field).c_str());
    }
    for (size_t i = 0; i < wide.map->places.size(); ++i)
        if (const Index before = game.map().place_named(wide.map->places[i].name.c_str()); before != none)
            CHECK(is->places[i].owner == was.places[before].owner, "%s has another owner",
                wide.map->places[i].name.c_str());
        else
            CHECK(is->places[i].owner == none8 && !is->places[i].stay, "somebody holds the new %s",
                wide.map->places[i].name.c_str());
    pass(world, 3 * day, alone);
    in_order(world, "three days with more terrains", true);
}

TEST(life_core, leaps_back_and_far)
{
    Morning one, other;
    one.after(day);
    const u64 sum = life::hash(*one.world.publish());
    const Time now = one.world.now();
    one.world.step({}, now - 12 * hour, one.alone);
    one.world.step({}, 0, one.alone);
    CHECK(one.world.now() == now && life::hash(*one.world.publish()) == sum, "a leap back changed something");

    // Sixty days at once and day by day, with nobody there to answer.
    one.after(60 * day);
    other.after(day);
    for (u32 days = 0; days < 60; ++days)
        other.after(day);
    CHECK(life::hash(*one.world.publish()) == life::hash(*other.world.publish()), "sixty days are not sixty days");
    in_order(one.world, "after a leap of sixty days", true);
}

namespace
{
template <typename Change>
xr_vector<Fact> census_with(const Change& change)
{
    xr_vector<Fact> census = ground().census;
    for (Fact& one : census)
        std::visit([&](auto& what) { change(what); }, one.what);
    return census;
}
template <class... Functions>
struct Overloaded : Functions...
{
    using Functions::operator()...;
};
template <class... Functions>
Overloaded(Functions...) -> Overloaded<Functions...>;
} // namespace

TEST(life_core, a_world_without_free_people)
{
    const xr_vector<Fact> census = census_with(Overloaded{
        [](fact::PersonHere& here) { here.evidence = u16(here.evidence | Evidence::SaysFixed); },
        [](fact::Lines& lines) { std::ranges::fill(lines.admitted, u8(0)); }, [](auto&) {}});
    life::Alone alone;
    Game game(ground(), {.seed = 13, .hazards = false, .lines = false}, alone, &census);
    const u32 people = living(*game.state);
    Brought brought;
    game.live(15 * day, [&](const Game& now) { brought(now); });
    CHECK(!brought.journeys, "%u journeys of people who never leave", brought.journeys);
    CHECK(living(*game.state) == people, "%u of %u are alive", living(*game.state), people);
    for (const Person& person : game.state->people)
        CHECK(!person.alive() || person.freedom == Freedom::Fixed, "somebody is free");
    in_order(game.world, "without free people");
}

TEST(life_core, a_world_led_by_scripts)
{
    life::Alone alone;
    const auto flagged = [](const u16 flag) {
        return census_with(Overloaded{
            [flag](fact::SquadHere& here) { here.flags = u16(here.flags | flag); }, [](auto&) {}});
    };
    // Whom a script leads the core never sends anywhere.
    const xr_vector<Fact> led = flagged(CompanyFlags::Held);
    Game held(ground(), {.seed = 14, .lines = false}, alone, &led);
    Brought brought;
    held.live(10 * day, [&](const Game& now) { brought(now); });
    CHECK(!brought.journeys && !brought.hunts, "%u journeys, %u hunts", brought.journeys, brought.hunts);
    in_order(held.world, "held by scripts");

    // Whose goal a script chooses goes where it says and nowhere else.
    const xr_vector<Fact> asked = flagged(CompanyFlags::Foreign);
    Game foreign(ground(), {.seed = 15, .lines = false}, alone, &asked);
    u32 answers = 0, strays = 0;
    foreign.live(10 * day, [&](const Game& now) {
        for (const Intent& said : now.said)
        {
            answers += std::holds_alternative<intent::Ask>(said.what);
            const auto* const go = std::get_if<intent::Go>(&said.what);
            const Index i = go ? now.state->company_keyed(said.key) : none;
            strays += i != none && now.state->companies[i].flags & CompanyFlags::Foreign && go->outing != none8;
        }
    });
    CHECK(answers && !strays, "asked %u times, %u journeys of their own", answers, strays);
    in_order(foreign.world, "with goals of scripts");
}

// ---- neutral numbers ------------------------------------------------------------------------------------------------

namespace
{
struct Mechanism
{
    const char* name;
    void (*neutral)(Rules&);
    bool (*rests)(const Game&, const Brought&);
};

constexpr Mechanism mechanisms[]{
    {"newcomers",
        [](Rules& r) {
            for (Community& row : r.communities)
                row.newcomers = 0;
        },
        [](const Game&, const Brought& b) { return !b.newcomers; }},
    {"growth of beasts",
        [](Rules& r) {
            for (life::Family& row : r.families)
                row.growth = 0;
        },
        [](const Game&, const Brought& b) { return !b.litters; }},
    {"harm of hazards",
        [](Rules& r) {
            for (life::Hazard& row : r.hazards)
                row.harm = row.hurts = row.turns = row.driven = row.migrating = 0;
        },
        [](const Game&, const Brought& b) { return !b.dead_of_hazards && !b.of(EntryKind::Turned); }},
    {"tension",
        [](Rules& r) {
            r.limit.tension_killed = r.limit.tension_robbed = r.limit.tension_place = r.limit.tension_day = 0;
            for (life::Pair& pair : r.pairs)
                pair.enmity = 0;
        },
        [](const Game& game, const Brought& b) {
            return !b.of(EntryKind::CampaignBegan) &&
                std::ranges::all_of(game.state->relations, [](const life::Relation& pair) { return !pair.tension; });
        }},
    {"drift of relations",
        [](Rules& r) {
            for (life::Pair& pair : r.pairs)
                pair.least = pair.most = pair.relation;
        },
        [](const Game& game, const Brought&) {
            const Rules& r = game.rules();
            for (size_t i = 0; i < r.pairs.size(); ++i)
                if (game.state->relations[i].value != r.pairs[i].relation)
                    return false;
            return true;
        }},
    {"losses of a fight", [](Rules& r) { r.limit.losses = 0; },
        [](const Game&, const Brought& b) { return !b.of(EntryKind::Killed); }},
    {"caravans", [](Rules& r) { r.limit.order_below = 0; },
        [](const Game&, const Brought& b) { return !b.of(EntryKind::Delivered) && !b.of(EntryKind::CaravanLost); }},
    {"marks of deeds",
        [](Rules& r) { r.zone.nest_destroyed = r.zone.outpost_day = r.zone.base = 0; },
        [](const Game& game, const Brought&) {
            return std::ranges::all_of(
                game.state->regions, [](const life::RegionState& region) { return !region.mark; });
        }},
    {"the air", [](Rules& r) { r.stories.clear(); }, [](const Game&, const Brought& b) { return !b.told; }},
};
} // namespace

TEST(life_core, neutral_numbers_leave_no_trace)
{
    constexpr size_t count = std::size(mechanisms);
    struct Answer
    {
        bool rests = false;
        xr_vector<xr_string> faults;
    };
    std::vector<Answer> answers(count);
    const Ground& made = ground();
    side_by_side(count, [&](const size_t i) {
        Ground neutral = made;
        neutral.rules = changed(rows(), mechanisms[i].neutral).rules;
        life::Alone alone;
        Game game(neutral, {.seed = 17}, alone);
        Brought brought;
        game.live(12 * day, [&](const Game& now) { brought(now); });
        answers[i] = {mechanisms[i].rests(game, brought), game.world.check()};
    });
    for (size_t i = 0; i < count; ++i)
    {
        CHECK(answers[i].rests, "%s: with neutral numbers it still does something", mechanisms[i].name);
        for (const xr_string& fault : answers[i].faults)
            CHECK(fault.empty(), "%s: %s", mechanisms[i].name, fault.c_str());
    }
}

// Rows that weigh nothing are rows that are not there, byte for byte.
TEST(life_core, what_weighs_nothing_is_not_there)
{
    using Change = void (*)(Rules&);
    constexpr std::pair<Change, Change> pairs[]{
        {[](Rules& r) {
             for (life::Dream& row : r.dreams)
                 row.weight = 0;
         },
            [](Rules& r) { r.dreams.clear(); }},
        {[](Rules& r) {
             for (life::Origin& row : r.origins)
                 row.weight = 0;
         },
            [](Rules& r) { r.origins.clear(); }},
    };
    u64 sums[std::size(pairs)][2]{};
    side_by_side(2 * std::size(pairs), [&](const size_t i) {
        Ground one = ground();
        one.rules = changed(rows(), i % 2 ? pairs[i / 2].second : pairs[i / 2].first).rules;
        life::Alone alone;
        Game game(one, {.seed = 18}, alone);
        game.live(6 * day);
        sums[i / 2][i % 2] = life::hash(*game.state);
    });
    CHECK(sums[0][0] == sums[0][1], "dreams");
    CHECK(sums[1][0] == sums[1][1], "origins");
}

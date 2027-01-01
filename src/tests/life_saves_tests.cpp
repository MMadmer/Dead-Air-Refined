// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The life in a save (docs/dead-air/SAVE_COMPATIBILITY.md; LIFE.md, 15): what is written is read
// to the last field, what is no good is refused as a whole, a life goes on among other people and with other data than
// it was saved with, and a save without one gets one. With --game the saves of that installation take part; they are
// only read.
#include "xrCore/xrCore.h"

#include "life_worlds.h"

#include "xrGame/alife/save_extension_gameplay.h"
#include "xrGame/base/save_extension_chunk_ids.h"

#include <cstring>
#include <filesystem>
#include <memory>
#include <system_error>
#include <thread>
#include <utility>

namespace
{
using namespace worlds;
namespace record = life::record;

struct Piece // of a save
{
    const char* name;
    u32 chunk;
    xr_vector<u8> record::Bytes::*bytes;
};
constexpr Piece pieces[]{{"the Zone", SaveExtensionChunkIds::LifeZone, &record::Bytes::zone},
    {"the world", SaveExtensionChunkIds::LifeWorld, &record::Bytes::world},
    {"the journal", SaveExtensionChunkIds::LifeJournal, &record::Bytes::journal}};

// Three days in the presence of the player.
const Game& lived()
{
    static life::Alone alone;
    static const std::unique_ptr<Game> game = [] {
        auto made = std::make_unique<Game>(ground(), Course{.seed = 23}, alone);
        made->live(3 * day);
        return made;
    }();
    return *game;
}

// The same life once more, up to a moment.
std::unique_ptr<World> lived_until(const Time at)
{
    const Game& game = lived();
    life::Alone alone;
    auto world = std::make_unique<World>(game.ground().rules, game.ground().map);
    world->compose(game.beginning, game.started, alone);
    replay(*world, game.entered, at, alone);
    return world;
}

struct Loaded
{
    bool good = false;
    State state;
    record::Pending pending;
    xr_vector<u8> asleep;
    xr_string why;
};

record::Bytes saved(const State& state, const Rules& rules, const life::Map& map, const record::Pending& pending = {},
    const std::span<const u8> asleep = {})
{
    record::Bytes bytes;
    record::write(state, pending, rules, map, asleep, bytes);
    return bytes;
}

Loaded loaded(const record::Bytes& bytes, const Rules& rules, const life::Map& map)
{
    Loaded out;
    out.good = record::read(bytes, rules, map, out.state, out.pending, out.asleep, out.why);
    CHECK(out.good, "refused: %s", out.why.c_str());
    return out;
}

void refused(const record::Bytes& bytes, const std::string& what)
{
    const Game& game = lived();
    Loaded out;
    out.state.seed = 77;
    const bool good =
        record::read(bytes, game.rules(), game.map(), out.state, out.pending, out.asleep, out.why);
    CHECK(!good, "%s: taken for a life", what.c_str());
    CHECK(good || !out.why.empty(), "%s: refused without a word", what.c_str());
    CHECK(good || (out.state.seed == 77 && out.state.people.empty()), "%s: a part was read all the same", what.c_str());
}

bool same_chunks(const record::Bytes& a, const record::Bytes& b)
{
    return std::ranges::all_of(pieces, [&](const Piece& piece) { return a.*piece.bytes == b.*piece.bytes; });
}

template <typename Row>
bool same_rows(const xr_vector<Row>& a, const xr_vector<Row>& b)
{
    static_assert(std::has_unique_object_representations_v<Row>);
    return a.size() == b.size() && (a.empty() || !std::memcmp(a.data(), b.data(), a.size() * sizeof(Row)));
}

xr_vector<u8> raw(const std::span<const Fact> facts)
{
    xr_vector<u8> bytes;
    record::write(facts, bytes);
    return bytes;
}

std::vector<Index> members(const State& s, const Company& company)
{
    std::vector<Index> all;
    for (Index i = company.first; i < s.people.size(); i = s.people[i].next)
        all.push_back(i);
    return all;
}

u32 key_of(const State& s, const Person& person)
{
    return person.company < s.companies.size() ? s.companies[person.company].key : 0;
}

// Another life that goes on with a state out of a save.
std::unique_ptr<World> resumed(const std::shared_ptr<const Rules>& rules, const std::shared_ptr<const life::Map>& map,
    State&& state, const std::span<const Fact> census, const char* const when)
{
    life::Alone alone;
    auto world = std::make_unique<World>(rules, map);
    world->resume(std::move(state), census, alone);
    in_order(*world, when);
    return world;
}

void goes_on(World& world, const char* const when)
{
    life::Alone alone;
    world.step({}, world.now() + day, alone);
    in_order(world, when);
}

// ---- a state with everything in it ----------------------------------------------------------------------------------

// The rows of the ground with two stories more: without any there is no line of the air.
const Rules& telling()
{
    static const Rows told = changed(rows(), [](Rules& rules) {
        for (const char* const name : {"a_lost_hat", "a_cold_night"})
        {
            life::Story& story = rules.stories.emplace_back();
            story.name = name;
            story.first_remark = u16(rules.remarks.size());
            for (const char* const line : {"/1/0", "/2/0"})
            {
                life::Remark& remark = rules.remarks.emplace_back();
                remark.step = u8(++story.remarks);
                remark.words = {u32(rules.texts.size()), 1};
                rules.texts.push_back(story.name + line);
            }
        }
    });
    return *told.rules;
}

// After three days and with a row more in every table: some of them are empty most of the time.
State full()
{
    const Rules& r = telling();
    State s = *lived().state;
    std::vector<size_t> people, companies;
    for (size_t i = 0; i < s.people.size(); ++i)
        if (s.people[i].alive())
            people.push_back(i);
    for (size_t i = 0; i < s.companies.size(); ++i)
        if (s.companies[i].way != Way::Gone)
            companies.push_back(i);
    if (people.size() < 2 || companies.size() < 2)
    {
        CHECK(false, "%zu people and %zu companies are no world", people.size(), companies.size());
        return s;
    }
    const Serial one = s.people[people.front()].serial, other = s.people[people.back()].serial;
    const Index ours = Index(companies.front()), theirs = Index(companies.back());
    const u32 first = s.companies[ours].key, second = s.companies[theirs].key;
    const u8 last = u8(r.communities.size() - 1);

    const u32 name = u32(s.text.size());
    for (const char letter : "Whoever left")
        s.text.push_back(letter);
    const auto entry = [&](const EntryKind kind, const u32 about, const u8 flags) {
        s.journal.push_back({.number = s.next_entry++, .time = s.now, .kind = kind, .cause = Cause::Person,
            .weight = 60, .flags = flags, .place = 1, .vertex = 1, .who = one, .whom = other, .about = about,
            .amount = -3});
        return s.journal.back().number;
    };
    const u32 fought = entry(EntryKind::Fought, second, life::EntryFlags::Company | life::EntryFlags::Kept);
    entry(EntryKind::Hunted, 0, life::EntryFlags::Beasts);
    entry(EntryKind::Joined, last, life::EntryFlags::Community);
    entry(EntryKind::Told, name, 0);

    life::Past& past = s.pasts[people.front()];
    past.ties[0] = {other, 40, life::TieKind::Debtor, 1};
    past.memories[0] = {fought, u8(life::Part::Did), 60, 1};
    s.departed.push_back({s.next_serial++, name, fought});
    s.known[ours].entries[0] = s.places[0].board[0] = fought;
    s.absent.push_back({.company = second, .who = other, .home = 2, .place = 1, .missed = s.now});
    s.campaigns[0] = {.attacker = 0, .defender = last, .stage = life::WarStage::March, .tries = 2, .stake = 2,
        .base = 0, .began = s.now, .next = s.now + day, .sent = 3, .alive = 9};
    s.truces.push_back({first, second, s.now + day});
    s.relations.back().untold = -3;
    life::Fight& fight = s.fights.emplace_back();
    fight.key = s.next_fight++;
    fight.sides[0][0] = ours;
    fight.sides[1][0] = theirs;
    fight.place = fight.vertex = 1;
    fight.began_with[0] = 3;
    fight.next = s.now + minute;
    s.vacancies.push_back({.place = 0, .calling = 0, .community = 0, .was = one, .section = name,
        .comes = s.now + day, .since = s.now, .company = first});
    s.births.push_back({.intent = s.next_intent++, .place = 0, .from = 1, .community = 0,
        .vacancy = u16(s.vacancies.size() - 1), .since = s.now});
    s.pursuits.push_back({first, other, s.now + day});
    s.offers.push_back({.key = s.next_offer++, .kind = life::OfferKind::Goods, .good = 2, .taken = true, .giver = one,
        .place = 0, .amount = 3, .pay = 250, .until = s.now + day});

    const u32 text = r.remarks[r.stories.back().first_remark].words.first;
    s.stories_at.assign(r.stories.size(), s.now);
    s.words_used.assign(r.remarks.size(), 1);
    s.talks.push_back({.key = s.air.next_talk++, .began = s.now, .next = s.now + minute, .until = s.now + hour,
        .cast = {one, other}, .entry = fought, .amount = 100, .marks = {1, 2}, .helper = second,
        .need = s.offers.back().key, .row = Index(r.stories.size() - 1), .place = 1, .flags = life::TalkFlags::Asks,
        .step = 1, .call = life::CallKind::Goods, .motive = life::Motive::Pay});
    s.said.push_back({.number = s.air.next_said++, .time = s.now, .who = one, .to = other, .talk = s.talks.back().key,
        .text = text, .amount = 7, .cast = {one, other}, .place = 1, .loud = 30});
    return s;
}

template <typename Any>
xr_vector<Any> one_of_each()
{
    return []<size_t... I>(std::index_sequence<I...>) {
        return xr_vector<Any>{Any(std::in_place_index<I>)...};
    }(std::make_index_sequence<std::variant_size_v<Any>>());
}

// A fact and an intent of every kind, those with names filled in, and what the last hours of the world brought.
record::Pending waiting()
{
    const Game& game = lived();
    const size_t columns = game.ground().columns();
    record::Pending pending;
    const auto tell = [&](fact::Any&& what) { pending.facts.push_back({game.state->now, std::move(what)}); };
    for (fact::Any& what : one_of_each<fact::Any>())
    {
        // (Without its columns it would come back with them.)
        if (auto* const lines = std::get_if<fact::Lines>(&what))
            lines->admitted.assign(columns, 0);
        tell(std::move(what));
    }
    tell(fact::PersonHere{.object = 205, .squad = 101, .section = 21, .community = 0, .calling = 1, .rank = 900,
        .health = 40, .online = true, .evidence = Evidence::Leads, .purse = 70000, .home = 1, .reputation = -5,
        .panic = -30, .said_traits = 3, .traits = {1, -2, 0, 0, 5}, .name = "A newcomer", .profile = "a_newcomer",
        .succession = "somebody_for_a_role"});
    tell(fact::Lines{.place = 0, .admitted = xr_vector<u8>(columns, 1)});
    tell(fact::Told{.place = 1, .who = life::the_player, .weight = 40, .text = "st_example", .amount = -1});
    tell(fact::Order{.squad = 101, .place = 2, .until = begins + 9 * day, .hold = true, .owner = 5});
    tell(fact::Bring{.source = 1, .home = 0, .community = 0, .squad = "somebody_for_a_role"});
    tell(fact::Fell{{.object = 204, .squad = 101, .killer = 0, .cause = Cause::Player, .place = 1}, {201, 202}, {203}});
    pending.facts.insert(pending.facts.end(),
        game.entered.end() - std::min<ptrdiff_t>(200, std::ssize(game.entered)), game.entered.end());

    const auto want = [&](intent::Any&& what) {
        pending.intents.push_back({.number = u32(pending.intents.size() + 1), .time = game.state->now, .object = 101,
            .generation = 3, .serial = 5, .key = 6, .what = std::move(what)});
    };
    for (intent::Any& what : one_of_each<intent::Any>())
        want(std::move(what));
    want(intent::Go{.goal = 1, .outing = 0});
    want(intent::Do{.seat = 1, .activity = 0, .from = begins, .until = begins + hour});
    want(intent::Bear{.place = 0, .from = 1, .community = 0, .since = begins});
    want(intent::Perform{.act = intent::Act::Toll, .other = 102, .until = begins, .place = 1, .amount = 300});
    return pending;
}
} // namespace

// ---- a save and its load --------------------------------------------------------------------------------------------

TEST(life_saves, what_is_written_is_read)
{
    const life::Map& map = lived().map();
    const State s = full();
    const record::Pending pending = waiting();
    const record::Bytes bytes = saved(s, telling(), map, pending);
    for (const Piece& piece : pieces)
    {
        const xr_vector<u8>& chunk = bytes.*piece.bytes;
        const bool dated = chunk.size() > 4 && chunk[0] == record::version && !chunk[1] && !chunk[2] && !chunk[3];
        CHECK(dated, "%s does not begin with its version", piece.name);
    }

    const Loaded back = loaded(bytes, telling(), map);
    if (!back.good)
        return;
    CHECK(likeness(back.state) == likeness(s), "it is another world");
    CHECK(same_rows(back.state.departed, s.departed), "those who have gone are others");
    CHECK(same_rows(back.state.absent, s.absent), "those who are waited for are others");
    CHECK(back.state.next_intent == s.next_intent && back.state.generation == s.generation, "it counts anew");
    const life::Player &is = back.state.player, &was = s.player;
    CHECK(is.vertex == was.vertex && is.place == was.place && is.level == was.level &&
            is.community == was.community && is.step == was.step && is.asleep == was.asleep,
        "the player is elsewhere");
    CHECK(back.asleep.empty(), "%zu bytes sleep though everything is there", back.asleep.size());
    CHECK(raw(back.pending.facts) == raw(pending.facts), "%zu facts of %zu, or others", back.pending.facts.size(),
        pending.facts.size());
    CHECK(back.pending.intents.size() == pending.intents.size(), "%zu intents of %zu", back.pending.intents.size(),
        pending.intents.size());

    const record::Bytes again = saved(back.state, telling(), map, back.pending, back.asleep);
    CHECK(same_chunks(again, bytes), "saved once more it is another save");
}

TEST(life_saves, what_waits_goes_on_after_a_load)
{
    const Game& game = lived();
    const Time at = begins + 30 * hour + 7 * minute;
    const std::unique_ptr<World> first = lived_until(at);
    const auto rest = std::ranges::upper_bound(game.entered, at, {}, &Fact::time);
    record::Pending pending;
    pending.facts.assign(rest, game.entered.end());
    CHECK(!pending.facts.empty(), "nothing waits");

    Loaded back = loaded(saved(*first->publish(), game.rules(), game.map(), pending), game.rules(), game.map());
    if (!back.good)
        return;
    const xr_vector<Fact> census = census_of(back.state);
    const std::unique_ptr<World> second =
        resumed(game.ground().rules, game.ground().map, std::move(back.state), census, "a loaded world");
    life::Alone alone;
    replay(*second, back.pending.facts, game.world.now(), alone);
    CHECK(likeness(*second->publish()) == likeness(*game.state), "it went on otherwise");
}

// Whoever saves and loads every few hours lives in the same world as one who never does.
TEST(life_saves, saved_and_loaded_over_and_over)
{
    const Game& game = lived();
    const Time end = game.world.now();
    life::Alone alone;
    auto world = std::make_unique<World>(game.ground().rules, game.ground().map);
    world->compose(game.beginning, game.started, alone);
    auto from = game.entered.begin();
    const auto go = [&](const Time to) {
        const auto until = std::ranges::upper_bound(from, game.entered.end(), to, {}, &Fact::time);
        replay(*world, {from, until}, to, alone);
        from = until;
    };
    for (Time at = begins + 5 * hour; at < end; at += 5 * hour + 13 * minute)
    {
        go(at);
        auto next = std::make_unique<World>(game.ground().rules, game.ground().map);
        if (!load(*next, *world->publish(), alone))
            return;
        world = std::move(next);
    }
    go(end);
    CHECK(likeness(*world->publish()) == likeness(*game.state), "the loads have changed it");
    in_order(*world, "after many loads");
}

// The writer's thread has a state nobody changes, while the life goes on.
TEST(life_saves, written_while_the_life_goes_on)
{
    const Game& game = lived();
    const std::unique_ptr<World> world = lived_until(begins + day);
    const std::shared_ptr<const State> state = world->publish();
    const record::Bytes before = saved(*state, game.rules(), game.map());
    record::Bytes beside;
    std::thread writer([&] { beside = saved(*state, game.rules(), game.map()); });
    goes_on(*world, "beside a writer");
    writer.join();
    CHECK(same_chunks(before, beside), "it was written as it is now and not as it was");
}

// ---- what is no good ------------------------------------------------------------------------------------------------

TEST(life_saves, absent_cut_and_newer_chunks_are_refused)
{
    const Game& game = lived();
    const record::Bytes whole_one = saved(*game.state, game.rules(), game.map(), waiting());
    refused({}, "no chunk at all");
    tests::Random random{31};
    for (const Piece& piece : pieces)
    {
        const std::string name = piece.name;
        const xr_vector<u8>& chunk = whole_one.*piece.bytes;
        record::Bytes damaged = whole_one;
        xr_vector<u8>& changed_one = damaged.*piece.bytes;

        changed_one.clear();
        refused(damaged, name + " is absent");
        for (const u32 is : {0u, record::version + 1, 0xffffffffu})
        {
            changed_one = chunk;
            std::memcpy(changed_one.data(), &is, sizeof(is));
            refused(damaged, name + " is of version " + std::to_string(is));
        }
        changed_one = chunk;
        changed_one.push_back(0);
        refused(damaged, name + " has a byte too many");
        for (u32 i = 0; i < 60; ++i)
        {
            const size_t length = i < 12 ? i + 1 : i < 20 ? chunk.size() - (i - 11) : random.below(u32(chunk.size()));
            changed_one.assign(chunk.begin(), chunk.begin() + ptrdiff_t(std::min(length, chunk.size() - 1)));
            refused(damaged, name + " is cut at " + std::to_string(changed_one.size()));
        }
    }
}

// Damage that no length and no index tells of is a life with other numbers in it: it can be saved and read again.
TEST(life_saves, changed_bytes_are_refused_or_read)
{
    const Game& game = lived();
    const record::Bytes whole_one = saved(*game.state, game.rules(), game.map(), waiting());
    tests::Random random{37};
    u32 taken = 0;
    constexpr u32 times = 400;
    for (u32 i = 0; i < times; ++i)
    {
        record::Bytes damaged = whole_one;
        const Piece& piece = pieces[i % std::size(pieces)];
        xr_vector<u8>& chunk = damaged.*piece.bytes;
        const u32 at = random.below(u32(i % 2 ? chunk.size() : std::min<size_t>(chunk.size(), 2000)));
        chunk[at] ^= u8(1 + random.below(255));

        Loaded out;
        if (!record::read(damaged, game.rules(), game.map(), out.state, out.pending, out.asleep, out.why))
        {
            CHECK(!out.why.empty(), "%s, byte %u: refused without a word", piece.name, at);
            continue;
        }
        ++taken;
        const record::Bytes again = saved(out.state, game.rules(), game.map(), out.pending, out.asleep);
        Loaded once_more;
        const bool good = record::read(again, game.rules(), game.map(), once_more.state, once_more.pending,
            once_more.asleep, once_more.why);
        CHECK(good, "%s, byte %u: read, and not again: %s", piece.name, at, once_more.why.c_str());
    }
    CHECK(taken && taken < times, "%u of %u are read", taken, times);
}

TEST(life_saves, facts_alone)
{
    const xr_vector<Fact> facts = waiting().facts;
    const std::span<const Fact> few = std::span(facts).first(std::variant_size_v<fact::Any> + 5);
    const xr_vector<u8> bytes = raw(few);
    xr_vector<Fact> back;
    const bool good = record::read(bytes, back);
    CHECK(good && back.size() == few.size() && raw(back) == bytes, "%zu facts of %zu, or others", back.size(),
        few.size());
    for (size_t length = 0; length < bytes.size(); ++length)
    {
        const bool taken = record::read(std::span(bytes).first(length), back);
        CHECK(!taken, "%zu bytes of %zu are taken for all", length, bytes.size());
    }
    xr_vector<u8> newer = bytes;
    ++newer[0];
    CHECK(!record::read(newer, back), "of a newer version");
}

// ---- who is there ---------------------------------------------------------------------------------------------------

// A record is held against the objects of the save: whoever is not among them has gone and nobody mourns him, a number
// that was given to another is another man, and all the others go on with their lives.
TEST(life_saves, who_is_there_has_the_last_word)
{
    const Game& game = lived();
    const State& s = *game.state;
    std::vector<const Company*> groups;
    for (const Company& company : s.companies)
        if (company.way != Way::Gone && company.family == none8 && company.object != 0xffff && company.count >= 3 &&
            members(s, company).size() == company.count)
            groups.push_back(&company);
    if (groups.size() < 3)
    {
        CHECK(false, "%zu companies of three", groups.size());
        return;
    }
    const Company &halved = *groups[0], &joined = *groups[1], &lost = *groups[2];
    const Index missing = members(s, halved)[1], replaced = members(s, halved)[2], renamed = members(s, joined)[1];
    constexpr u16 stranger = 60000; // above the numbers the game gives

    xr_vector<Fact> census = census_of(s);
    std::erase_if(census, [&](const Fact& told) {
        if (const auto* const squad = std::get_if<fact::SquadHere>(&told.what))
            return squad->object == lost.object;
        const auto* const here = std::get_if<fact::PersonHere>(&told.what);
        return here && (here->object == s.people[missing].object || here->squad == lost.object);
    });
    for (Fact& told : census)
        if (auto* const here = std::get_if<fact::PersonHere>(&told.what))
        {
            if (here->object == s.people[replaced].object)
            {
                ++here->section;
                here->name = "Somebody else";
            }
            else if (here->object == s.people[renamed].object)
                here->name = "Another one";
        }
    census.push_back({s.now, fact::PersonHere{.object = stranger, .squad = joined.object, .section = 1,
        .community = joined.community, .name = "A newcomer", .profile = "a_newcomer"}});

    const std::unique_ptr<World> world =
        resumed(game.ground().rules, game.ground().map, State(s), census, "with other people there");
    const std::shared_ptr<const State> t = world->publish();
    for (size_t i = 0; i < s.people.size(); ++i)
    {
        const Person& was = s.people[i];
        if (!was.alive() || was.object == 0xffff)
            continue;
        const bool stays = i != missing && i != replaced && i != renamed && key_of(s, was) != lost.key;
        const Index now = t->person(was.serial);
        CHECK((now != none) == stays, "person %u %s", was.serial, stays ? "is lost" : "is still there");
        if (!stays || now == none)
            continue;
        const Person& is = t->people[now];
        CHECK(is.object == was.object && is.rank == was.rank && is.purse == was.purse && is.home == was.home &&
                key_of(*t, is) == key_of(s, was) &&
                !xr_strcmp(t->name(t->pasts[now].name), s.name(s.pasts[i].name)),
            "person %u is another one", was.serial);
    }
    CHECK(t->company_keyed(lost.key) == none, "a squad that is gone goes on");

    const std::pair<u16, const char*> strangers[]{{s.people[replaced].object, "Somebody else"},
        {s.people[renamed].object, "Another one"}, {stranger, "A newcomer"}};
    for (const auto& [object, name] : strangers)
    {
        const Index now = t->person_of(object);
        CHECK(now != none, "%s is not there", name);
        if (now == none)
            continue;
        CHECK(t->people[now].serial >= s.next_serial, "%s has the life of another", name);
        CHECK(!xr_strcmp(t->name(t->pasts[now].name), name), "%s is called %s", name, t->name(t->pasts[now].name));
        CHECK(key_of(*t, t->people[now]) == (object == s.people[replaced].object ? halved.key : joined.key),
            "%s is with others", name);
    }
    for (const life::Entry& entry : t->journal)
    {
        const bool mourns = entry.kind == EntryKind::Killed || entry.kind == EntryKind::Lost ||
            entry.kind == EntryKind::Left || entry.kind == EntryKind::Missing || entry.kind == EntryKind::FoundDead;
        CHECK(entry.number < s.next_entry || !mourns, "entry %u tells of a load, kind %u", entry.number,
            u32(entry.kind));
    }
    goes_on(*world, "a day after a load with other people");
}

// Who was given a new body is known by it after a load, with his name, his ties and all that was.
TEST(life_saves, a_new_body_is_the_same_man)
{
    const Game& game = lived();
    const std::unique_ptr<World> world = lived_until(begins + day);
    const std::shared_ptr<const State> before = world->publish();
    const auto somebody = std::ranges::find_if(before->people,
        [](const Person& person) { return person.alive() && person.object != 0xffff && person.company != none; });
    if (somebody == before->people.end())
    {
        CHECK(false, "nobody lives");
        return;
    }
    const Serial serial = somebody->serial;
    constexpr u16 body = 60000;
    constexpr u32 section = 4711;
    const Fact done[]{{world->now(), fact::Done{.serial = serial, .object = body, .section = section}}};
    life::Alone alone;
    world->step(done, world->now() + 1, alone);

    const std::shared_ptr<const State> s = world->publish();
    xr_vector<Fact> census = census_of(*s);
    for (Fact& told : census)
        if (auto* const here = std::get_if<fact::PersonHere>(&told.what); here && here->object == body)
            here->section = section;
    Loaded back = loaded(saved(*s, game.rules(), game.map()), game.rules(), game.map());
    const std::shared_ptr<const State> t =
        resumed(game.ground().rules, game.ground().map, std::move(back.state), census, "with a new body")->publish();
    const Index now = t->person_of(body);
    CHECK(now != none, "his new body is nobody's");
    CHECK(now == none || t->people[now].serial == serial, "person %u became person %u", serial, t->people[now].serial);
}

// Saves of the base game, of every release before the life and ones whose chunks were lost: the world is made out of
// who is there, always the same one of the same save.
TEST(life_saves, a_save_without_a_life_gets_one)
{
    const Ground& here = ground();
    life::Alone alone;
    const auto composed = [&](const u64 seed) {
        auto world = std::make_unique<World>(here.rules, here.map);
        world->compose({.seed = seed, .start = s64(begins) * 1000, .now = begins + 40 * day, .fresh = false},
            here.census, alone);
        in_order(*world, "an old save");
        return world;
    };
    const std::unique_ptr<World> once = composed(5), again = composed(5), other = composed(6);
    const std::shared_ptr<const State> state = once->publish();
    CHECK(life::hash(*state) == life::hash(*again->publish()), "loaded twice it is two worlds");
    CHECK(life::hash(*state) != life::hash(*other->publish()), "another save is the same world");
    const auto people = std::ranges::count_if(
        here.census, [](const Fact& told) { return std::holds_alternative<fact::PersonHere>(told.what); });
    CHECK(living(*state) == u32(people), "%u of %zd people live", living(*state), ptrdiff_t(people));
    goes_on(*once, "a day after an old save");

    const Loaded back = loaded(saved(*once->publish(), *here.rules, *here.map), *here.rules, *here.map);
    CHECK(likeness(back.state) == likeness(*once->publish()), "its first save is of another world");
}

// ---- other data -----------------------------------------------------------------------------------------------------

// A module that is gone takes its people along, and brings them back as they were.
TEST(life_saves, whom_nobody_brings_sleeps_and_wakes)
{
    const Game& game = lived();
    const State& s = *game.state;
    const life::Map& map = game.map();
    u8 gone = none8;
    u32 most = 0;
    for (u8 i = 0; i < s.populations.size(); ++i)
        if (const u32 alive = s.populations[i].alive; alive > most && alive <= Limits::sleeping * 2 / 5)
            gone = i, most = alive;
    if (gone == none8)
    {
        CHECK(false, "nobody can be left out");
        return;
    }
    const Rows without = changed(rows(), [&](Rules& rules) { rules.communities[gone].name = "nobody_brings_it"; });

    Loaded less = loaded(saved(s, game.rules(), map), *without.rules, map);
    const size_t slept = less.asleep.size();
    CHECK(slept, "nobody sleeps");
    CHECK(living(less.state) == living(s) - most, "%u live without %u of %u", living(less.state), most, living(s));
    CHECK(less.state.populations[gone].alive == 0, "some of whom nobody brings live on");
    const record::Bytes bytes = saved(less.state, *without.rules, map, {}, less.asleep);
    const xr_vector<Fact> fewer = census_of(less.state);
    goes_on(*resumed(without.rules, game.ground().map, std::move(less.state), fewer, "without a community"),
        "a day without a community");

    Loaded back = loaded(bytes, game.rules(), map);
    CHECK(back.asleep.size() < slept / 4, "%zu of %zu bytes still sleep", back.asleep.size(), slept);
    const std::unique_ptr<World> world =
        resumed(game.ground().rules, game.ground().map, std::move(back.state), census_of(s), "with all of them again");
    const std::shared_ptr<const State> t = world->publish();
    CHECK(living(*t) == living(s), "%u of %u live again", living(*t), living(s));
    for (size_t i = 0; i < s.people.size(); ++i)
    {
        const Person& was = s.people[i];
        if (!was.alive() || was.object == 0xffff)
            continue;
        const Index now = t->person(was.serial);
        CHECK(now != none, "person %u of %s never woke", was.serial,
            game.rules().communities[was.community].name.c_str());
        if (now == none)
            continue;
        const Person& is = t->people[now];
        const life::Past &past = t->pasts[now], &before = s.pasts[i];
        CHECK(is.object == was.object && is.community == was.community && is.rank == was.rank && is.purse == was.purse,
            "person %u is another one", was.serial);
        CHECK(!std::memcmp(is.traits, was.traits, sizeof(is.traits)) &&
                !std::memcmp(past.ties, before.ties, sizeof(past.ties)) && past.entered == before.entered &&
                !xr_strcmp(t->name(past.name), s.name(before.name)),
            "person %u has another past", was.serial);
        // (A dream of whom nobody brought ended for those who were awake.)
        CHECK(was.community != gone || past.dream == before.dream, "person %u dreams of something else", was.serial);
        CHECK(key_of(*t, is) == key_of(s, was), "person %u is with company %u and was with %u", was.serial,
            key_of(*t, is), key_of(s, was));
    }
    goes_on(*world, "a day after they are back");
}

// There is an end to it: a save does not grow for ever with what nobody brings.
TEST(life_saves, no_more_sleep_than_a_save_may_hold)
{
    const Game& game = lived();
    const life::Map& map = game.map();
    const Rows without = changed(rows(), [](Rules& rules) {
        for (life::Community& community : rules.communities)
            community.name += "_of_another_mod";
    });
    Loaded less = loaded(saved(*game.state, game.rules(), map), *without.rules, map);
    CHECK(!living(less.state), "%u live among communities they do not know", living(less.state));
    size_t first = 0;
    for (u32 i = 0; i < 4; ++i)
    {
        const record::Bytes bytes = saved(less.state, *without.rules, map, {}, less.asleep);
        first = first ? first : bytes.world.size();
        CHECK(bytes.world.size() <= first, "saved %u times it holds %zu bytes, and %zu at first", i + 1,
            bytes.world.size(), first);
        const u32 woken = living(loaded(bytes, game.rules(), map).state);
        CHECK(woken <= Limits::sleeping, "%u wake", woken);
        less = loaded(bytes, *without.rules, map);
        CHECK(!less.asleep.empty(), "after %u saves nobody sleeps", i + 1);
    }
}

// Rows are meant by their names: in data that count them otherwise the life is the same.
TEST(life_saves, rows_in_another_order)
{
    const Game& game = lived();
    const State& s = *game.state;
    const life::Map& map = game.map();
    const Rows other = changed(rows(), [](Rules& rules) {
        const auto turn = [](auto&... tables) { (std::ranges::reverse(tables), ...); };
        turn(rules.communities, rules.families, rules.squads, rules.callings, rules.activities, rules.outings,
            rules.dreams, rules.origins, rules.hazards);
    });
    const Loaded there = loaded(saved(s, game.rules(), map), *other.rules, map);
    CHECK(there.asleep.empty(), "%zu bytes sleep though every row is there", there.asleep.size());
    for (const Person& was : s.people)
    {
        if (!was.alive())
            continue;
        const Index now = there.state.person(was.serial);
        CHECK(now != none, "person %u is lost", was.serial);
        if (now == none)
            continue;
        const Person& is = there.state.people[now];
        CHECK(other.rules->communities[is.community].name == game.rules().communities[was.community].name,
            "person %u has gone over", was.serial);
        const auto calling = [](const Rules& rules, const Person& person) {
            return person.calling < rules.callings.size() ? rules.callings[person.calling].name : xr_string();
        };
        CHECK(calling(*other.rules, is) == calling(game.rules(), was), "person %u has another calling", was.serial);
    }

    const Loaded back = loaded(saved(there.state, *other.rules, map), game.rules(), map);
    CHECK(likeness(back.state) == likeness(s), "back among its own rows it is another world");
}

// A level with all its terrains goes by other names, as when another version of the world is played on: whoever is
// there is asked what he does now, and nobody is lost.
TEST(life_saves, places_that_are_no_more)
{
    const Game& game = lived();
    const State& s = *game.state;
    const Index changed_level = Index(s.player.level ? 0 : 1);
    const auto other = std::make_shared<life::Map>(game.map());
    other->levels[changed_level].name += "_anew";
    for (life::Place& place : other->places)
        if (place.level == changed_level)
            place.name += "_anew";
    life::Alone alone;
    other->finish(alone);

    Loaded back = loaded(saved(s, game.rules(), game.map()), game.rules(), *other);
    CHECK(living(back.state) == living(s), "%u of %u live", living(back.state), living(s));
    const std::unique_ptr<World> world =
        resumed(game.ground().rules, other, std::move(back.state), census_of(s), "with a level that is another one");
    const std::shared_ptr<const State> t = world->publish();
    CHECK(living(*t) == living(s), "%u of %u live", living(*t), living(s));
    goes_on(*world, "a day with a level that is another one");
    (void)loaded(saved(*world->publish(), game.rules(), *other), game.rules(), game.map());
}

// ---- the file -------------------------------------------------------------------------------------------------------

// A chunk of a later build stays as it is to the last byte; one of ours is written anew, or stays when the life is not
// up yet; what belongs to others is not touched.
TEST(life_saves, chunks_in_the_file_of_a_save)
{
    using namespace SaveExtensionContainer;
    const Game& game = lived();
    const record::Bytes bytes = saved(*game.state, game.rules(), game.map());
    constexpr u32 of_nobody = 0x41414141;
    const xr_vector<u8> newer{9, 8, 7, 6}, older{1, 2, 3};
    ChunkList chunks{{SaveExtensionChunkIds::LifeZone, 2, 0, newer}, {SaveExtensionChunkIds::LifeWorld, 1, 0, older},
        {of_nobody, 3, 0, older}};

    const auto written = [&](ChunkList into, const bool up) {
        SaveExtensionGameplay::ChunkMutationList mutations;
        for (const Piece& piece : pieces)
            mutations.push_back({{piece.chunk, 1, 0, {}}, 1, false, [&bytes, &piece, up](xr_vector<u8>& payload) {
                if (up)
                    payload = bytes.*piece.bytes;
                return up;
            }});
        CHECK(SaveExtensionGameplay::apply_mutations(into, std::move(mutations)));
        return into;
    };
    const auto holds = [](const ChunkList& all, const u32 type, const u16 version, const xr_vector<u8>& payload) {
        const Chunk* const chunk = find_chunk(all, type);
        CHECK(chunk && chunk->version == version && chunk->payload == payload, "chunk %08x", type);
    };

    const ChunkList early = written(chunks, false);
    CHECK(early.size() == chunks.size());
    for (const Chunk& chunk : chunks)
        holds(early, chunk.type, chunk.version, chunk.payload);

    const ChunkList mixed = written(chunks, true);
    holds(mixed, SaveExtensionChunkIds::LifeZone, 2, newer);
    holds(mixed, SaveExtensionChunkIds::LifeWorld, 1, bytes.world);
    holds(mixed, SaveExtensionChunkIds::LifeJournal, 1, bytes.journal);
    holds(mixed, of_nobody, 3, older);

    // Through the file itself.
    Binding binding;
    binding.saveId = 7;
    binding.scop = make_signature(older);
    xr_vector<u8> file;
    CHECK(build(binding, written({}, true), file), "it cannot be written");
    Container container;
    CHECK(load_detached(file, container) == LoadResult::Valid, "it cannot be read");
    record::Bytes back;
    for (const Piece& piece : pieces)
        if (const Chunk* const chunk = find_chunk(container.chunks, piece.chunk))
            back.*piece.bytes = chunk->payload;
    CHECK(same_chunks(back, bytes), "the file holds other bytes");
}

// Every save of the installation: those of the base game and of the releases before the life have no chunk of it, the
// others are read with the communities of that game, over ground they do not know.
TEST(life_saves_installed, what_the_game_has_saved)
{
    const char* const folder = tests::game_folder();
    if (!folder)
        return tests::skip("the saves of a game are wanted (--game)");
    std::error_code error;
    const std::filesystem::path saves = std::filesystem::path(folder) / "appdata" / "savedgames";
    u32 with = 0, without = 0;
    for (const auto& file : std::filesystem::directory_iterator(saves, error))
    {
        if (file.path().extension() != ".scov")
            continue;
        const std::u8string said = file.path().filename().u8string();
        const char* const name = reinterpret_cast<const char*>(said.c_str());
        const std::string contents = whole_file(file.path());
        SaveExtensionContainer::Container container;
        const std::span<const u8> all(reinterpret_cast<const u8*>(contents.data()), contents.size());
        if (SaveExtensionContainer::load_detached(all, container) != SaveExtensionContainer::LoadResult::Valid)
            continue;
        record::Bytes bytes;
        u32 found = 0;
        for (const Piece& piece : pieces)
            if (const auto* const chunk = SaveExtensionContainer::find_chunk(container.chunks, piece.chunk);
                chunk && chunk->version == 1)
            {
                bytes.*piece.bytes = chunk->payload;
                ++found;
            }
        if (!found)
        {
            ++without;
            continue;
        }
        ++with;
        CHECK(found == std::size(pieces), "%s has %u of the three chunks", name, found);

        const Ground& here = ground();
        Loaded back;
        back.good = record::read(bytes, *here.rules, *here.map, back.state, back.pending, back.asleep, back.why);
        CHECK(back.good, "%s: %s", name, back.why.c_str());
        if (!back.good)
            continue;
        (void)loaded(saved(back.state, *here.rules, *here.map, back.pending, back.asleep), *here.rules, *here.map);
        const xr_vector<Fact> census = census_of(back.state);
        goes_on(*resumed(here.rules, here.map, std::move(back.state), census, name), name);
    }
    if (!with && !without)
        return tests::skip("this game has no saves with an extension");
}

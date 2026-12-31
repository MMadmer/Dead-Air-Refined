// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The life in the three chunks of a save and the facts of a recording (src/xrLife/Record.h), over a world of invented
// names. What is refused says why; what is taken has every index within its table and can be saved and read again.
#include "../fuzz.h"

#include "xrLife/Record.h"
#include "xrLife/World.h"

#include <concepts>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>

namespace
{
using namespace life;

// ---- a world --------------------------------------------------------------------------------------------------------

struct Small
{
    std::shared_ptr<const Rules> rules;
    std::shared_ptr<const Map> map;
};

// With `more` there is a row of everything that the plain world lacks, each before the others: what such a save holds
// has other indices here, and some of it belongs to nobody.
std::shared_ptr<const Rules> rules_of(const bool more)
{
    const auto rules = std::make_shared<Rules>();
    const auto named = [&](auto& table, const std::initializer_list<pcstr> names) {
        for (const pcstr name : names)
            if (more || xr_strcmp(name, "west"))
                table.emplace_back().name = name;
    };
    named(rules->communities, {"west", "north", "south"});
    named(rules->families, {"west", "hares", "owls"});
    named(rules->squads, {"west", "party"});
    named(rules->callings, {"west", "cook", "guide"});
    named(rules->activities, {"west", "rests", "keeps_watch"});
    named(rules->days, {"west", "usual"});
    named(rules->outings, {"west", "visits", "searches"});
    named(rules->dreams, {"west", "house"});
    named(rules->origins, {"west", "debts"});
    named(rules->hazards, {"west", "hail"});
    named(rules->goods, {"bread", "bandages", "nails", "hammers", "coats", "shells"});
    named(rules->stories, {"west", "lost_hat"});
    for (Activity& activity : rules->activities)
        activity.seats = ~0u;
    rules->hazards.back().emission = true;
    rules->texts.emplace_back();
    for (Story& story : rules->stories)
    {
        story.first_remark = u16(rules->remarks.size());
        for (const pcstr said : {"/1/0", "/2/0"})
        {
            Remark& remark = rules->remarks.emplace_back();
            remark.step = u8(++story.remarks);
            remark.words = {u32(rules->texts.size()), 1};
            rules->texts.push_back(story.name + said);
        }
    }
    xr_vector<xr_string> faults;
    rules->settle(faults);
    return rules;
}

std::shared_ptr<const Map> map_of(const bool more, const Rules& rules)
{
    const auto map = std::make_shared<Map>();
    map->regions = {{"hills"}, {"shore"}};
    map->communities = u8(rules.communities.size());
    for (const pcstr name : {"west", "slope", "bay"})
    {
        if (!more && !xr_strcmp(name, "west"))
            continue;
        const Index level = Index(map->levels.size()), first = Index(map->vertices.size());
        Level& here = map->levels.emplace_back();
        here.name = name;
        here.id = u8(level + 1);
        here.region = Index(level % 2);
        here.first_place = Index(map->places.size());
        here.places = 2;
        for (u32 i = 0; i < 2; ++i)
        {
            Vertex& vertex = map->vertices.emplace_back();
            vertex.level = level;
            vertex.x = float(200 * i);

            Place& place = map->places.emplace_back();
            place.name = here.name + (i ? "_barn" : "_mill");
            place.object = u16(map->places.size());
            place.vertex = Index(first + i);
            place.level = level;
            place.region = here.region;
            place.kinds = u16(i ? Kinds::Camp | Kinds::Source : Kinds::Base | Kinds::Lair);
            place.room = 4;
            place.sources = i ? ~Communities(0) : 0;
            place.first_seat = u32(map->seats.size());
            for (const SeatKind kind : {SeatKind::Bed, SeatKind::Fire, SeatKind::Post})
            {
                Seat seat;
                seat.place = Index(map->places.size() - 1);
                seat.kind = kind;
                seat.name = u32(map->seats.size() + 1);
                map->seats.push_back(seat);
                ++place.seats_of[u32(kind)];
                ++place.seats;
            }
        }
    }
    // One road through all of them.
    const size_t count = map->vertices.size();
    for (size_t i = 0; i < count; ++i)
    {
        Vertex& vertex = map->vertices[i];
        vertex.first_edge = u32(map->edges.size());
        for (const size_t next : {i - 1, i + 1})
            if (next < count)
                map->edges.push_back({.to = Index(next), .length = 200});
        vertex.edges = u16(map->edges.size() - vertex.first_edge);
    }
    map->marks.assign(map->places.size() * map->communities, 5);
    Alone alone;
    map->finish(alone);
    return map;
}

const Small& world_of(const bool more)
{
    static const auto make = [](const bool all) {
        const std::shared_ptr<const Rules> rules = rules_of(all);
        return Small{rules, map_of(all, *rules)};
    };
    static const Small worlds[]{make(false), make(true)};
    return worlds[more ? 1 : 0];
}

constexpr Time begins = origin_days * day + 9 * hour;

// Two companies and a pack as the core makes them, and a row in every table that fills only as the world goes on.
State lived_in(const Small& world)
{
    const Rules& r = *world.rules;
    const u8 last = u8(r.communities.size() - 1);
    World made(world.rules, world.map);
    xr_vector<Fact> census;
    census.push_back({begins, fact::PlayerAt{.vertex = 0, .place = 0, .level = 0, .community = 0}});
    census.push_back({begins,
        fact::SquadHere{.object = 101, .section = 11, .community = 0, .kind = 0, .vertex = 0, .place = 0}});
    census.push_back({begins,
        fact::SquadHere{.object = 102, .section = 12, .community = last, .kind = 0, .vertex = 2, .place = 2}});
    census.push_back({begins,
        fact::SquadHere{.object = 103, .section = 13, .family = 0, .count = 3, .vertex = 1, .place = 0}});
    for (u16 i = 0; i < 4; ++i)
        census.push_back({begins, fact::PersonHere{.object = u16(201 + i), .squad = u16(101 + i / 2), .section = 21,
            .community = i < 2 ? u8(0) : last, .rank = u16(100 * i), .purse = 500, .home = 0, .name = "Somebody",
            .profile = "somebody"}});
    Alone alone;
    made.compose({.seed = 7, .origin = 0, .start = s64(begins) * 1000, .now = begins, .fresh = true}, census, alone);

    State s = *made.publish();
    R_ASSERT(s.people.size() >= 4 && s.companies.size() >= 3);
    const Serial one = s.people[0].serial, other = s.people[3].serial;
    const u32 first = s.companies[0].key, second = s.companies[1].key;

    const u32 name = u32(s.text.size());
    for (const char letter : "Whoever left")
        s.text.push_back(letter);
    const auto entry = [&](const EntryKind kind, const u32 about, const u8 flags) {
        s.journal.push_back({.number = s.next_entry++, .time = s.now, .kind = kind, .cause = Cause::Person,
            .weight = 60, .flags = flags, .place = 1, .vertex = 1, .who = one, .whom = other, .about = about});
        return s.journal.back().number;
    };
    const u32 fought = entry(EntryKind::Fought, second, EntryFlags::Company | EntryFlags::Kept);
    entry(EntryKind::Hunted, 0, EntryFlags::Beasts);
    entry(EntryKind::Joined, last, EntryFlags::Community);

    s.pasts[0].ties[0] = {other, 40, TieKind::Debtor, 1};
    s.pasts[0].memories[0] = {fought, u8(Part::Did), 60, 1};
    s.departed.push_back({s.next_serial++, name, fought});
    s.known[0].entries[0] = s.places[0].board[0] = fought;
    s.absent.push_back({.company = second, .who = other, .home = 2, .place = 1, .missed = s.now});
    s.campaigns[0] = {.attacker = 0, .defender = last, .stage = WarStage::March, .stake = 2, .base = 0, .began = s.now,
        .next = s.now + day};
    s.truces.push_back({first, second, s.now + day});
    Fight& fight = s.fights.emplace_back();
    fight.key = s.next_fight++;
    fight.sides[0][0] = 0;
    fight.sides[1][0] = 1;
    fight.place = fight.vertex = 1;
    fight.next = s.now + minute;
    s.companies[0].way = s.companies[1].way = Way::Fights;
    s.vacancies.push_back({.place = 0, .calling = 0, .community = 0, .was = one, .section = name,
        .comes = s.now + day, .since = s.now});
    s.births.push_back({.intent = s.next_intent++, .place = 0, .from = 1, .community = 0, .vacancy = 0,
        .since = s.now});
    s.pursuits.push_back({first, other, s.now + day});
    s.offers.push_back({.key = s.next_offer++, .kind = OfferKind::Goods, .good = 2, .giver = one,
        .place = 0, .amount = 3, .until = s.now + day});
    const u8 row = u8(r.stories.size() - 1);
    const u32 text = r.remarks[r.stories[row].first_remark].words.first;
    s.stories_at.assign(r.stories.size(), s.now);
    s.words_used.assign(r.remarks.size(), 1);
    s.talks.push_back({.key = s.air.next_talk++, .began = s.now, .next = s.now + minute, .until = s.now + hour,
        .cast = {one, other}, .entry = fought, .helper = second, .need = s.offers.back().key, .row = row, .place = 1,
        .flags = TalkFlags::Asks, .step = 1, .call = CallKind::Goods, .motive = Motive::Pay});
    s.said.push_back({.number = s.air.next_said++, .time = s.now, .who = one, .to = other, .talk = s.talks.back().key,
        .text = text, .cast = {one, other}, .place = 1});
    s.index();
    return s;
}

record::Pending unfinished(const Rules& rules)
{
    record::Pending pending;
    const auto tell = [&](fact::Any&& what) { pending.facts.push_back({begins, std::move(what)}); };
    tell(fact::PersonHere{.object = 205, .squad = 101, .section = 21, .community = 0, .home = 1, .name = "Newcomer",
        .profile = "newcomer", .succession = "party"});
    tell(fact::Died{.object = 204, .squad = 102, .killer = 0, .cause = Cause::Player, .vertex = 1, .place = 1,
        .seen = true});
    tell(fact::Fell{{.object = 204, .squad = 102, .killer = 0, .cause = Cause::Player, .place = 1}, {205}, {201, 202}});
    tell(fact::Lines{.place = 0, .admitted = xr_vector<u8>(rules.communities.size() + rules.families.size(), 1)});
    tell(fact::Told{.place = 1, .who = the_player, .weight = 40, .text = "st_example"});
    tell(fact::Order{.squad = 101, .place = 2, .until = begins + day, .hold = true, .owner = 5});
    tell(fact::Emission{.hazard = 0, .phase = HazardPhase::Warned, .hour = begins + hour});
    u32 number = 1;
    const auto intend = [&](intent::Any&& what) {
        pending.intents.push_back({.number = number++, .time = begins, .object = 101, .what = std::move(what)});
    };
    intend(intent::Go{.goal = 1, .outing = 0});
    intend(intent::Do{.seat = 1, .activity = 0, .from = begins, .until = begins + hour});
    intend(intent::Bear{.place = 0, .from = 1, .community = 0, .since = begins});
    intend(intent::Perform{.act = intent::Act::Greet, .other = 102, .until = begins + minute, .place = 1});
    intend(intent::Ask{});
    return pending;
}

// ---- what a state has to be -----------------------------------------------------------------------------------------

constexpr size_t count_of(Freedom) { return size_t(Freedom::Fixed) + 1; }
constexpr size_t count_of(TieKind) { return size_t(TieKind::Leader) + 1; }
constexpr size_t count_of(Way) { return size_t(Way::Gone) + 1; }
constexpr size_t count_of(Urgency) { return size_t(Urgency::Wish) + 1; }
constexpr size_t count_of(Reason) { return size_t(Reason::Habit) + 1; }
constexpr size_t count_of(WarStage) { return size_t(WarStage::Rest) + 1; }
constexpr size_t count_of(EntryKind) { return size_t(EntryKind::Count); }
constexpr size_t count_of(Cause) { return size_t(Cause::Player) + 1; }
constexpr size_t count_of(HazardPhase) { return size_t(HazardPhase::Over) + 1; }
constexpr size_t count_of(EventKind) { return size_t(EventKind::Talk) + 1; }
constexpr size_t count_of(OfferKind) { return size_t(OfferKind::Captive) + 1; }
constexpr size_t count_of(CallKind) { return size_t(CallKind::Count); }
constexpr size_t count_of(Motive) { return size_t(Motive::Duty) + 1; }
constexpr size_t count_of(intent::Act) { return size_t(intent::Act::Release) + 1; }

struct Bounds
{
    const State& s;
    const Rules& r;
    const Map& m;
    const char* wrong = nullptr;

    void below(const size_t value, const size_t count, const char* what)
    {
        if (value >= count)
            wrong = what;
    }
    // All ones say that there is none.
    template <std::unsigned_integral Value>
    void index(const Value value, const size_t count, const char* what)
    {
        if (value != std::numeric_limits<Value>::max())
            below(value, count, what);
    }

    // What one thing is called in the life is called so in every table, fact and intent, and the type tells an index
    // from a key: so a row is judged by the names of its fields, and a table that comes later as well.
#define INDEX(type, field, count) \
    if constexpr (requires { requires std::same_as<decltype(row.field), type>; }) \
        index(row.field, count, #field)
#define CHOICE(field) \
    if constexpr (requires { count_of(row.field); }) \
        below(size_t(row.field), count_of(row.field), #field)

    template <typename Row>
    void fields([[maybe_unused]] const Row& row)
    {
        INDEX(Index, company, s.companies.size());
        INDEX(Index, beside, s.companies.size());
        INDEX(Index, with, s.companies.size());
        INDEX(Index, first, s.people.size());
        INDEX(Index, next, s.people.size());
        INDEX(Index, place, m.places.size());
        INDEX(Index, home, m.places.size());
        INDEX(Index, goal, m.places.size());
        INDEX(Index, stake, m.places.size());
        INDEX(Index, base, m.places.size());
        INDEX(Index, from, m.places.size());
        INDEX(Index, source, m.places.size());
        INDEX(Index, came_from, m.places.size());
        INDEX(Index, came_by, m.places.size());
        INDEX(Index, left_home, m.places.size());
        INDEX(Index, vertex, m.vertices.size());
        INDEX(Index, to, m.vertices.size());
        INDEX(Index, level, m.levels.size());
        INDEX(Index, row, r.stories.size());
        INDEX(u32, seat, m.seats.size());
        INDEX(u8, community, r.communities.size());
        INDEX(u8, owner, r.communities.size());
        INDEX(u8, first_owner, r.communities.size());
        INDEX(u8, attacker, r.communities.size());
        INDEX(u8, defender, r.communities.size());
        INDEX(u8, channel, r.communities.size());
        INDEX(u8, a, r.communities.size());
        INDEX(u8, b, r.communities.size());
        INDEX(u8, family, r.families.size());
        INDEX(u8, kind, r.squads.size());
        INDEX(u8, calling, r.callings.size());
        INDEX(u8, activity, r.activities.size());
        INDEX(u8, outing, r.outings.size());
        INDEX(u8, hazard, r.hazards.size());
        INDEX(u8, origin, r.origins.size());
        INDEX(u8, dream, r.dreams.size());
        INDEX(u8, good, size_t(Limits::goods));
        CHOICE(freedom);
        CHOICE(way);
        CHOICE(urgency);
        CHOICE(kind);
        CHOICE(cause);
        CHOICE(phase);
        CHOICE(stage);
        CHOICE(call);
        CHOICE(motive);
        CHOICE(act);
        // (Of a talk it is the line that is due.)
        if constexpr (!std::same_as<Row, Talk> && requires { requires std::same_as<decltype(row.step), u8>; })
            below(row.step, size_t(Limits::steps), "step");
    }
#undef CHOICE
#undef INDEX

    template <typename... Table>
    void tables(const Table&... all)
    {
        const auto each = [this](const auto& table) {
            for (const auto& row : table)
                this->fields(row);
        };
        (each(all), ...);
    }

    template <typename Line>
    void about(const Line& line)
    {
        if (line.about == none8)
            return;
        if (line.flags & EntryFlags::Beasts)
            below(line.about, r.families.size(), "family of a line");
        if (line.flags & EntryFlags::Community)
            below(line.about, r.communities.size(), "community of a line");
    }

    void event(const life::Event& due)
    {
        fields(due);
        switch (due.kind)
        {
        case EventKind::Leg:
        case EventKind::Stay: below(due.who, s.companies.size(), "event of a company"); break;
        case EventKind::Occupation: below(due.who, s.people.size(), "event of a person"); break;
        case EventKind::Council:
        case EventKind::Campaign:
        case EventKind::Arrivals: below(due.who, r.communities.size(), "event of a community"); break;
        case EventKind::Region: below(due.who, m.regions.size(), "event of a region"); break;
        case EventKind::Stock: below(due.who, s.stores.size(), "event of a store"); break;
        case EventKind::HazardAt: below(due.extra, m.levels.size(), "event at a level"); [[fallthrough]];
        case EventKind::Hazard: below(due.who, r.hazards.size(), "event of a hazard"); break;
        case EventKind::Succession: below(due.who, s.vacancies.size(), "event of a vacancy"); break;
        default: break;
        }
    }

    // Null when all of it is sound.
    const char* judge(const record::Pending& pending)
    {
        tables(s.people, s.pasts, s.departed, s.companies, s.absent, s.places, s.campaigns, s.truces, s.fights,
            s.stores, s.hazards, s.vacancies, s.births, s.pursuits, s.offers, s.talks, s.said, s.journal);
        fields(s.player);
        below(s.people.size(), size_t(Limits::people) + 1, "people");
        below(s.companies.size(), size_t(Limits::companies) + 1, "companies");
        below(s.pasts.size(), s.people.size() + 1, "pasts");
        below(s.routes.size(), s.companies.size() + 1, "routes");
        below(s.known.size(), s.companies.size() + 1, "known");
        below(s.places.size(), m.places.size() + 1, "places");
        for (const Past& past : s.pasts)
        {
            tables(past.ties);
            for (const life::Memory& memory : past.memories)
                below(memory.part, size_t(Part::Told) + 1, "part");
        }
        for (const Company& company : s.companies)
        {
            for (const Reason reason : company.reasons)
                below(size_t(reason), count_of(reason), "reason");
            below(company.loads >> 24, size_t(Limits::goods), "loads");
            // A list of people that comes round again would never be read to its end.
            size_t walked = 0;
            for (Index i = company.first; i < s.people.size() && walked <= s.people.size(); i = s.people[i].next)
                ++walked;
            below(walked, s.people.size() + 1, "the people of a company");
        }
        for (const Route& route : s.routes)
        {
            below(route.count, size_t(Route::most) + 1, "count of a route");
            below(route.at, size_t(route.count) + 1, "at of a route");
            for (u32 i = 0; i < std::min<u32>(route.count, Route::most); ++i)
                index(route.points[i], m.vertices.size(), "point of a route");
        }
        for (const Fight& fight : s.fights)
        {
            below(fight.home, 3, "home of a fight");
            for (const auto& side : fight.sides)
                for (const Index company : side)
                    index(company, s.companies.size(), "side of a fight");
        }
        for (const Birth& birth : s.births)
            index(birth.vacancy, s.vacancies.size(), "vacancy");
        for (const Entry& entry : s.journal)
            about(entry);
        for (const Said& line : s.said)
        {
            about(line);
            below(line.text, r.texts.size(), "text of a line");
            if (line.flags & EntryFlags::Good)
                below(line.about, size_t(Limits::goods), "good of a line");
        }
        for (const life::Event& due : s.events)
            event(due);
        if (!s.text.empty() && s.text.back())
            wrong = "the names have no end";

        for (const Fact& fact : pending.facts)
        {
            std::visit([this](const auto& what) { fields(what); }, fact.what);
            if (const auto* lines = std::get_if<fact::Lines>(&fact.what))
                below(lines->admitted.size(), r.communities.size() + r.families.size() + 1, "admitted");
        }
        for (const Intent& intent : pending.intents)
            std::visit([this](const auto& what) { fields(what); }, intent.what);
        return wrong;
    }
};

// Not one of the engine's fatal errors: those are how a reader refuses.
[[noreturn]] void broken(const char* reader, const char* what)
{
    std::printf("    %s: %s\n", reader, what);
    std::fflush(stdout);
    std::abort();
}

// ---- the form of an input: the lengths of the first two chunks, then the three of them ------------------------------

record::Bytes chunks_of(fuzz::Bytes bytes)
{
    u32 sizes[2]{};
    if (bytes.size() >= sizeof(sizes))
    {
        std::memcpy(sizes, bytes.data(), sizeof(sizes));
        bytes = bytes.subspan(sizeof(sizes));
    }
    const auto cut = [&](const size_t size) {
        const fuzz::Bytes piece = bytes.first(std::min(size, bytes.size()));
        bytes = bytes.subspan(piece.size());
        return xr_vector<u8>(piece.begin(), piece.end());
    };
    record::Bytes chunks;
    chunks.zone = cut(sizes[0]);
    chunks.world = cut(sizes[1]);
    chunks.journal = cut(bytes.size());
    return chunks;
}

void add(fuzz::Seeds& seeds, const record::Bytes& chunks)
{
    CMemoryWriter file;
    file.w_u32(u32(chunks.zone.size()));
    file.w_u32(u32(chunks.world.size()));
    for (const xr_vector<u8>* chunk : {&chunks.zone, &chunks.world, &chunks.journal})
        file.w(chunk->data(), chunk->size());
    seeds.add(file);
}
} // namespace

FUZZ(life_record)
{
    const Rules& rules = *world_of(false).rules;
    const Map& map = *world_of(false).map;
    record::Pending pending;
    xr_vector<u8> asleep;
    xr_string why;
    const auto read = [&](const record::Bytes& chunks, State& state) {
        if (!record::read(chunks, rules, map, state, pending, asleep, why))
        {
            if (why.empty())
                broken("life_record", "refused without a word");
            return false;
        }
        if (const char* wrong = Bounds{state, rules, map}.judge(pending))
            broken("life_record", wrong);
        return true;
    };

    State first, second;
    if (!read(chunks_of(bytes), first))
        return;
    first.index();
    record::Bytes again;
    record::write(first, pending, rules, map, asleep, again);
    pending = {};
    asleep.clear();
    if (!read(again, second))
        broken("life_record", why.c_str());
}
SEEDS(life_record)
{
    for (const bool more : {false, true})
    {
        const Small& world = world_of(more);
        record::Bytes chunks;
        record::write(lived_in(world), unfinished(*world.rules), *world.rules, *world.map, {}, chunks);
        add(seeds, chunks);
    }

    // The save of the larger world, saved again in the plain one: what nobody brings any more sleeps in it.
    const Small& plain = world_of(false);
    State state;
    record::Pending pending;
    xr_vector<u8> asleep;
    xr_string why;
    record::Bytes chunks;
    if (record::read(chunks_of(seeds.files.back()), *plain.rules, *plain.map, state, pending, asleep, why))
    {
        state.index();
        record::write(state, pending, *plain.rules, *plain.map, asleep, chunks);
        add(seeds, chunks);
    }
}

FUZZ(life_facts)
{
    xr_vector<Fact> facts, again;
    if (!record::read(bytes, facts))
        return;
    xr_vector<u8> written;
    record::write(facts, written);
    if (!record::read(written, again) || again.size() != facts.size())
        broken("life_facts", "what was read cannot be written and read again");
}
SEEDS(life_facts)
{
    xr_vector<u8> bytes;
    record::write(unfinished(*world_of(false).rules).facts, bytes);
    seeds.add(fuzz::Bytes(bytes.data(), bytes.size()));
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Systems.h"

// Fights nobody sees (LIFE.md, 9): rounds of two minutes with the strengths there really are. A round reads what is
// there when it begins, so the player may come to it, go on with it as objects and leave it again.
namespace life::fights
{
namespace
{
// configs\engine\life_meetings.ltx
struct Fights
{
    s32 in_its_lair, without_people, courage_part, by_courage, least, shot_away, pursued, tension_part, fear_near,
        wound, weakest, helps, helps_by_courage, helps_by_loyalty;
    u32 too_few, fear_for_each, fear_most;
    Time same_within;
    u16 dies_at;
    Ivector2 helps_within;

    void Read(const Tuning::Section& in)
    {
        in(in_its_lair, "in_its_lair", 0);
        in(without_people, "without_people", 0);
        in(courage_part, "courage_part", 1);
        in(by_courage, "by_courage");
        in(least, "least", 0, 1000);
        in(too_few, "too_few");
        in(shot_away, "shot_away", -1000, 0);
        in(fear_for_each, "fear_for_each", 0, 1000000);
        in(fear_most, "fear_most", 0, 1000000);
        in(pursued, "pursued", 0, 1000);
        read_time(in, same_within, "same_within", hour);
        in(tension_part, "tension_part", 1);
        in(fear_near, "fear_near", 0);
        in(dies_at, "dies_at");
        in(wound, "wound", 0);
        in(weakest, "weakest", 0);
        in(helps, "helps");
        in(helps_by_courage, "helps_by_courage");
        in(helps_by_loyalty, "helps_by_loyalty");
        in(helps_within, "helps_within", 0, 1000);
    }
};
const Tuning::Table<Fights> g_fights{"engine_life_fights"};

[[nodiscard]] const FightMeasures& measures(const Life& life) { return life.r.measures.fights; }

// ---- who is in it ---------------------------------------------------------------------------------------------------

bool may_fall(const Person& person) { return person.alive() && person.freedom < Freedom::Tethered; }

bool stands(const Person& person, const Time at)
{
    return may_fall(person) && !person.wounded(at) && !(person.marks & Marks::Lame);
}

// Of a company that stays; 0 when it has no end, or none yet.
Time stays_until(const Company& company)
{
    return company.way == Way::Stays && company.until != never ? company.until : 0;
}

// Sent to take or to rob this very place.
bool storms(const Life& life, const Company& company, const Index place)
{
    return place != none && company.purpose == place && company.outing < life.r.outings.size() &&
        life.r.outings[company.outing].kind == OutingKind::Raid;
}

xr_vector<Index> people_of(const State& s, const Company& company)
{
    xr_vector<Index> all;
    if (company.family == none8)
        for (Index i = company.first; i != none; i = s.people[i].next)
            all.push_back(i);
    return all;
}

Serial head_of(const State& s, const Company& company)
{
    const Index lead = company.family == none8 ? companies::leader(s, company) : none;
    return lead == none ? nobody : s.people[lead].serial;
}

Fight* running(State& s, const u32 key)
{
    const auto fight = std::ranges::find(s.fights, key, &Fight::key);
    return fight == s.fights.end() ? nullptr : &*fight;
}

Fight* fight_of(State& s, const Index company, u32& side)
{
    for (Fight& fight : s.fights)
        for (side = 0; side < 2; ++side)
            if (std::ranges::find(fight.sides[side], company) != std::end(fight.sides[side]))
                return &fight;
    return nullptr;
}

template <typename Function>
void each_of(const State& s, const Fight& fight, const u32 side, const Function& run)
{
    for (const Index i : fight.sides[side])
        if (i < s.companies.size() && s.companies[i].way == Way::Fights)
            run(i, s.companies[i]);
}

u32 heads_of(const Life& life, const Fight& fight, const u32 side)
{
    u32 count = 0;
    each_of(life.s, fight, side, [&](Index, const Company& c) { count += standing(life, c); });
    return count;
}

s32 strength_of(const Life& life, const Fight& fight, const u32 side)
{
    s64 sum = 0;
    each_of(life.s, fight, side, [&](Index, const Company& c) { sum += std::max(companies::strength(life, c), 0); });
    if (fight.home == side)
        sum = sum * measures(life).at_home / whole;
    if (!side && !fight.rounds)
        sum = sum * measures(life).by_surprise / whole;
    return s32(std::clamp<s64>(sum, 1, 100000000));
}

Index first_of(const State& s, const Fight& fight, const u32 side)
{
    Index first = none;
    each_of(s, fight, side, [&](const Index i, const Company&) { first = first == none ? i : first; });
    return first;
}

// The losses at which a side leaves, thousandths; above whole it never does.
s32 breaks_at(const Life& life, const Fight& fight, const u32 side)
{
    const State& s = life.s;
    const Index first = first_of(s, fight, side);
    if (first == none)
        return 0;
    const Company& c = s.companies[first];
    const s32 bears_at_home = fight.home == side ? measures(life).for_home : 0;
    if (c.family < life.families())
    {
        const Family& family = life.r.families[c.family];
        if (family.holds_ground && fight.home == side)
            return g_fights->in_its_lair;
        return std::clamp(measures(life).pack_breaks_at + family.courage / g_fights->courage_part + bears_at_home,
            g_fights->least, whole);
    }
    if (c.community >= life.communities())
        return g_fights->without_people;
    const s32 row = life.r.communities[c.community].breaks_at;
    if (row > whole)
        return row;
    const Index lead = companies::leader(s, c);
    const s32 courage = lead == none ? 0 : people::trait(s.people[lead], Trait::Courage);
    return std::clamp(row + g_fights->by_courage * courage + bears_at_home, g_fights->least, whole);
}

s32 lost_by(const Life& life, const Fight& fight, const u32 side)
{
    return whole - std::min(ratio(heads_of(life, fight, side), std::max<u32>(fight.began_with[side], 1)), whole);
}

bool can_be_drawn_in(const Company& company)
{
    return (company.way == Way::Stays || company.way == Way::Walks) && company.count &&
        !(company.flags & (Flags::Online | Flags::Held | Flags::Protected | Flags::Player | Flags::Captive));
}

void enlist(Life& life, const u32 key, const Index company, const u32 side)
{
    State& s = life.s;
    Fight* fight = running(s, key);
    if (!fight || !can_be_drawn_in(s.companies[company]) || !standing(life, s.companies[company]))
        return;
    const auto place_in_it = std::ranges::find(fight->sides[side], none);
    if (place_in_it == std::end(fight->sides[side]))
        return;
    // A row that was given to a new company may still stand in the fight of the old one.
    for (Fight& other : s.fights)
        for (auto& row : other.sides)
            std::ranges::replace(row, company, none);
    *place_in_it = company;
    fight->began_with[side] = u16(fight->began_with[side] + standing(life, s.companies[company]));
    for (const Index person : people_of(s, s.companies[company]))
        days::rise(life, person);
    Company& c = s.companies[company];
    ++c.generation;
    c.way = Way::Fights;
}

// ---- after it -------------------------------------------------------------------------------------------------------

// Out of the fight, to where it was: at its place or on its stretch, later by as long as it took.
void stand_up(Life& life, const Index company, const Time took)
{
    Company& c = life.s.companies[company];
    ++c.generation;
    c.way = c.place != none ? Way::Stays : Way::Walks;
    if (c.way == Way::Walks)
        c.left = std::min(c.left + took, life.s.now);
    else // who fell in it is counted now
        places::review(life, c.place);
}

// It goes on with what it was at: its stay, or the stretch it was on.
void resume(Life& life, const Index company, const Time took)
{
    State& s = life.s;
    Company& c = s.companies[company];
    if (c.way != Way::Fights)
        return;
    stand_up(life, company, took);
    const bool led = c.flags & Flags::Led, online = c.flags & Flags::Online;
    if (c.way == Way::Stays)
    {
        if (c.until != never)
        {
            c.until = std::max(c.until, s.now + measures(life).short_rest);
            life.at(c.until, EventKind::Stay, company, c.generation);
        }
        else if (led) // it looks whether those it goes with are still there
            life.at(s.now + minute, EventKind::Stay, company, c.generation);
        days::all(life, company);
        return;
    }
    c.flags = u16(c.flags & ~Flags::Camping);
    if (online)
    {
        // Its goal is said to the game once more.
        c.to = none;
        s.routes[company] = {};
        life.at(s.now + minute, EventKind::Stay, company, c.generation);
    }
    else if (led) // taken along; it looks whether those it goes with are still there
        life.at(s.now + minute, EventKind::Leg, company, c.generation);
    else
    {
        const u32 length = c.to == none || c.to == c.vertex ? 0 : read::metres(life.m, c.vertex, c.to);
        const Time there = length ? c.left + roads::travel(life, c, length) : 0;
        life.at(std::max(there, s.now + minute), EventKind::Leg, company, c.generation);
    }
}

// Beaten: away from here. Whoever cannot leave stays.
void retreat(Life& life, const Index company, const Time took)
{
    State& s = life.s;
    if (s.companies[company].way != Way::Fights)
        return;
    stand_up(life, company, took);
    const u32 key = s.companies[company].key;
    const u8 generation = s.companies[company].generation;
    flee(life, company);
    Company& c = s.companies[company];
    if (c.key != key || c.generation != generation || c.way == Way::Gone)
        return;
    c.way = Way::Fights;
    resume(life, company, 0);
}

template <typename Function>
void each_of(const Fight& fight, const Function& run)
{
    for (const auto& side : fight.sides)
        for (const Index i : side)
            if (i != none)
                run(i);
}

// Whoever goes with another is ready before that one decides where to: he is taken along.
void line_up(Life& life, const Fight& fight, const Time took)
{
    each_of(fight, [&](const Index i) {
        if (life.s.companies[i].flags & Flags::Led)
            resume(life, i, took);
    });
}

// Whoever won looks whether he can still do what he came for.
void go_on(Life& life, const Index company, const Time took)
{
    resume(life, company, took);
    const State& s = life.s;
    const Company& c = s.companies[company];
    if (c.way == Way::Gone || c.family != none8 || c.outing >= life.r.outings.size() || c.place == c.home ||
        c.flags & (Flags::Held | Flags::Foreign | Flags::Home | Flags::Led))
        return;
    if (standing(life, c) < std::min<u32>(life.r.outings[c.outing].least, g_fights->too_few) &&
        c.urgency > Urgency::Order)
        companies::go_home(life, company);
}

// Whoever takes the place where one of theirs is held lets him go.
void free_captives(Life& life, const Fight& fight, const std::span<const Index> winners)
{
    State& s = life.s;
    if (fight.place == none || winners.empty() || s.companies[winners[0]].family != none8)
        return;
    xr_vector<Index> held;
    places::each_at(s, life.m, fight.place, [&](const Index i, const Company& c) {
        if (c.flags & Flags::Captive && c.community < life.communities() &&
            c.community == s.companies[winners[0]].community)
            held.push_back(i);
    });
    for (const Index i : held)
        companies::part(life, i);
}

// Who they were before the round: of a side that fell to the last nothing else is left to tell of.
struct Party
{
    u8 community = none8, family = none8;
    Serial head = nobody;
};

Party party(const State& s, const Fight& fight, const u32 side)
{
    const Index first = first_of(s, fight, side);
    if (first == none)
        return {};
    const Company& c = s.companies[first];
    return {c.community, c.family, head_of(s, c)};
}

void write_fight(Life& life, const Fight& fight, const u32 winner, const u32 losses, const Party (&parties)[2])
{
    const Party &won = parties[winner == 1 ? 1 : 0], &lost = parties[winner == 1 ? 0 : 1];
    if (won.head == nobody && lost.head == nobody)
        return; // two packs: nobody tells of it
    journal::Line line{.kind = EntryKind::Fought, .cause = Cause(fight.cause),
        .weight = u8(std::min(g_weights->fought + g_weights->fought_for_each * losses, g_weights->fought_most)),
        .place = fight.place, .vertex = fight.vertex,
        .who = won.head, .whom = lost.head, .about = lost.community,
        .flags = u8(EntryFlags::Community | EntryFlags::Seen), .amount = s32(losses)};
    if (won.family != none8 || lost.family != none8)
    {
        line.about = won.family != none8 ? won.family : lost.family;
        line.flags = u8(EntryFlags::Beasts | EntryFlags::Seen);
    }
    if (won.head == nobody)
    {
        std::swap(line.who, line.whom);
        if (winner < 2)
            line.kind = EntryKind::Fled;
    }
    journal::write(life, line);
}

// Those who came to help are not forgotten.
void thank(Life& life, const Fight& fight, const u32 side)
{
    const State& s = life.s;
    xr_vector<Index> stood;
    each_of(s, fight, side, [&](const Index i, const Company& c) {
        if (c.family == none8 && c.count)
            stood.push_back(i);
    });
    if (stood.size() < 2)
        return;
    const Index helped = companies::leader(s, s.companies[stood[0]]);
    for (size_t i = 1; i < stood.size() && helped != none; ++i)
        if (const Serial helper = head_of(s, s.companies[stood[i]]); helper != nobody)
            people::tie(life, helped, helper, TieKind::Friend, g_ties->helped_in_fight);
}

// What was shot away; whoever has nothing left feels it.
void spend(Life& life, const Company& company, const u32 rounds)
{
    State& s = life.s;
    for (const Index i : people_of(s, company))
    {
        const u32 had = carried(s.pasts[i], Load::Rounds), shot = rounds * measures(life).shots;
        carry(s.pasts[i], Load::Rounds, had - std::min(had, shot));
        if (had <= shot)
            people::satisfy(life, s.people[i], Need::Supplies, g_fights->shot_away);
    }
}

void finish(Life& life, u32 key, u32 winner, const Party (&parties)[2]);
} // namespace

u32 standing(const Life& life, const Company& company)
{
    if (company.way == Way::Gone || company.flags & Flags::Protected)
        return 0;
    if (company.family != none8)
        return company.count;
    u32 count = 0;
    for (Index i = company.first; i != none; i = life.s.people[i].next)
        count += stands(life.s.people[i], life.s.now) ? 1 : 0;
    return count;
}

void begin(Life& life, const Index attacker, const Index defender, const Index at, const Index vertex,
    const Cause cause)
{
    State& s = life.s;
    if (attacker == defender || attacker >= s.companies.size() || defender >= s.companies.size())
        return;
    const Company &x = s.companies[attacker], &y = s.companies[defender];
    if (x.way == Way::Gone || y.way == Way::Gone || x.way == Way::Fights)
        return;
    const Index place = at != none ? at : y.place; // from the road too
    if ((x.flags | y.flags) & Flags::Online)
    {
        // The game fights it out; what the raiders have come for has to be said to it.
        if (storms(life, x, place) && x.object != 0xffff && y.object != 0xffff)
        {
            life.intend(attacker,
                intent::Perform{intent::Act::Assault, y.object,
                    std::max(stays_until(x), s.now + measures(life).help_stays), place});
            call(life, place, attacker);
        }
        return;
    }
    if (y.way == Way::Fights)
    {
        u32 side = 0;
        if (const Fight* fight = fight_of(s, defender, side))
            join(life, fight->key, attacker, 1 - side);
        return;
    }
    if (!can_be_drawn_in(x) || !can_be_drawn_in(y) || !standing(life, x) || !standing(life, y))
        return;

    Fight& fight = s.fights.emplace_back();
    fight.key = s.next_fight++;
    fight.place = place;
    fight.vertex = vertex;
    fight.cause = u8(cause);
    const auto holds = [&](const Company& c) {
        return place != none && (c.home == place || (c.family == none8 && s.places[place].owner == c.community));
    };
    fight.home = u8(holds(y) ? 1 : holds(x) ? 0 : 2);
    fight.next = s.now + life.r.limit.round;
    const u32 key = fight.key;
    const u8 defending = y.family == none8 ? y.community : none8;
    life.at(fight.next, EventKind::Round, key);
    enlist(life, key, attacker, 0);
    enlist(life, key, defender, 1);

    // Whoever goes with one of them, and whoever of the same people is there, stands by him.
    xr_vector<std::pair<u32, Index>> beside[2];
    for (Index i = vertex < s.first_at.size() ? s.first_at[vertex] : none; i != none; i = s.companies[i].beside)
    {
        const Company& c = s.companies[i];
        if (i == attacker || i == defender || !can_be_drawn_in(c) || c.flags & Flags::Hides)
            continue;
        const bool here = place != none && c.way == Way::Stays && c.place == place && c.family == none8;
        if (c.flags & Flags::Led && (c.with == attacker || c.with == defender))
            beside[c.with == attacker ? 0 : 1].emplace_back(0u, i);
        else if (here && storms(life, s.companies[attacker], place) && storms(life, c, place) &&
            !frame::hostile(life, s.companies[attacker], c))
            beside[0].emplace_back(c.key, i);
        else if (here && c.community == defending)
            beside[1].emplace_back(c.key, i);
    }
    for (u32 side = 0; side < 2; ++side)
    {
        std::ranges::sort(beside[side]);
        for (const auto& [order, company] : beside[side])
            enlist(life, key, company, side);
    }
    if (place != none && s.companies[defender].family == none8)
        call(life, place, attacker);
}

void join(Life& life, const u32 fight, const Index company, const u32 side)
{
    if (company < life.s.companies.size() && side < 2)
        enlist(life, fight, company, side);
}

void leave(Life& life, const Index company)
{
    State& s = life.s;
    if (company >= s.companies.size() || s.companies[company].way != Way::Fights)
        return;
    Time took = 0;
    for (Fight& fight : s.fights)
        for (auto& side : fight.sides)
            if (std::ranges::contains(side, company))
            {
                took = fight.rounds * life.r.limit.round;
                std::ranges::replace(side, company, none);
            }
    stand_up(life, company, took);
}

void round(Life& life, const u32 key)
{
    State& s = life.s;
    Fight* fight = running(s, key);
    if (!fight || fight->next > s.now)
        return;
    bool in_view = false;
    for (auto& side : fight->sides)
        for (Index& i : side)
        {
            if (i != none && (i >= s.companies.size() || s.companies[i].way != Way::Fights))
                i = none; // it is no more
            in_view = in_view || (i != none && s.companies[i].flags & Flags::Online);
        }
    if (in_view)
    {
        // They are objects now, with the wounds and the losses so far: the game goes on with it.
        const Fight taken_over = *fight;
        std::erase_if(s.fights, [&](const Fight& other) { return other.key == key; });
        const Time took = taken_over.rounds * life.r.limit.round;
        line_up(life, taken_over, took);
        each_of(taken_over, [&](const Index i) { resume(life, i, took); });
        return;
    }
    const u32 before[2]{heads_of(life, *fight, 0), heads_of(life, *fight, 1)};
    if (!before[0] || !before[1])
    {
        end(life, key, before[0] ? 0 : before[1] ? 1 : 2);
        return;
    }

    const Index level = fight->vertex < life.m.vertices.size() ? life.m.vertices[fight->vertex].level : none;
    fight->heard = level != none && level == s.player.level;
    if (fight->heard)
    {
        u32 shooters = 0;
        bool beasts_too = false;
        for (u32 side = 0; side < 2; ++side)
            each_of(s, *fight, side, [&](Index, const Company& c) {
                shooters += c.family == none8 ? standing(life, c) : 0;
                beasts_too = beasts_too || c.family != none8;
            });
        life.intend(intent::Heard{fight->vertex, u8(std::min(shooters, 255u)), beasts_too});
    }

    // Everybody who stands is hit as likely as the others are stronger than his own.
    struct Hit
    {
        Index company = none;
        u32 count = 0;
        Cause cause = Cause::Person;
        Serial by = nobody;
    };
    const s32 strengths[2]{strength_of(life, *fight, 0), strength_of(life, *fight, 1)};
    const bool dark = measures(life).night(s.now);
    Dice dice = life.dice(u32(EventKind::Round) | 0x200, key);
    xr_vector<Hit> hits;
    for (u32 side = 0; side < 2; ++side)
    {
        const u32 other = 1 - side;
        const Index first = first_of(s, *fight, other);
        const bool by_beasts = s.companies[first].family != none8;
        s64 chance = s64(life.r.limit.losses) * strengths[other] / strengths[side];
        if (dark && !by_beasts)
            chance = chance * measures(life).at_night / whole;
        const s32 likely =
            chance > 0 ? s32(std::clamp<s64>(chance, measures(life).least_hit, measures(life).most_hit)) : 0;
        xr_vector<Serial> shooting;
        each_of(s, *fight, other, [&](Index, const Company& c) {
            for (const Index i : people_of(s, c))
                if (stands(s.people[i], s.now))
                    for (u32 step = 0; step <= s.people[i].step; ++step)
                        shooting.push_back(s.people[i].serial); // the better, the more often
        });
        each_of(s, *fight, side, [&](const Index i, const Company& c) {
            Hit hit{i, 0, by_beasts ? Cause::Beast : Cause::Person, nobody};
            for (u32 of = standing(life, c); of; --of)
                hit.count += dice.chance(likely) ? 1 : 0;
            if (hit.count && !shooting.empty())
                hit.by = shooting[dice.below(u32(shooting.size()))];
            if (hit.count)
                hits.push_back(hit);
        });
    }
    const Party parties[2]{party(s, *fight, 0), party(s, *fight, 1)};
    const Index place = fight->place, vertex = fight->vertex;
    for (const Hit& hit : hits)
        loss(life, hit.company, hit.count, hit.cause, hit.by, place, vertex);

    fight = running(s, key);
    if (!fight)
        return;
    fight->rounds = u8(std::min(fight->rounds + 1, 255));
    const s32 lost[2]{lost_by(life, *fight, 0), lost_by(life, *fight, 1)};
    const bool gone[2]{!heads_of(life, *fight, 0), !heads_of(life, *fight, 1)};
    const bool leaves[2]{
        gone[0] || lost[0] >= breaks_at(life, *fight, 0), gone[1] || lost[1] >= breaks_at(life, *fight, 1)};
    if (gone[0] && gone[1])
        finish(life, key, 2, parties);
    else if (leaves[0] && leaves[1])
        finish(life, key, gone[0] ? 1 : gone[1] ? 0 : lost[0] == lost[1] ? 2 : lost[0] < lost[1] ? 0 : 1, parties);
    else if (leaves[0] || leaves[1])
        finish(life, key, leaves[0] ? 1 : 0, parties);
    else if (fight->rounds >= measures(life).most_rounds)
        finish(life, key, 2, parties);
    else
    {
        fight->next = s.now + life.r.limit.round;
        life.at(fight->next, EventKind::Round, key);
        // Whoever is about to be overrun calls for help.
        const s32 left[2]{strength_of(life, *fight, 0), strength_of(life, *fight, 1)};
        for (u32 side = 0; side < 2; ++side)
            if (s64(left[side]) * whole < s64(left[1 - side]) * measures(life).overrun)
                return air::cry(life, first_of(s, *fight, side), CallKind::Attacked);
    }
}

void end(Life& life, const u32 key, const u32 winner)
{
    const Fight* fight = running(life.s, key);
    if (!fight)
        return;
    const Party parties[2]{party(life.s, *fight, 0), party(life.s, *fight, 1)};
    finish(life, key, winner, parties);
}

namespace
{
void finish(Life& life, const u32 key, const u32 winner, const Party (&parties)[2])
{
    State& s = life.s;
    const Fight fight = *running(s, key);
    std::erase_if(s.fights, [&](const Fight& other) { return other.key == key; });
    const u32 heads[2]{heads_of(life, fight, 0), heads_of(life, fight, 1)};
    const u32 began = u32(fight.began_with[0]) + fight.began_with[1];
    const u32 losses = began - std::min(began, heads[0] + heads[1]);
    if (losses || fight.rounds)
        write_fight(life, fight, winner, losses, parties);
    if (fight.place != none && losses)
        places::frighten(life, fight.place, s32(std::min(g_fights->fear_for_each * losses, g_fights->fear_most)));
    for (u32 side = 0; side < 2; ++side)
    {
        each_of(s, fight, side, [&](Index, const Company& c) { spend(life, c, fight.rounds); });
        thank(life, fight, side);
    }

    const Time took = fight.rounds * life.r.limit.round;
    line_up(life, fight, took);
    const auto of_side = [&](const u32 side) {
        xr_vector<Index> all;
        each_of(s, fight, side, [&](const Index i, const Company&) { all.push_back(i); });
        return all;
    };
    const auto on = [&](const Index i) { return s.companies[i].way == Way::Fights; };
    if (winner > 1)
    {
        // Neither has the ground: at a place whoever came goes, on the road each goes its way.
        const u32 guest = fight.home == 0 ? 1 : 0;
        for (const Index i : of_side(1 - guest))
            resume(life, i, took);
        for (const Index i : of_side(guest))
        {
            if (fight.place != none)
                retreat(life, i, took);
            else
                resume(life, i, took);
        }
        return;
    }

    const xr_vector<Index> winners = of_side(winner), losers = of_side(1 - winner);
    bool took_one = false;
    const Index won = winners.empty() ? none : winners[0];
    for (const Index i : losers)
    {
        if (!on(i))
            continue;
        const bool pack = s.companies[i].family != none8;
        if (won != none && s.companies[won].family == none8 && !pack)
        {
            const Company &x = s.companies[won], &y = s.companies[i];
            const PairKind kind = frame::pair(life, x, y);
            const bool speak = y.community < life.communities() && life.r.communities[y.community].speaks;
            const bool gives_up = speak && (kind == PairKind::Prey || kind == PairKind::War) &&
                ratio(companies::strength(life, x), std::max(companies::strength(life, y), 1)) >=
                    measures(life).gives_up_to;
            // Whoever lays down his arms, or leaves a load behind, is robbed and let go.
            if (kind != PairKind::Blood && (gives_up || y.loads))
            {
                goods::rob(life, won, i);
                meetings::make_truce(life, won, i, s.now + life.r.limit.paid);
                if (gives_up && !took_one)
                {
                    stand_up(life, i, 0);
                    took_one = meetings::take(life, won, i);
                    if (took_one)
                        continue;
                    s.companies[i].way = Way::Fights;
                }
            }
            else if (life.dice(s.companies[won]).chance(g_fights->pursued * life.r.limit.losses)) // a short pursuit
                loss(life, i, 1, Cause::Person, head_of(s, s.companies[won]), fight.place, fight.vertex);
        }
        else if (won != none && s.companies[won].family != none8 &&
            life.dice(s.companies[won]).chance(g_fights->pursued * life.r.limit.losses))
            loss(life, i, 1, Cause::Beast, nobody, fight.place, fight.vertex);
        if (!on(i))
            continue;
        s.companies[i].afraid = s.now + (pack ? measures(life).driven_off : measures(life).shaken);
        retreat(life, i, took);
    }
    const bool blood_was_shed = heads[1 - winner] < fight.began_with[1 - winner];
    for (const Index i : winners)
    {
        if (!on(i))
            continue;
        if (s.companies[i].family != none8 && blood_was_shed)
            beasts::ate(life, i);
        if (!on(i))
            continue;
        go_on(life, i, took);
        if (took_one && i == won && s.companies[i].place != s.companies[i].home)
            companies::go_home(life, i);
    }
    free_captives(life, fight, winners);
}
} // namespace

void seen(Life& life, const Index a, const Index b)
{
    State& s = life.s;
    if (a == b || a >= s.companies.size() || b >= s.companies.size())
        return;
    const Company &x = s.companies[a], &y = s.companies[b];
    // One shot ends a truce for both.
    meetings::break_truce(life, x.key, y.key);
    const Serial who = head_of(s, x), whom = head_of(s, y);
    if (who == nobody && whom == nobody)
        return;
    const bool wild = x.family != none8 || y.family != none8;
    const u32 about = x.family != none8 ? x.family : y.family != none8 ? y.family : y.community;
    for (auto entry = s.journal.rbegin();
         entry != s.journal.rend() && since(s.now, entry->time) < g_fights->same_within; ++entry)
    {
        const bool these = (entry->who == who && entry->whom == whom) || (entry->who == whom && entry->whom == who);
        if (entry->kind == EntryKind::Fought && these &&
            (!wild || (entry->flags & EntryFlags::Beasts && entry->about == about)))
            return;
    }

    const Index place = y.place != none ? y.place : x.place, vertex = y.vertex != none ? y.vertex : x.vertex;
    const u8 his = x.community, theirs = y.community;
    const Index lead = companies::leader(s, y);
    journal::write(life, {.kind = EntryKind::Fought, .cause = x.family != none8 ? Cause::Beast : Cause::Person,
        .weight = g_weights->fought_near, .place = place, .vertex = vertex, .who = who, .whom = whom, .about = about,
        .flags = u8(EntryFlags::Seen | (wild ? EntryFlags::Beasts : EntryFlags::Community))});
    if (!wild)
    {
        if (lead != none && who != nobody)
            people::tie(life, lead, who, TieKind::Foe, g_ties->attacked);
        if (his < life.communities() && theirs < life.communities() && his != theirs)
            factions::tension(life, his, theirs, life.r.limit.tension_killed / g_fights->tension_part);
    }
    if (place != none)
    {
        places::frighten(life, place, g_fights->fear_near);
        if (s.companies[b].family == none8 && s.companies[b].place == place)
            call(life, place, a);
    }
}

void loss(Life& life, const Index company, const u32 hit, const Cause cause, const Serial by, const Index place,
    const Index vertex)
{
    State& s = life.s;
    if (!hit || company >= s.companies.size() || s.companies[company].way == Way::Gone ||
        s.companies[company].flags & Flags::Protected)
        return;
    Dice dice = life.dice(s.companies[company]);
    if (s.companies[company].family != none8)
    {
        Company& pack = s.companies[company];
        u32 killed = 0;
        for (u32 i = 0; i < std::min<u32>(hit, pack.count); ++i)
        {
            if (!dice.chance(life.r.limit.wounded))
                ++killed;
            else if (pack.count == 1 && pack.health <= g_fights->dies_at)
                ++killed;
            else
                pack.health = u16(std::max(s32(pack.health) - g_fights->wound / std::max<s32>(pack.count, 1),
                    g_fights->weakest));
        }
        if (!killed)
            return;
        const u32 key = pack.key;
        life.intend(company, intent::Thin{u8(pack.count - killed), cause});
        const Index killer = s.person(by);
        fact::Died one;
        one.squad = pack.object;
        if (killer != none)
        {
            one.killer = s.people[killer].object;
            if (const Index his = s.people[killer].company; his != none)
                one.killers = s.companies[his].object;
        }
        one.cause = cause;
        one.vertex = vertex;
        one.place = place;
        one.seen = by != nobody;
        for (u32 i = 0; i < killed && s.companies[company].key == key && s.companies[company].way != Way::Gone; ++i)
            beasts::died(life, company, one);
        return;
    }

    xr_vector<Index> exposed;
    for (const Index i : people_of(s, s.companies[company]))
        if (may_fall(s.people[i]))
            exposed.push_back(i);
    for (u32 i = 0; i < hit && !exposed.empty(); ++i)
    {
        const u32 at = dice.below(u32(exposed.size()));
        const Index person = exposed[at];
        exposed.erase(exposed.begin() + at);
        if (!s.people[person].wounded(s.now) && dice.chance(life.r.limit.wounded))
            people::wound(life, person, cause, by, place, vertex);
        else
            people::die(life, person, cause, by, place, vertex, by != nobody || !exposed.empty());
    }
}

void call(Life& life, const Index place, const Index attacker)
{
    State& s = life.s;
    if (place >= life.m.places.size() || attacker >= s.companies.size())
        return;
    const Company& enemy = s.companies[attacker];
    const Index level = life.m.places[place].level;
    u8 called = s.places[place].owner;
    if (called == none8 || called == enemy.community)
        places::each_at(s, life.m, place, [&](const Index i, const Company& c) {
            if (i != attacker && c.family == none8 && c.community != enemy.community)
                called = c.community;
        });
    if (called >= life.communities() || level == none || hazards::raging(life, level))
        return;

    // Who hears it, is free, is near enough and no beginner before veterans.
    struct Friend
    {
        Time way = 0;
        u32 key = 0;
        Index company = none;
    };
    const u8 answer = life.r.outing(OutingKind::Answer);
    const bool by_night = g_dark->hours(s.now);
    xr_vector<Friend> friends;
    for (size_t i = 0; i < s.companies.size(); ++i)
    {
        const Company& c = s.companies[i];
        constexpr u16 bound_to_stay = Flags::Held | Flags::Foreign | Flags::Protected | Flags::Player | Flags::Led |
            Flags::Hides | Flags::Resident | Flags::Stranger | Flags::Camping | Flags::Awaits | Flags::Captive;
        if (c.way != Way::Stays || c.family != none8 || c.place == none || c.place == place || c.community != called ||
            c.flags & bound_to_stay || c.urgency <= Urgency::Danger || c.afraid > s.now || !standing(life, c))
            continue;
        const Index there = life.m.places[c.place].level;
        if (there == none || (there != level && !life.r.communities[called].radio) ||
            (enemy.family == none8 && c.step + 1 < enemy.step))
            continue;
        // The frame holds whoever helps as it holds everybody.
        if ((by_night && !life.r.steps[std::min<u32>(c.step, Limits::steps - 1)].night_road) ||
            (answer != none8 && !frame::may_lead(life, Index(i), answer, place)))
            continue;
        // The garrison at home stays what it has to be.
        if (c.flags & Flags::Household &&
            places::garrison(life, c.place, Index(i)) < places::least_garrison(life, c.place))
            continue;
        const u32 metres = life.m.metres(c.place, place);
        if (metres == ~0u)
            continue;
        if (const Time way = roads::travel(life, c, metres); way <= life.r.limit.call_reach)
            friends.push_back({way, c.key, Index(i)});
    }
    std::ranges::sort(friends, [](const Friend& one, const Friend& other) {
        return std::tie(one.way, one.key) < std::tie(other.way, other.key);
    });
    u32 coming = 0;
    for (const Friend& one : friends)
    {
        Company& c = s.companies[one.company];
        const Index lead = companies::leader(s, c);
        const s32 courage = lead == none ? 0 : people::trait(s.people[lead], Trait::Courage);
        const s32 loyalty = lead == none ? 0 : people::trait(s.people[lead], Trait::Loyalty);
        if (!life.dice(c).chance(std::clamp(g_fights->helps + g_fights->helps_by_courage * courage +
                g_fights->helps_by_loyalty * loyalty, g_fights->helps_within.x, g_fights->helps_within.y)))
            continue;
        companies::set_out(life, one.company, place, none8, Urgency::Danger, measures(life).help_stays);
        if (++coming == Fight::most / 2 - 1)
            break;
    }
}

void flee(Life& life, const Index company)
{
    State& s = life.s;
    if (company >= s.companies.size())
        return;
    const Company& c = s.companies[company];
    if ((c.way != Way::Stays && c.way != Way::Walks) ||
        c.flags & (Flags::Held | Flags::Player | Flags::Led | Flags::Resident))
        return;
    if (c.family != none8)
    {
        // Home, unless it was driven from there.
        if (c.home != none && c.home != c.place)
            companies::go_home(life, company);
        else
            beasts::next(life, company);
        return;
    }
    const auto safe = [&](const Index place) {
        return place != none && place != c.place && !(s.places[place].flags & PlaceFlags::Closed) &&
            (place == c.home || places::friendly(life, c.community, place));
    };
    if (c.way == Way::Walks)
    {
        if (safe(c.came_from) && c.came_from != c.goal)
            companies::turn_back(life, company, c.came_from);
        else
            companies::go_home(life, company);
        return;
    }
    if (safe(c.home) && c.home != none)
        companies::go_home(life, company);
    else if (safe(c.came_from))
        companies::set_out(life, company, c.came_from, none8, Urgency::Danger, measures(life).short_rest);
    else if (const Index camp = choice::camp(life, company); camp != none && camp != c.place)
        companies::set_out(life, company, camp, none8, Urgency::Danger, measures(life).short_rest);
    else if (const Index other = choice::home(life, company); other != none && other != c.place)
        companies::set_out(life, company, other, none8, Urgency::Danger, measures(life).short_rest);
}
} // namespace life::fights
